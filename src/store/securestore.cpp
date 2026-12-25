#include "store/securestore.h"

#include "core/timings.h"
#include "core/paths.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMessageAuthenticationCode>
#include <QProcess>
#include <QRandomGenerator>
#include <QSaveFile>
#include <QStandardPaths>

#include <cstring>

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

QByteArray loadOrCreateFileKey(const QString &name) {
    const QString path = keyFilePath(name);
    QFile file(path);
    if (file.open(QIODevice::ReadOnly)) {
        const QByteArray raw = file.readAll();
        if (raw.size() == kKeyBytes)
            return raw;
        const QByteArray stored = raw.trimmed();
        if (stored.size() == kKeyBytes)
            return stored;
        QByteArray decoded = QByteArray::fromBase64(stored, QByteArray::Base64UrlEncoding);
        if (decoded.size() == kKeyBytes)
            return decoded;
        decoded = QByteArray::fromBase64(stored);
        if (decoded.size() == kKeyBytes)
            return decoded;
    }
    KiviPaths::ensureDir(QFileInfo(path).absolutePath());
    const QByteArray key = randomBytes(kKeyBytes);
    QSaveFile output(path);
    output.setDirectWriteFallback(false);
    if (output.open(QIODevice::WriteOnly)) {
        output.write(key);
        output.commit();
        QFile::setPermissions(path, QFile::ReadOwner | QFile::WriteOwner);
    }
    return key;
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

QString keyringLookup(const QString &key) {
    if (!keyringAvailable())
        return {};
    QProcess process;
    process.start(QStringLiteral("secret-tool"),
                  {QStringLiteral("lookup"), QStringLiteral("service"), QStringLiteral("kivi"),
                   QStringLiteral("key"), key});
    if (!process.waitForFinished(Kivi::kTimings.store.secretTool)) {
        process.kill();
        return {};
    }
    if (process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0)
        return {};
    return QString::fromUtf8(process.readAllStandardOutput());
}

bool keyringStore(const QString &key, const QString &value) {
    if (!keyringAvailable())
        return false;
    QProcess process;
    process.start(QStringLiteral("secret-tool"),
                  {QStringLiteral("store"), QStringLiteral("--label"), QStringLiteral("Kivi"),
                   QStringLiteral("service"), QStringLiteral("kivi"), QStringLiteral("key"), key});
    if (!process.waitForStarted(Kivi::kTimings.store.secretStart))
        return false;
    process.write(value.toUtf8());
    process.closeWriteChannel();
    if (!process.waitForFinished(Kivi::kTimings.store.secretTool)) {
        process.kill();
        return false;
    }
    return process.exitStatus() == QProcess::NormalExit && process.exitCode() == 0;
}

bool keyringClear(const QString &key) {
    if (!keyringAvailable())
        return false;
    QProcess process;
    process.start(QStringLiteral("secret-tool"),
                  {QStringLiteral("clear"), QStringLiteral("service"), QStringLiteral("kivi"),
                   QStringLiteral("key"), key});
    if (!process.waitForFinished(Kivi::kTimings.store.secretTool)) {
        process.kill();
        return false;
    }
    return process.exitStatus() == QProcess::NormalExit && process.exitCode() == 0;
}

QByteArray dataKey(const QString &name) {
    const QString keyName = QStringLiteral("data-key-") + name;
    if (keyringAvailable()) {
        const QByteArray stored = keyringLookup(keyName).toUtf8();
        const QByteArray decoded = QByteArray::fromBase64(stored, QByteArray::Base64UrlEncoding);
        if (decoded.size() == kKeyBytes)
            return decoded;
        const QByteArray created = randomBytes(kKeyBytes);
        if (keyringStore(keyName, QString::fromLatin1(created.toBase64(QByteArray::Base64UrlEncoding))))
            return created;
    }
    return loadOrCreateFileKey(name);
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
