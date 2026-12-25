#include "store/securestore.h"

#include "core/timings.h"
#include "core/paths.h"

#include <QCryptographicHash>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusVariant>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QMessageAuthenticationCode>
#include <QPointer>
#include <QProcess>
#include <QRandomGenerator>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTimer>

#include <cstring>
#include <optional>

namespace Kivi::SecureStore {

namespace {

const QByteArray kMagic = QByteArrayLiteral("KIVIENC1");
constexpr int kNonceBytes = 16;
constexpr int kTagBytes = 32;
constexpr int kKeyBytes = 32;

QByteArray randomBytes(int count) {
    QByteArray out(count, '\0');
    for (int offset = 0; offset < count; offset += 8) {
        const quint64 value = QRandomGenerator::system()->generate64();
        const int take = qMin(8, count - offset);
        std::memcpy(out.data() + offset, &value, static_cast<size_t>(take));
    }
    return out;
}

QString keyFilePath(const QString &name) {
    return KiviPaths::dataDir() + QStringLiteral("/keys/") + name + QStringLiteral(".key");
}

QStringList arguments(const QString &verb, const QString &key) {
    QStringList result{verb};
    if (verb == QLatin1String("store"))
        result << QStringLiteral("--label") << QStringLiteral("Kivi");
    return result << QStringLiteral("service") << QStringLiteral("kivi") << QStringLiteral("key") << key;
}

// What one run of secret-tool came back with.
struct Answer {
    bool completed = false;
    int code = 0;
    QByteArray out;
    QByteArray errors;

    bool succeeded() const { return completed && code == 0; }
    bool noKeyring() const { return errors.contains("org.freedesktop.secrets was not provided"); }
    bool complained() const { return errors.contains("secret-tool: "); }
};

Answer answerOf(QProcess &process) {
    const bool completed = process.state() == QProcess::NotRunning && process.error() != QProcess::FailedToStart
                           && process.exitStatus() == QProcess::NormalExit;
    return {completed, process.exitCode(), process.readAllStandardOutput(), process.readAllStandardError()};
}

// Nothing: a lookup says the same for a missing item and a locked one, and only a
// search can tell which.
std::optional<SecretState> lookupSays(const Answer &answer) {
    if (!answer.completed)
        return SecretState::Failed;
    if (answer.code == 0)
        return SecretState::Found;
    if (answer.noKeyring())
        return SecretState::Absent;
    if (answer.complained())
        return SecretState::Failed;
    return std::nullopt;
}

// A search lists a locked item too.
SecretState searchSays(const Answer &answer) {
    const bool nothing = answer.succeeded() && answer.out.isEmpty() && !answer.complained();
    return nothing || (answer.completed && answer.noKeyring()) ? SecretState::Absent : SecretState::Failed;
}

// A locked collection can hide an item from a search altogether, so finding
// nothing proves nothing unless the default one is known to be open, or there is
// no secret service or no collection at all.
bool searchMayMissItems() {
    const QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected())
        return false;
    const auto ask = [&bus](const QString &path, const QString &interface, const QString &method,
                            const QVariantList &arguments) {
        QDBusMessage call = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.secrets"), path,
                                                           interface, method);
        call.setArguments(arguments);
        call.setAutoStartService(false);
        return bus.call(call, QDBus::Block, Kivi::kTimings.store.secretTool);
    };
    const QDBusMessage alias = ask(QStringLiteral("/org/freedesktop/secrets"),
                                   QStringLiteral("org.freedesktop.Secret.Service"), QStringLiteral("ReadAlias"),
                                   {QStringLiteral("default")});
    if (alias.type() == QDBusMessage::ErrorMessage) {
        return alias.errorName() != QLatin1String("org.freedesktop.DBus.Error.ServiceUnknown")
               && alias.errorName() != QLatin1String("org.freedesktop.DBus.Error.NameHasNoOwner");
    }
    const QString collection = alias.arguments().value(0).value<QDBusObjectPath>().path();
    if (collection == QLatin1String("/"))
        return false;
    const QDBusMessage locked =
        ask(collection, QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("Get"),
            {QStringLiteral("org.freedesktop.Secret.Collection"), QStringLiteral("Locked")});
    return locked.type() == QDBusMessage::ErrorMessage
           || locked.arguments().value(0).value<QDBusVariant>().variant().toBool();
}

void launch(QProcess &process, const QString &verb, const QString &key, const QByteArray &input) {
    process.start(QStringLiteral("secret-tool"), arguments(verb, key));
    if (verb == QLatin1String("store"))
        process.write(input);
    process.closeWriteChannel();
}

Answer run(const QString &verb, const QString &key, const QByteArray &input = {}) {
    QProcess process;
    launch(process, verb, key, input);
    if (!process.waitForFinished(Kivi::kTimings.store.secretTool)) {
        process.kill();
        process.waitForFinished();
    }
    return answerOf(process);
}

struct FileKey {
    SecretState state = SecretState::Failed;
    QByteArray key;
};

FileKey readFileKey(const QString &name) {
    QFile file(keyFilePath(name));
    if (!file.exists())
        return {SecretState::Absent, {}};
    if (!file.open(QIODevice::ReadOnly))
        return {};
    const QByteArray raw = file.readAll();
    const QByteArray stored = raw.trimmed();
    for (const QByteArray &key : {raw, stored, QByteArray::fromBase64(stored, QByteArray::Base64UrlEncoding),
                                  QByteArray::fromBase64(stored)}) {
        if (key.size() == kKeyBytes)
            return {SecretState::Found, key};
    }
    return {};
}

bool writeFileKey(const QString &name, const QByteArray &key) {
    const QString path = keyFilePath(name);
    KiviPaths::ensureDir(QFileInfo(path).absolutePath());
    QSaveFile file(path);
    file.setDirectWriteFallback(false);
    if (!file.open(QIODevice::WriteOnly))
        return false;
    file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    return file.write(key) == key.size() && file.commit();
}

struct Keys {
    QList<QByteArray> found;
    bool certainlyNone = false;
};

Keys readKeys(const QString &name) {
    const Secret secret = keyringAvailable() ? keyringRead(QStringLiteral("data-key-") + name)
                                             : Secret{SecretState::Absent, {}};
    const FileKey file = readFileKey(name);
    Keys keys;
    const QByteArray decoded = QByteArray::fromBase64(secret.value.toUtf8(), QByteArray::Base64UrlEncoding);
    if (decoded.size() == kKeyBytes)
        keys.found << decoded;
    if (file.state == SecretState::Found)
        keys.found << file.key;
    keys.certainlyNone = secret.state == SecretState::Absent && file.state == SecretState::Absent;
    return keys;
}

QByteArray ctStream(const QByteArray &key, const QByteArray &nonce, qint64 length) {
    QByteArray stream;
    stream.reserve(static_cast<qsizetype>(length));
    quint64 counter = 0;
    while (stream.size() < length) {
        QByteArray block = nonce;
        for (int shift = 56; shift >= 0; shift -= 8)
            block.append(static_cast<char>((counter >> shift) & 0xff));
        QMessageAuthenticationCode mac(QCryptographicHash::Sha256, key);
        mac.addData(block);
        stream.append(mac.result());
        ++counter;
    }
    return stream.left(static_cast<qsizetype>(length));
}

} // namespace

bool keyringAvailable() {
    if (qEnvironmentVariable("KIVI_DISABLE_SECRET_SERVICE") == QLatin1String("1"))
        return false;
    return !QStandardPaths::findExecutable(QStringLiteral("secret-tool")).isEmpty();
}

Secret keyringRead(const QString &key) {
    if (!keyringAvailable())
        return {};
    const Answer lookup = run(QStringLiteral("lookup"), key);
    std::optional<SecretState> state = lookupSays(lookup);
    if (!state)
        state = searchSays(run(QStringLiteral("search"), key));
    if (*state == SecretState::Absent && searchMayMissItems())
        state = SecretState::Failed;
    return {*state, *state == SecretState::Found ? QString::fromUtf8(lookup.out) : QString()};
}

QString keyringLookup(const QString &key) {
    return keyringRead(key).value;
}

bool keyringStore(const QString &key, const QString &value) {
    return keyringAvailable() && run(QStringLiteral("store"), key, value.toUtf8()).succeeded();
}

bool keyringClear(const QString &key) {
    return keyringAvailable() && run(QStringLiteral("clear"), key).succeeded();
}

KeyringWrites::KeyringWrites(QObject *parent) : QObject(parent), m_limit(new QTimer(this)) {
    m_limit->setSingleShot(true);
    m_limit->setInterval(Kivi::kTimings.store.secretTool);
    connect(m_limit, &QTimer::timeout, this, [this] { m_process->kill(); });
}

KeyringWrites::~KeyringWrites() {
    // Nothing is running if this is reached from a `done`.
    start();
    while (m_process) {
        m_process->disconnect(this);
        if (!m_process->waitForFinished(Kivi::kTimings.store.secretTool)) {
            m_process->kill();
            m_process->waitForFinished();
        }
        stepEnded();
    }
}

void KeyringWrites::store(const QString &key, const QString &value, Done done) {
    add({Step::Store, key, value.toUtf8(), false, std::move(done)});
}

void KeyringWrites::remove(const QString &key, bool held, Done done) {
    add({Step::Clear, key, {}, held, std::move(done)});
}

void KeyringWrites::add(Change change) {
    m_changes.append(std::move(change));
    start();
}

void KeyringWrites::start() {
    if (m_process || m_changes.isEmpty())
        return;
    static const QHash<Step, QString> verbs{{Step::Store, QStringLiteral("store")},
                                            {Step::Clear, QStringLiteral("clear")},
                                            {Step::Lookup, QStringLiteral("lookup")},
                                            {Step::Search, QStringLiteral("search")}};
    const Change &change = m_changes.first();
    m_process = new QProcess(this);
    connect(m_process, &QProcess::finished, this, &KeyringWrites::stepEnded);
    // A program that never started does not finish.
    connect(
        m_process, &QProcess::errorOccurred, this,
        [this](QProcess::ProcessError error) {
            if (error == QProcess::FailedToStart)
                stepEnded();
        },
        Qt::QueuedConnection);
    m_limit->start();
    launch(*m_process, verbs.value(change.step), change.key, change.value);
}

void KeyringWrites::stepEnded() {
    m_limit->stop();
    const Answer answer = answerOf(*m_process);
    m_process->disconnect(this);
    m_process->deleteLater();
    m_process = nullptr;

    Change &change = m_changes.first();
    bool ok = false;
    if (change.step == Step::Store) {
        ok = answer.succeeded();
    } else if (change.step == Step::Clear && !answer.succeeded()) {
        // Clearing fails alike for nothing there and for a locked item.
        change.step = Step::Lookup;
        start();
        return;
    } else if (change.step == Step::Clear) {
        ok = true;
    } else {
        const std::optional<SecretState> state =
            change.step == Step::Lookup ? lookupSays(answer) : std::optional(searchSays(answer));
        if (!state) {
            change.step = Step::Search;
            start();
            return;
        }
        ok = *state == SecretState::Absent && !change.held;
    }
    const Done done = m_changes.takeFirst().done;
    const QPointer<KeyringWrites> self(this);
    // Before the next change starts, so what `done` writes is in order too.
    done(ok);
    if (self)
        start();
}

QList<QByteArray> storedKeys(const QString &name) {
    return readKeys(name).found;
}

QByteArray writingKey(const QString &name) {
    const Keys keys = readKeys(name);
    if (!keys.found.isEmpty())
        return keys.found.first();
    if (!keys.certainlyNone)
        return {};
    const QByteArray key = randomBytes(kKeyBytes);
    if (keyringStore(QStringLiteral("data-key-") + name,
                     QString::fromLatin1(key.toBase64(QByteArray::Base64UrlEncoding))))
        return key;
    // The same key, so it does not matter if the keyring took it after all.
    return writeFileKey(name, key) ? key : QByteArray();
}

QByteArray encrypt(const QByteArray &plaintext, const QByteArray &key) {
    const QByteArray nonce = randomBytes(kNonceBytes);
    const QByteArray stream = ctStream(key, nonce, plaintext.size());
    QByteArray ciphertext(plaintext.size(), '\0');
    for (qsizetype i = 0; i < plaintext.size(); ++i)
        ciphertext[i] = static_cast<char>(plaintext.at(i) ^ stream.at(i));

    QMessageAuthenticationCode tagMac(QCryptographicHash::Sha256, key);
    tagMac.addData(kMagic);
    tagMac.addData(nonce);
    tagMac.addData(ciphertext);
    const QByteArray tag = tagMac.result();

    QByteArray out;
    out.reserve(kMagic.size() + kNonceBytes + 4 + ciphertext.size() + kTagBytes);
    out.append(kMagic);
    out.append(nonce);
    const quint32 length = static_cast<quint32>(ciphertext.size());
    out.append(static_cast<char>((length >> 24) & 0xff));
    out.append(static_cast<char>((length >> 16) & 0xff));
    out.append(static_cast<char>((length >> 8) & 0xff));
    out.append(static_cast<char>(length & 0xff));
    out.append(ciphertext);
    out.append(tag);
    return out;
}

bool isEncrypted(const QByteArray &bytes) {
    return bytes.startsWith(kMagic);
}

bool decrypt(const QByteArray &ciphertext, const QByteArray &key, QByteArray *plaintext) {
    const qsizetype header = kMagic.size() + kNonceBytes + 4;
    if (!ciphertext.startsWith(kMagic) || ciphertext.size() < header + kTagBytes)
        return false;
    const QByteArray nonce = ciphertext.mid(kMagic.size(), kNonceBytes);
    const QByteArray lengthBytes = ciphertext.mid(kMagic.size() + kNonceBytes, 4);
    const quint32 length = (static_cast<quint32>(static_cast<quint8>(lengthBytes.at(0))) << 24)
                           | (static_cast<quint32>(static_cast<quint8>(lengthBytes.at(1))) << 16)
                           | (static_cast<quint32>(static_cast<quint8>(lengthBytes.at(2))) << 8)
                           | static_cast<quint32>(static_cast<quint8>(lengthBytes.at(3)));
    if (static_cast<qsizetype>(length) != ciphertext.size() - header - kTagBytes)
        return false;
    const QByteArray payload = ciphertext.mid(header, static_cast<qsizetype>(length));
    const QByteArray tag = ciphertext.right(kTagBytes);

    QMessageAuthenticationCode tagMac(QCryptographicHash::Sha256, key);
    tagMac.addData(kMagic);
    tagMac.addData(nonce);
    tagMac.addData(payload);
    const QByteArray expected = tagMac.result();
    if (expected.size() != tag.size())
        return false;
    unsigned char diff = 0;
    for (int i = 0; i < expected.size(); ++i)
        diff |= static_cast<unsigned char>(expected.at(i) ^ tag.at(i));
    if (diff != 0)
        return false;

    const QByteArray stream = ctStream(key, nonce, payload.size());
    QByteArray out(payload.size(), '\0');
    for (qsizetype i = 0; i < payload.size(); ++i)
        out[i] = static_cast<char>(payload.at(i) ^ stream.at(i));
    if (plaintext)
        *plaintext = out;
    return true;
}

} // namespace Kivi::SecureStore
