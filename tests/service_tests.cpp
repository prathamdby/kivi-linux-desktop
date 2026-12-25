// The background service, driven through its socket against fake modules.

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLocalSocket>
#include <QSignalSpy>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QTimeZone>
#include <QUuid>
#include <QtTest>

#include "core/paths.h"
#include "ipc/client.h"
#include "ipc/protocol.h"
#include "store/history.h"
#include "store/retainedaudio.h"
#include "store/securestore.h"

#include "support/files.h"
#include "support/service_fakes.h"

using namespace Qt::StringLiterals;
using namespace support;

namespace {

const QString kUpdated = u"Kivi was updated. Close this window and open it again."_s;
const QString kClipboardSignIn = u"Sign in to manage clipboard history."_s;
const QString kMissingSettings = u"Missing settings."_s;
const QString kUnknownSource = u"Unknown clipboard source."_s;
const QString kMissingText = u"Missing clipboard text."_s;
const QString kCopyFailed = u"Could not copy to the clipboard."_s;
const QString kCaptureStopped = u"Clipboard capture stopped. Turn it off and on to retry."_s;

// Shorter than ipc.replySlice: a queued socket notify arrives inside it, a missing one does not.
constexpr int kQuietMs = 40;

const QStringList kStatusKeys = {
    u"busy"_s,           u"email"_s,         u"error"_s,           u"lastRaw"_s,     u"lastTakeId"_s,
    u"lastTakeRetryable"_s, u"lastTakeStatus"_s, u"lastText"_s,    u"name"_s,        u"oauthPending"_s,
    u"otpSent"_s,        u"outputWarning"_s, u"partial"_s,         u"pendingEmail"_s,
    u"phase"_s,          u"retrying"_s,      u"settings"_s,        u"signedIn"_s,
};

const QStringList kSettingKeys = {
    u"appearance"_s,           u"audioWhenDictating"_s, u"autoPaste"_s,
    u"clipboardHistory"_s,     u"idleTimeoutSecs"_s,    u"incognito"_s,
    u"inputDevice"_s,          u"languageHint"_s,       u"pasteLastChord"_s,
    u"pillPosition"_s,
    u"pillScale"_s,            u"pillVisibility"_s,     u"retainFailedTakeAudio"_s,
    u"screenContext"_s,        u"sounds"_s,             u"stylePreset"_s,
    u"voiceSendAllowTerminals"_s, u"voiceSendAllowUnverifiedFocus"_s, u"voiceSendAutoStop"_s,
    u"voiceSendEnabled"_s,     u"voiceSendPressEnter"_s, u"voiceSendTrigger"_s,
};

QJsonObject goldenStatus() {
    QFile file(QStringLiteral(KIVI_TEST_DATA_DIR "/golden/control_signed_out.json"));
    if (!file.open(QIODevice::ReadOnly))
        return {};
    return QJsonDocument::fromJson(file.readAll())
        .array()
        .at(0)
        .toObject()
        .value(u"reply"_s)
        .toObject()
        .value(u"result"_s)
        .toObject();
}

QJsonObject signedOutStatus() {
    QJsonObject result = goldenStatus();
    QJsonObject settings = result.value(u"settings"_s).toObject();
    settings.insert(u"pasteLastChord"_s, u""_s);
    result.insert(u"settings"_s, settings);
    return result;
}

QString sqlValue(const QString &path, const QString &statement) {
    const QString name = u"probe-%1"_s.arg(QUuid::createUuid().toString(QUuid::Id128));
    QString value;
    {
        QSqlDatabase db = QSqlDatabase::addDatabase(u"QSQLITE"_s, name);
        db.setDatabaseName(path);
        if (db.open()) {
            QSqlQuery query(db);
            if (query.exec(statement) && query.next())
                value = query.value(0).toString();
        }
    }
    QSqlDatabase::removeDatabase(name);
    return value;
}

bool seedTake(const QString &dataDir, const TakeRecord &record) {
    if (!QDir().mkpath(dataDir))
        return false;
    HistoryStore history(dataDir + u"/history.sqlite"_s);
    return history.isValid() && history.add(record);
}

TakeRecord row(const QString &id, const QString &text, const QString &status, const QString &owner = {},
               const QString &org = {}, const QString &workspace = {}, int hour = 9) {
    TakeRecord record;
    record.id = id;
    record.createdAt = QDateTime(QDate(2020, 6, 15), QTime(hour, 0), QTimeZone::UTC);
    record.status = status;
    record.rawText = text.toLower();
    record.formattedText = text;
    record.appName = u"firefox"_s;
    record.appClass = u"firefox"_s;
    record.durationMs = 1500;
    record.ownerId = owner;
    record.orgId = org;
    record.workspaceId = workspace;
    return record;
}

bool seedAudio(const QString &dataDir, const QString &takeId, const QString &owner) {
    Kivi::RetainedAudioStore store(dataDir + u"/retained-audio"_s);
    return store.save(takeId, owner, QByteArray(320, '\x01'), 16000, 1);
}

class Lines {
public:
    bool open() {
        socket.connectToServer(KiviPaths::socketPath());
        if (socket.state() == QLocalSocket::ConnectedState)
            return true;
        QSignalSpy connected(&socket, &QLocalSocket::connected);
        return connected.wait(2000);
    }

    int send(const QString &command, const QJsonObject &args = {}) {
        QJsonObject request{{u"id"_s, ++nextId}, {u"command"_s, command}};
        for (auto it = args.constBegin(); it != args.constEnd(); ++it)
            request.insert(it.key(), it.value());
        kivi::ipc::writeLine(socket, request);
        return nextId;
    }

    void absorb() {
        buffer.append(socket.readAll());
        lines += kivi::ipc::takeLines(buffer);
    }

    bool until(const std::function<bool()> &done, int waitMs = 1000) {
        QSignalSpy ready(&socket, &QLocalSocket::readyRead);
        QElapsedTimer timer;
        timer.start();
        absorb();
        while (!done() && timer.elapsed() < waitMs) {
            const int left = waitMs - int(timer.elapsed());
            if (left <= 0)
                break;
            ready.wait(left);
            absorb();
        }
        return done();
    }

    QJsonObject request(const QString &command, const QJsonObject &args = {}, int waitMs = 2000) {
        const int id = send(command, args);
        QJsonObject found;
        until([&] {
            for (int i = lines.size() - 1; i >= 0; --i) {
                const QJsonObject &line = lines.at(i);
                if (!line.contains(u"event"_s) && line.value(u"id"_s).toInt() == id) {
                    found = line;
                    return true;
                }
            }
            return false;
        }, waitMs);
        return found;
    }

    bool hello() {
        const QJsonObject reply = request(u"hello"_s, {{u"protocol"_s, kivi::ipc::kProtocol},
                                                       {u"version"_s, u"0.2.0"_s},
                                                       {u"role"_s, u"window"_s}});
        const int protocol = reply.value(u"result"_s).toObject().value(u"protocol"_s).toInt();
        const bool greeted = reply.value(u"ok"_s).toBool() && protocol == kivi::ipc::kProtocol;
        until([&] { return !events(u"state"_s).isEmpty(); });
        return greeted;
    }

    QList<QJsonObject> events(const QString &topic) const {
        QList<QJsonObject> found;
        for (const QJsonObject &line : lines) {
            if (line.value(u"event"_s).toString() == topic)
                found.append(line);
        }
        return found;
    }

    bool hasReply(int id) const {
        for (const QJsonObject &line : lines) {
            if (line.value(u"id"_s).toInt() == id && !line.contains(u"event"_s))
                return true;
        }
        return false;
    }

    void forget() { lines.clear(); }

    QLocalSocket socket;
    QByteArray buffer;
    QList<QJsonObject> lines;
    int nextId = 0;
};

struct Rig {
    explicit Rig(bool quiet = false) {
        if (!quiet)
            return;
        QDir().mkpath(profile.dir.path() + u"/config"_s);
        write(profile.dir.path() + u"/config/settings.json"_s,
              QJsonDocument(QJsonObject{{u"sounds"_s, false}, {u"audioWhenDictating"_s, u"keepPlaying"_s}}).toJson());
    }

    bool build() {
        service = std::make_unique<kivi::service::Service>(fakes.config());
        return service != nullptr && fakes.desktop && fakes.account && fakes.take;
    }

    bool listen() { return build() && service->listen(); }

    ServiceProfile profile;
    ServiceFakes fakes;
    std::unique_ptr<kivi::service::Service> service;
};

void signIn(Rig &rig, const AccountScope &scope, const QString &email = u"demo@example.com"_s,
            const QString &name = u"Demo User"_s) {
    rig.fakes.account->current = scope;
    rig.fakes.account->signIn.signedIn = true;
    rig.fakes.account->signIn.email = email;
    rig.fakes.account->signIn.name = name;
    emit rig.fakes.account->scopeChanged();
    emit rig.fakes.account->signInStateChanged();
}

void signOut(Rig &rig) {
    rig.fakes.account->current.reset();
    rig.fakes.account->signIn = {};
    emit rig.fakes.account->scopeChanged();
    emit rig.fakes.account->signInStateChanged();
}

QJsonObject statusOf(const QJsonObject &reply) { return reply.value(u"result"_s).toObject(); }

QJsonArray itemsOf(const QJsonObject &result) { return result.value(u"items"_s).toArray(); }

bool noNewLine(Lines &raw, int ms = kQuietMs) {
    raw.absorb();
    const int before = raw.lines.size();
    QSignalSpy ready(&raw.socket, &QLocalSocket::readyRead);
    ready.wait(ms);
    raw.absorb();
    return raw.lines.size() == before;
}

void expectStatusShape(const QJsonObject &result) {
    const QStringList keys = result.keys();
    QCOMPARE(QSet<QString>(keys.cbegin(), keys.cend()), QSet<QString>(kStatusKeys.cbegin(), kStatusKeys.cend()));
    const QStringList strings = {u"email"_s,     u"error"_s,      u"lastRaw"_s,   u"lastTakeId"_s, u"lastTakeStatus"_s,
                                 u"lastText"_s,  u"name"_s,       u"outputWarning"_s, u"partial"_s,
                                 u"pendingEmail"_s, u"phase"_s};
    for (const QString &key : strings)
        QVERIFY2(result.value(key).isString(), qPrintable(key));
    for (const QString &key : {u"busy"_s, u"lastTakeRetryable"_s, u"oauthPending"_s, u"otpSent"_s, u"retrying"_s,
                               u"signedIn"_s})
        QVERIFY2(result.value(key).isBool(), qPrintable(key));
    const QJsonObject settings = result.value(u"settings"_s).toObject();
    const QStringList settingKeys = settings.keys();
    QCOMPARE(QSet<QString>(settingKeys.cbegin(), settingKeys.cend()),
             QSet<QString>(kSettingKeys.cbegin(), kSettingKeys.cend()));
    QVERIFY(settings.value(u"idleTimeoutSecs"_s).isDouble());
    QVERIFY(settings.value(u"pillScale"_s).isDouble());
    QVERIFY(settings.value(u"autoPaste"_s).isBool());
    QVERIFY(settings.value(u"languageHint"_s).isString());
}

const AccountScope kDemo{u"user-1"_s, u"org-1"_s, u"ws-1"_s};

TakeRecord dictated(const QString &id, const QString &text, const QString &workspace, const QDateTime &at) {
    TakeRecord row;
    row.id = id;
    row.createdAt = at;
    row.mode = u"dictate"_s;
    row.status = u"complete"_s;
    row.formattedText = text;
    row.ownerId = kDemo.userId;
    row.orgId = kDemo.orgId;
    row.workspaceId = workspace;
    return row;
}

QJsonArray ringEntries() {
    QFile file(KiviPaths::textRingFile());
    if (!file.open(QIODevice::ReadOnly))
        return {};
    QByteArray raw = file.readAll();
    if (Kivi::SecureStore::isEncrypted(raw)) {
        QByteArray plain;
        if (!Kivi::SecureStore::decrypt(raw, Kivi::SecureStore::dataKey(u"text-ring"_s), &plain))
            return {};
        raw = plain;
    }
    return QJsonDocument::fromJson(raw).array();
}

} // namespace

class ServiceTests : public QObject {
    Q_OBJECT

private slots:
    void statusResultMatchesTheOldReply() {
        Rig rig;
        QVERIFY(rig.listen());
        QCOMPARE(rig.fakes.account->startCalls, 1);
        QVERIFY(rig.fakes.account->sawTake);
        QCOMPARE(rig.fakes.account->take, rig.fakes.take);

        Lines raw;
        QVERIFY(raw.open());
        const QJsonObject reply = raw.request(u"status"_s);
        QVERIFY(reply.value(u"ok"_s).toBool());
        const QJsonObject result = statusOf(reply);
        expectStatusShape(result);
        QCOMPARE(result, signedOutStatus());
        QCOMPARE(raw.events(u"state"_s).size(), 0);

        kivi::ipc::Client client(u"window"_s);
        client.connectToService();
        QTRY_VERIFY(client.connected());
        QJsonObject throughClient;
        bool done = false;
        client.request(u"status"_s, {}, &client, [&](bool ok, const QJsonObject &body, const Message &) {
            throughClient = body;
            done = ok;
        });
        QTRY_VERIFY(done);
        QCOMPARE(throughClient, signedOutStatus());
    }

    void controlCommandNeedsNoHello() {
        Rig rig(true);
        QVERIFY(rig.listen());
        Lines raw;
        QVERIFY(raw.open());
        const QList<QPair<QString, TakeCommand>> commands = {
            {u"start"_s, TakeCommand::Start},         {u"stop"_s, TakeCommand::Stop},
            {u"toggle"_s, TakeCommand::Toggle},       {u"cancel"_s, TakeCommand::Cancel},
            {u"edit_start"_s, TakeCommand::EditStart}, {u"edit_stop"_s, TakeCommand::EditStop},
            {u"edit_toggle"_s, TakeCommand::EditToggle}, {u"edit_cancel"_s, TakeCommand::EditCancel},
        };
        for (const auto &command : commands) {
            rig.fakes.take->snap.phase = u"listening"_s;
            const QJsonObject reply = raw.request(command.first);
            QVERIFY2(reply.value(u"ok"_s).toBool(), qPrintable(command.first));
            QCOMPARE(statusOf(reply).value(u"phase"_s).toString(), u"listening"_s);
            QCOMPARE(rig.fakes.take->calls.last().command, command.second);
            QCOMPARE(rig.fakes.take->calls.last().takeId, QString());
            QVERIFY(!reply.contains(u"errorSource"_s));
        }
        QCOMPARE(raw.events(u"state"_s).size(), 0);
    }

    void refusedControlCommandOmitsErrorSource() {
        Rig rig(true);
        QVERIFY(rig.listen());
        Lines raw;
        QVERIFY(raw.open());
        rig.fakes.take->accept = false;
        rig.fakes.take->failure = Message{QT_TRANSLATE_NOOP("Kivi", "Sign in with your Sarvam account first."), {}, {}};
        const QJsonObject refused = raw.request(u"start"_s);
        QVERIFY(!refused.value(u"ok"_s).toBool());
        QCOMPARE(refused.value(u"error"_s).toString(), u"Sign in with your Sarvam account first."_s);
        QVERIFY(!refused.contains(u"errorSource"_s));
    }

    void appCommandNeedsHello() {
        Rig rig;
        QVERIFY(rig.listen());
        Lines raw;
        QVERIFY(raw.open());
        for (const QString &command : {u"settings_set"_s, u"clear_error"_s, u"history_list"_s, u"history_delete"_s,
                                       u"history_clear"_s, u"clipboard_get"_s, u"clipboard_remove"_s,
                                       u"clipboard_clear"_s, u"clipboard_copy"_s, u"desktop_request_access"_s,
                                       u"take_retry"_s, u"take_retry_all"_s}) {
            const QJsonObject reply = raw.request(command);
            QVERIFY2(!reply.value(u"ok"_s).toBool(), qPrintable(command));
            QCOMPARE(reply.value(u"error"_s).toString(), kUpdated);
        }
        QCOMPARE(rig.fakes.take->calls.size(), 0);
        QCOMPARE(rig.fakes.desktop->accessRequests, 0);
    }

    void helloSendsTheEightSnapshots() {
        Rig rig;
        QVERIFY(rig.listen());
        Lines raw;
        QVERIFY(raw.open());
        QVERIFY(raw.hello());
        QStringList topics;
        for (const QJsonObject &line : raw.lines) {
            const QString topic = line.value(u"event"_s).toString();
            if (!topic.isEmpty())
                topics.append(topic);
        }
        for (const QString &topic : {u"state"_s, u"history"_s, u"shortcuts"_s, u"clipboard"_s, u"memory"_s,
                                     u"privacy"_s, u"styles"_s, u"usage"_s})
            QVERIFY2(topics.contains(topic), qPrintable(topic));
    }

    void takeRetryPassesTheTakeId() {
        Rig rig(true);
        QVERIFY(rig.listen());
        Lines raw;
        QVERIFY(raw.open());
        QVERIFY(raw.hello());
        rig.fakes.take->snap.phase = u"connecting"_s;
        rig.fakes.take->snap.retrying = true;
        const QJsonObject reply = raw.request(u"take_retry"_s, {{u"takeId"_s, u"take-9"_s}});
        QVERIFY(reply.value(u"ok"_s).toBool());
        QCOMPARE(statusOf(reply).value(u"phase"_s).toString(), u"connecting"_s);
        QCOMPARE(statusOf(reply).value(u"retrying"_s).toBool(), true);
        QCOMPARE(rig.fakes.take->calls.last().command, TakeCommand::Retry);
        QCOMPARE(rig.fakes.take->calls.last().takeId, u"take-9"_s);
    }

    void takeRetryAllAsksForEveryTake() {
        Rig rig(true);
        QVERIFY(rig.listen());
        Lines raw;
        QVERIFY(raw.open());
        QVERIFY(raw.hello());
        raw.request(u"take_retry_all"_s);
        QCOMPARE(rig.fakes.take->calls.last().command, TakeCommand::RetryAll);
    }

    void deferredTakeReplyIsOneStatus() {
        Rig rig(true);
        QVERIFY(rig.listen());
        Lines raw;
        QVERIFY(raw.open());
        QVERIFY(raw.hello());
        rig.fakes.take->defer = true;
        const int id = raw.send(u"take_retry"_s, {{u"takeId"_s, u"take-8"_s}});
        QSignalSpy ready(&raw.socket, &QLocalSocket::readyRead);
        ready.wait(kQuietMs);
        raw.absorb();
        QVERIFY(!raw.hasReply(id));

        rig.fakes.take->result = QJsonObject{{u"nope"_s, true}};
        rig.fakes.take->finish(std::move(rig.fakes.take->pending));
        QVERIFY(raw.until([&] { return raw.hasReply(id); }));
        int replies = 0;
        for (const QJsonObject &line : raw.lines) {
            if (line.value(u"id"_s).toInt() == id && !line.contains(u"event"_s)) {
                ++replies;
                QVERIFY(line.value(u"ok"_s).toBool());
                QVERIFY(statusOf(line).contains(u"phase"_s));
                QVERIFY(!statusOf(line).contains(u"nope"_s));
            }
        }
        QCOMPARE(replies, 1);
    }

    void settingsSetRefusesAMissingObject() {
        Rig rig;
        QVERIFY(rig.listen());
        Lines raw;
        QVERIFY(raw.open());
        QVERIFY(raw.hello());
        const QJsonObject missing = raw.request(u"settings_set"_s);
        QVERIFY(!missing.value(u"ok"_s).toBool());
        QCOMPARE(missing.value(u"error"_s).toString(), kMissingSettings);
        QVERIFY(!missing.contains(u"errorSource"_s));
    }

    void settingsSetChangesOnlyGivenKeys() {
        Rig rig;
        QVERIFY(rig.listen());
        Lines raw;
        QVERIFY(raw.open());
        QVERIFY(raw.hello());
        QJsonObject reply = raw.request(u"settings_set"_s, {{u"settings"_s,
                                                             QJsonObject{{u"appearance"_s, u"light"_s},
                                                                         {u"languageHint"_s, u"hi-IN"_s},
                                                                         {u"voiceSendTrigger"_s, u"Send now!"_s},
                                                                         {u"idleTimeoutSecs"_s, 1}}}});
        QVERIFY(reply.value(u"ok"_s).toBool());
        QJsonObject settings = statusOf(reply).value(u"settings"_s).toObject();
        QCOMPARE(settings.value(u"appearance"_s).toString(), u"light"_s);
        QCOMPARE(settings.value(u"languageHint"_s).toString(), u"hi-IN"_s);
        QCOMPARE(settings.value(u"voiceSendTrigger"_s).toString(), u"Send now"_s);
        QCOMPARE(settings.value(u"idleTimeoutSecs"_s).toInt(), 30);
        QCOMPARE(settings.value(u"autoPaste"_s).toBool(), true);
        QCOMPARE(settings.value(u"incognito"_s).toBool(), false);

        reply = raw.request(u"settings_set"_s, {{u"settings"_s, QJsonObject{{u"languageHint"_s, u"ta-IN"_s}}}});
        QVERIFY(reply.value(u"ok"_s).toBool());
        settings = statusOf(reply).value(u"settings"_s).toObject();
        QCOMPARE(settings.value(u"languageHint"_s).toString(), u"ta-IN"_s);
        QCOMPARE(settings.value(u"appearance"_s).toString(), u"light"_s);
        QCOMPARE(settings.value(u"voiceSendTrigger"_s).toString(), u"Send now"_s);

        reply = raw.request(u"settings_set"_s, {{u"settings"_s, QJsonObject{{u"voiceSendTrigger"_s, u"!!!"_s}}}});
        settings = statusOf(reply).value(u"settings"_s).toObject();
        QCOMPARE(settings.value(u"voiceSendTrigger"_s).toString(), u"Send now"_s);
        QCOMPARE(settings.value(u"voiceSendEnabled"_s).toBool(), false);

        QFile saved(KiviPaths::settingsFile());
        QVERIFY(saved.open(QIODevice::ReadOnly));
        const QJsonObject onDisk = QJsonDocument::fromJson(saved.readAll()).object();
        QCOMPARE(onDisk.value(u"languageHint"_s).toString(), u"ta-IN"_s);
        QCOMPARE(onDisk.value(u"appearance"_s).toString(), u"light"_s);
    }

    void settingsSetPublishesIncognito() {
        Rig rig;
        QVERIFY(rig.listen());
        Lines raw;
        QVERIFY(raw.open());
        QVERIFY(raw.hello());
        raw.forget();
        raw.request(u"settings_set"_s, {{u"settings"_s, QJsonObject{{u"incognito"_s, true}}}});
        QVERIFY(raw.until([&] { return !raw.events(u"state"_s).isEmpty(); }));
        QCOMPARE(statusOf(raw.request(u"status"_s)).value(u"settings"_s).toObject().value(u"incognito"_s).toBool(),
                 true);
    }

    void incognitoDoesNotSurviveRestart() {
        Rig rig;
        QVERIFY(rig.listen());
        Lines raw;
        QVERIFY(raw.open());
        QVERIFY(raw.hello());
        raw.request(u"settings_set"_s, {{u"settings"_s, QJsonObject{{u"appearance"_s, u"light"_s},
                                                                    {u"incognito"_s, true}}}});
        rig.service.reset();
        kivi::service::Service again(rig.fakes.config());
        QVERIFY(again.listen());
        Lines second;
        QVERIFY(second.open());
        const QJsonObject restarted = second.request(u"status"_s);
        QCOMPARE(statusOf(restarted).value(u"settings"_s).toObject().value(u"incognito"_s).toBool(), false);
        QCOMPARE(statusOf(restarted).value(u"settings"_s).toObject().value(u"appearance"_s).toString(), u"light"_s);
    }

    void quittingWithATakeCommandWaitingIsSafe() {
        Rig rig;
        QVERIFY(rig.listen());
        Lines raw;
        QVERIFY(raw.open());
        rig.fakes.take->defer = true;
        raw.send(u"edit_start"_s);
        QTRY_VERIFY(rig.fakes.take && rig.fakes.take->pending);
        rig.service.reset();
        QTRY_COMPARE(raw.socket.state(), QLocalSocket::UnconnectedState);
    }

    void clearErrorClearsTheSharedNotice() {
        Rig rig;
        QVERIFY(rig.listen());
        Lines raw;
        QVERIFY(raw.open());
        QVERIFY(raw.hello());
        const Message message{QT_TRANSLATE_NOOP("Kivi", "Copied. Press %1."), {u"Ctrl+V"_s}, {}};
        rig.fakes.take->parts.notices.error(message);
        QVERIFY(raw.until([&] { return !raw.events(u"state"_s).isEmpty(); }));
        const QJsonObject shown = raw.request(u"status"_s);
        QCOMPARE(statusOf(shown).value(u"error"_s).toString(), u"Copied. Press Ctrl+V."_s);
        QVERIFY(!statusOf(shown).contains(u"errorSource"_s));
        QVERIFY(!statusOf(shown).contains(u"errorArgs"_s));

        bool sawSource = false;
        for (const QJsonObject &event : raw.events(u"state"_s)) {
            const QJsonObject state = event.value(u"state"_s).toObject();
            const QString source = event.contains(u"errorSource"_s) ? event.value(u"errorSource"_s).toString()
                                                                     : state.value(u"errorSource"_s).toString();
            if (source == u"Copied. Press %1."_s) {
                sawSource = true;
                const QJsonArray args = event.contains(u"errorArgs"_s) ? event.value(u"errorArgs"_s).toArray()
                                                                        : state.value(u"errorArgs"_s).toArray();
                QCOMPARE(args.at(0).toString(), u"Ctrl+V"_s);
                QCOMPARE(state.value(u"error"_s).toString(), u"Copied. Press Ctrl+V."_s);
            }
        }
        QVERIFY(sawSource);

        raw.forget();
        const QJsonObject cleared = raw.request(u"clear_error"_s);
        QVERIFY(cleared.value(u"ok"_s).toBool());
        QCOMPARE(statusOf(cleared).value(u"error"_s).toString(), QString());
        QVERIFY(raw.until([&] { return !raw.events(u"state"_s).isEmpty(); }));
        QCOMPARE(raw.events(u"state"_s).last().value(u"state"_s).toObject().value(u"error"_s).toString(), QString());
    }

    void historyListSearchesAndLimits() {
        Rig rig;
        const QString data = rig.profile.dir.path() + u"/data"_s;
        QVERIFY(seedTake(data, row(u"take-9"_s, u"Ship the build today."_s, u"complete"_s, u"user-1"_s, u"org-1"_s,
                                   u"ws-1"_s, 9)));
        QVERIFY(seedTake(data, row(u"take-10"_s, u"Lunch at one?"_s, u"failed"_s, u"user-1"_s, u"org-1"_s, u"ws-1"_s,
                                   10)));
        QVERIFY(seedTake(data, row(u"take-other"_s, u"Other account"_s, u"complete"_s, u"user-2"_s, u"org-1"_s,
                                   u"ws-1"_s, 11)));
        QVERIFY(rig.listen());
        signIn(rig, kDemo);
        rig.fakes.take->retryable = {u"take-9"_s};
        Lines raw;
        QVERIFY(raw.open());
        QVERIFY(raw.hello());

        const QJsonArray all = itemsOf(statusOf(raw.request(u"history_list"_s)));
        QCOMPARE(all.size(), 2);
        QCOMPARE(all.at(0).toObject().value(u"id"_s).toString(), u"take-10"_s);
        QCOMPARE(all.at(0).toObject().value(u"canRetry"_s).toBool(), false);
        QCOMPARE(all.at(1).toObject().value(u"canRetry"_s).toBool(), true);
        QVERIFY(all.at(0).toObject().value(u"formatted_text"_s).isString());
        QVERIFY(all.at(0).toObject().value(u"duration_ms"_s).isDouble());

        const QJsonArray limited = itemsOf(statusOf(raw.request(u"history_list"_s, {{u"limit"_s, 1}})));
        QCOMPARE(limited.size(), 1);
        QCOMPARE(limited.at(0).toObject().value(u"id"_s).toString(), u"take-10"_s);

        const QJsonArray found = itemsOf(statusOf(raw.request(u"history_list"_s, {{u"query"_s, u"ship"_s}})));
        QCOMPARE(found.size(), 1);
        QCOMPARE(found.at(0).toObject().value(u"id"_s).toString(), u"take-9"_s);
    }

    void historyDeleteAndClear() {
        Rig rig;
        const QString data = rig.profile.dir.path() + u"/data"_s;
        QVERIFY(seedTake(data, row(u"take-9"_s, u"Ship the build today."_s, u"failed"_s, u"user-1"_s, u"org-1"_s,
                                   u"ws-1"_s, 9)));
        QVERIFY(seedTake(data, row(u"take-10"_s, u"Lunch at one?"_s, u"complete"_s, u"user-1"_s, u"org-1"_s,
                                   u"ws-1"_s, 10)));
        QVERIFY(seedAudio(data, u"take-9"_s, u"user-1"_s));
        QVERIFY(rig.listen());
        signIn(rig, kDemo);
        Lines raw;
        QVERIFY(raw.open());
        QVERIFY(raw.hello());

        QJsonObject reply = raw.request(u"history_delete"_s, {{u"takeId"_s, u"take-9"_s}});
        QVERIFY(reply.value(u"ok"_s).toBool());
        QCOMPARE(statusOf(reply), QJsonObject());
        QVERIFY(rig.fakes.take->deletedWhileGone);
        QCOMPARE(rig.fakes.take->deleted, QStringList{u"take-9"_s});
        QVERIFY(!QFile::exists(data + u"/retained-audio/take-9.wav"_s));
        QVERIFY(raw.until([&] { return !raw.events(u"history"_s).isEmpty(); }));

        reply = raw.request(u"history_clear"_s);
        QVERIFY(reply.value(u"ok"_s).toBool());
        QVERIFY(rig.fakes.take->clearedWhileEmpty);
        QCOMPARE(rig.fakes.take->clears, 1);
        QCOMPARE(itemsOf(statusOf(raw.request(u"history_list"_s))).size(), 0);
    }

    void historyDeleteWithoutATakeIdLeavesTheRow() {
        Rig rig;
        const QString data = rig.profile.dir.path() + u"/data"_s;
        QVERIFY(seedTake(data, row(u"take-9"_s, u"Ship the build today."_s, u"failed"_s, u"user-1"_s, u"org-1"_s,
                                   u"ws-1"_s, 9)));
        QVERIFY(seedAudio(data, u"take-9"_s, u"user-1"_s));
        QVERIFY(rig.listen());
        signIn(rig, kDemo);
        Lines raw;
        QVERIFY(raw.open());
        QVERIFY(raw.hello());

        const QJsonObject reply = raw.request(u"history_delete"_s);
        QVERIFY(reply.value(u"ok"_s).toBool());
        QVERIFY(QFile::exists(data + u"/retained-audio/take-9.wav"_s));
        QCOMPARE(itemsOf(statusOf(raw.request(u"history_list"_s))).size(), 1);
        QCOMPARE(rig.fakes.take->deleted, QStringList());
    }

    void clipboardRecordBeforeHelloOmitsErrorSource() {
        Rig rig;
        QVERIFY(rig.listen());
        Lines raw;
        QVERIFY(raw.open());
        const QJsonObject captured = raw.request(u"clipboard_record"_s, {{u"text"_s, u"from the helper"_s},
                                                                         {u"source"_s, u"general"_s}});
        QVERIFY(!captured.value(u"ok"_s).toBool());
        QCOMPARE(captured.value(u"error"_s).toString(), kClipboardSignIn);
        QVERIFY(!captured.contains(u"errorSource"_s));
    }

    void clipboardGetNeedsSignIn() {
        Rig rig;
        QVERIFY(rig.listen());
        Lines raw;
        QVERIFY(raw.open());
        QVERIFY(raw.hello());
        const QJsonObject reply = raw.request(u"clipboard_get"_s);
        QVERIFY(!reply.value(u"ok"_s).toBool());
        QCOMPARE(reply.value(u"error"_s).toString(), kClipboardSignIn);
        QCOMPARE(reply.value(u"errorSource"_s).toString(), kClipboardSignIn);
    }

    void signedInClipboardStartsEmpty() {
        Rig rig;
        QVERIFY(rig.listen());
        Lines raw;
        QVERIFY(raw.open());
        QVERIFY(raw.hello());
        signIn(rig, kDemo);
        const QJsonObject reply = raw.request(u"clipboard_get"_s);
        QVERIFY(reply.value(u"ok"_s).toBool());
        const QJsonObject payload = statusOf(reply);
        QCOMPARE(payload.value(u"enabled"_s).toBool(), false);
        QCOMPARE(payload.value(u"owner"_s).toString(), u"user-1"_s);
        QCOMPARE(payload.value(u"count"_s).toInt(), 0);
        QVERIFY(payload.value(u"rows"_s).isArray());
        QVERIFY(payload.value(u"error"_s).isString());
        QVERIFY(payload.value(u"loading"_s).isBool());
    }

    void clipboardRecordNeedsHistoryEnabled() {
        Rig rig;
        QVERIFY(rig.listen());
        Lines raw;
        QVERIFY(raw.open());
        QVERIFY(raw.hello());
        signIn(rig, kDemo);
        QJsonObject reply = raw.request(u"clipboard_record"_s, {{u"text"_s, u"not kept"_s}});
        QVERIFY(reply.value(u"ok"_s).toBool());
        QCOMPARE(statusOf(reply).value(u"count"_s).toInt(), 0);

        raw.request(u"settings_set"_s, {{u"settings"_s, QJsonObject{{u"clipboardHistory"_s, true}}}});
        QVERIFY(rig.fakes.desktop->watching);
        reply = raw.request(u"clipboard_record"_s, {{u"text"_s, u"first copy"_s}});
        QCOMPARE(statusOf(reply).value(u"count"_s).toInt(), 1);
        const QJsonObject row = statusOf(reply).value(u"rows"_s).toArray().at(0).toObject();
        QCOMPARE(row.value(u"text"_s).toString(), u"first copy"_s);
        QCOMPARE(row.value(u"source"_s).toString(), u"general"_s);
    }

    void unknownClipboardSourceIsRefused() {
        Rig rig;
        QVERIFY(rig.listen());
        Lines raw;
        QVERIFY(raw.open());
        QVERIFY(raw.hello());
        signIn(rig, kDemo);
        raw.request(u"settings_set"_s, {{u"settings"_s, QJsonObject{{u"clipboardHistory"_s, true}}}});
        const QJsonObject reply = raw.request(u"clipboard_record"_s, {{u"text"_s, u"x"_s}, {u"source"_s, u"other"_s}});
        QVERIFY(!reply.value(u"ok"_s).toBool());
        QCOMPARE(reply.value(u"error"_s).toString(), kUnknownSource);
        QCOMPARE(reply.value(u"errorSource"_s).toString(), kUnknownSource);
    }

    void clipboardRemoveNeedsText() {
        Rig rig;
        QVERIFY(rig.listen());
        Lines raw;
        QVERIFY(raw.open());
        QVERIFY(raw.hello());
        signIn(rig, kDemo);
        const QJsonObject reply = raw.request(u"clipboard_remove"_s);
        QVERIFY(!reply.value(u"ok"_s).toBool());
        QCOMPARE(reply.value(u"error"_s).toString(), kMissingText);
    }

    void clipboardRemoveDeletesTheRow() {
        Rig rig;
        QVERIFY(rig.listen());
        Lines raw;
        QVERIFY(raw.open());
        QVERIFY(raw.hello());
        signIn(rig, kDemo);
        raw.request(u"settings_set"_s, {{u"settings"_s, QJsonObject{{u"clipboardHistory"_s, true}}}});
        raw.request(u"clipboard_record"_s, {{u"text"_s, u"first copy"_s}});
        const QJsonObject reply = raw.request(u"clipboard_remove"_s, {{u"text"_s, u"first copy"_s}});
        QVERIFY(reply.value(u"ok"_s).toBool());
        QCOMPARE(statusOf(reply).value(u"count"_s).toInt(), 0);
    }

    void clipboardCopyReportsFailure() {
        Rig rig;
        QVERIFY(rig.listen());
        Lines raw;
        QVERIFY(raw.open());
        QVERIFY(raw.hello());
        signIn(rig, kDemo);
        rig.fakes.desktop->copyOk = false;
        const QJsonObject reply = raw.request(u"clipboard_copy"_s, {{u"text"_s, u"paste me"_s}});
        QVERIFY(!reply.value(u"ok"_s).toBool());
        QCOMPARE(reply.value(u"error"_s).toString(), kCopyFailed);
        QCOMPARE(reply.value(u"errorSource"_s).toString(), kCopyFailed);
    }

    void ownClipboardWriteIsNotRecordedTwice() {
        Rig rig;
        QVERIFY(rig.listen());
        Lines raw;
        QVERIFY(raw.open());
        QVERIFY(raw.hello());
        signIn(rig, kDemo);
        raw.request(u"settings_set"_s, {{u"settings"_s, QJsonObject{{u"clipboardHistory"_s, true}}}});
        rig.fakes.desktop->ownWrites.append(u"paste me"_s);
        raw.forget();
        const QJsonObject reply =
            raw.request(u"clipboard_copy"_s, {{u"text"_s, u"paste me"_s}, {u"source"_s, u"kivi"_s}});
        QVERIFY(reply.value(u"ok"_s).toBool());
        QCOMPARE(statusOf(reply).value(u"count"_s).toInt(), 1);
        QVERIFY(raw.until([&] { return !raw.events(u"clipboard"_s).isEmpty(); }));
        QVERIFY(rig.fakes.desktop->onCopied);
        rig.fakes.desktop->onCopied(u"paste me"_s, {});
        QCOMPARE(statusOf(raw.request(u"clipboard_get"_s)).value(u"count"_s).toInt(), 1);

        rig.fakes.desktop->onCopied(u"from the desktop"_s, {});
        QCOMPARE(statusOf(raw.request(u"clipboard_get"_s)).value(u"count"_s).toInt(), 2);
    }

    void clipboardClearEmptiesTheHistory() {
        Rig rig;
        QVERIFY(rig.listen());
        Lines raw;
        QVERIFY(raw.open());
        QVERIFY(raw.hello());
        signIn(rig, kDemo);
        raw.request(u"settings_set"_s, {{u"settings"_s, QJsonObject{{u"clipboardHistory"_s, true}}}});
        raw.request(u"clipboard_record"_s, {{u"text"_s, u"first copy"_s}});
        const QJsonObject reply = raw.request(u"clipboard_clear"_s);
        QVERIFY(reply.value(u"ok"_s).toBool());
        QCOMPARE(statusOf(reply).value(u"count"_s).toInt(), 0);
    }

    void desktopRequestAccessAndStatus() {
        Rig rig;
        DesktopStatus job;
        job.job = u"paste"_s;
        job.ok = false;
        job.detail = Message{QT_TRANSLATE_NOOP("Kivi", "Kivi can't see which app is focused."), {}, {}};
        job.bindings = {u"bind = SUPER, V, exec, kivi"_s};
        QVERIFY(rig.build());
        rig.fakes.desktop->jobs = {job};
        QVERIFY(rig.service->listen());
        Lines raw;
        QVERIFY(raw.open());
        QVERIFY(raw.hello());
        QVERIFY(rig.fakes.desktop->onStatus);
        rig.fakes.desktop->onStatus(rig.fakes.desktop->jobs);
        QVERIFY(raw.until([&] { return !raw.events(u"desktop"_s).isEmpty(); }));
        const QJsonObject line = raw.events(u"desktop"_s).last().value(u"jobs"_s).toArray().at(0).toObject();
        QCOMPARE(line.value(u"job"_s).toString(), u"paste"_s);
        QCOMPARE(line.value(u"ok"_s).toBool(), false);
        QCOMPARE(line.value(u"detail"_s).toString(), u"Kivi can't see which app is focused."_s);
        QCOMPARE(line.value(u"detailSource"_s).toString(), u"Kivi can't see which app is focused."_s);
        QCOMPARE(line.value(u"detailArgs"_s).toArray().size(), 0);
        QCOMPARE(line.value(u"bindings"_s).toArray().at(0).toString(), u"bind = SUPER, V, exec, kivi"_s);

        const QJsonObject reply = raw.request(u"desktop_request_access"_s);
        QVERIFY(reply.value(u"ok"_s).toBool());
        QCOMPARE(rig.fakes.desktop->accessRequests, 1);
    }

    void statePublishReachesOnlyTheGreetedClient() {
        Rig rig(true);
        QVERIFY(rig.listen());
        Lines quiet;
        QVERIFY(quiet.open());
        Lines raw;
        QVERIFY(raw.open());
        QVERIFY(raw.hello());
        raw.forget();

        rig.fakes.take->snap.phase = u"listening"_s;
        rig.fakes.take->snap.partial = u"hel"_s;
        emit rig.fakes.take->changed();
        QVERIFY(noNewLine(quiet));
        QVERIFY(raw.until([&] { return !raw.events(u"state"_s).isEmpty(); }));
        const QJsonObject state = raw.events(u"state"_s).last().value(u"state"_s).toObject();
        QCOMPARE(state.value(u"phase"_s).toString(), u"listening"_s);
        QCOMPARE(state.value(u"partial"_s).toString(), u"hel"_s);
    }

    void levelIsClamped() {
        Rig rig(true);
        QVERIFY(rig.listen());
        Lines raw;
        QVERIFY(raw.open());
        QVERIFY(raw.hello());
        raw.forget();
        emit rig.fakes.take->level(1.4);
        emit rig.fakes.take->level(-0.2);
        QVERIFY(raw.until([&] { return raw.events(u"level"_s).size() >= 2; }));
        const QList<QJsonObject> levels = raw.events(u"level"_s);
        QCOMPARE(levels.at(levels.size() - 2).value(u"level"_s).toDouble(), 1.0);
        QCOMPARE(levels.last().value(u"level"_s).toDouble(), 0.0);
    }

    void historyChangePublishesItems() {
        Rig rig(true);
        QVERIFY(rig.listen());
        Lines raw;
        QVERIFY(raw.open());
        QVERIFY(raw.hello());
        raw.forget();
        emit rig.fakes.account->historyChanged();
        QVERIFY(raw.until([&] { return !raw.events(u"history"_s).isEmpty(); }));
        QVERIFY(raw.events(u"history"_s).last().value(u"items"_s).isArray());
    }

    void signedOutHistoryListsOnlyLegacy() {
        Rig rig;
        const QString data = rig.profile.dir.path() + u"/data"_s;
        QVERIFY(seedTake(data, row(u"legacy"_s, u"From before accounts"_s, u"complete"_s, {}, {}, {}, 8)));
        QVERIFY(seedTake(data, row(u"kept"_s, u"Stays in the first workspace"_s, u"complete"_s, u"user-1"_s, u"org-1"_s,
                                   u"ws-1"_s, 9)));
        QVERIFY(rig.listen());
        Lines raw;
        QVERIFY(raw.open());
        QVERIFY(raw.hello());
        const QJsonArray before = itemsOf(statusOf(raw.request(u"history_list"_s)));
        QCOMPARE(before.size(), 1);
        QCOMPARE(before.at(0).toObject().value(u"id"_s).toString(), u"legacy"_s);
    }

    void signInAdoptsLegacyRows() {
        Rig rig;
        const QString data = rig.profile.dir.path() + u"/data"_s;
        const QString db = data + u"/history.sqlite"_s;
        QVERIFY(seedTake(data, row(u"legacy"_s, u"From before accounts"_s, u"complete"_s, {}, {}, {}, 8)));
        QVERIFY(seedTake(data, row(u"kept"_s, u"Stays in the first workspace"_s, u"complete"_s, u"user-1"_s, u"org-1"_s,
                                   u"ws-1"_s, 9)));
        QVERIFY(rig.listen());
        Lines raw;
        QVERIFY(raw.open());
        QVERIFY(raw.hello());
        signIn(rig, kDemo);
        QCOMPARE(rig.fakes.take->ownerAtScope, u"user-1"_s);
        QCOMPARE(rig.fakes.take->orgAtScope, u"org-1"_s);
        QCOMPARE(rig.fakes.take->workspaceAtScope, u"ws-1"_s);
        QCOMPARE(sqlValue(db, u"SELECT owner_id FROM takes WHERE id = 'legacy'"_s), u"user-1"_s);
        QCOMPARE(sqlValue(db, u"SELECT workspace_id FROM takes WHERE id = 'legacy'"_s), u"ws-1"_s);
        QCOMPARE(itemsOf(statusOf(raw.request(u"history_list"_s))).size(), 2);
    }

    void workspaceChangeKeepsRowsAndClipboard() {
        Rig rig;
        const QString data = rig.profile.dir.path() + u"/data"_s;
        const QString db = data + u"/history.sqlite"_s;
        QVERIFY(seedTake(data, row(u"kept"_s, u"Stays in the first workspace"_s, u"complete"_s, u"user-1"_s, u"org-1"_s,
                                   u"ws-1"_s, 9)));
        QVERIFY(seedAudio(data, u"kept"_s, u"user-1"_s));
        QVERIFY(rig.listen());
        Lines raw;
        QVERIFY(raw.open());
        QVERIFY(raw.hello());
        signIn(rig, kDemo);
        raw.request(u"settings_set"_s, {{u"settings"_s, QJsonObject{{u"clipboardHistory"_s, true}}}});
        raw.request(u"clipboard_record"_s, {{u"text"_s, u"keep this"_s}});
        QVERIFY(rig.fakes.desktop->watching);

        const int scopes = rig.fakes.take->scopeChanges;
        signIn(rig, {u"user-1"_s, u"org-1"_s, u"ws-2"_s});
        QVERIFY(rig.fakes.take->scopeChanges > scopes);
        QCOMPARE(rig.fakes.take->signOuts, 0);
        QCOMPARE(rig.fakes.take->workspaceAtScope, u"ws-2"_s);
        QCOMPARE(sqlValue(db, u"SELECT workspace_id FROM takes WHERE id = 'kept'"_s), u"ws-1"_s);
        QCOMPARE(statusOf(raw.request(u"clipboard_get"_s)).value(u"count"_s).toInt(), 1);
        QVERIFY(QFile::exists(data + u"/retained-audio/kept.wav"_s));
        QVERIFY(rig.fakes.desktop->watching);
    }

    void signOutHidesHistoryAndStopsTheWatcher() {
        Rig rig;
        const QString data = rig.profile.dir.path() + u"/data"_s;
        const QString db = data + u"/history.sqlite"_s;
        QVERIFY(seedTake(data, row(u"kept"_s, u"Stays in the first workspace"_s, u"complete"_s, u"user-1"_s, u"org-1"_s,
                                   u"ws-1"_s, 9)));
        QVERIFY(seedAudio(data, u"other-audio"_s, u"user-2"_s));
        QVERIFY(rig.listen());
        Lines raw;
        QVERIFY(raw.open());
        QVERIFY(raw.hello());
        signIn(rig, kDemo);
        raw.request(u"settings_set"_s, {{u"settings"_s, QJsonObject{{u"clipboardHistory"_s, true}}}});
        QVERIFY(rig.fakes.desktop->watching);
        signOut(rig);
        QCOMPARE(itemsOf(statusOf(raw.request(u"history_list"_s))).size(), 0);
        QCOMPARE(sqlValue(db, u"SELECT owner_id FROM takes WHERE id = 'kept'"_s), u"user-1"_s);
        QVERIFY(QFile::exists(data + u"/retained-audio/other-audio.wav"_s));
        QVERIFY(!rig.fakes.desktop->watching);
        const QJsonObject after = raw.request(u"status"_s);
        QCOMPARE(statusOf(after).value(u"signedIn"_s).toBool(), false);
        QCOMPARE(statusOf(after).value(u"email"_s).toString(), QString());
    }

    void turningRetentionOffDropsRecordings() {
        Rig rig;
        const QString data = rig.profile.dir.path() + u"/data"_s;
        QVERIFY(seedAudio(data, u"take-9"_s, u"user-1"_s));
        QVERIFY(seedAudio(data, u"take-other"_s, u"user-2"_s));
        QVERIFY(rig.listen());
        signIn(rig, kDemo);
        Lines raw;
        QVERIFY(raw.open());
        QVERIFY(raw.hello());
        raw.forget();
        const QJsonObject reply = raw.request(
            u"settings_set"_s, {{u"settings"_s, QJsonObject{{u"retainFailedTakeAudio"_s, false}}}});
        QVERIFY(reply.value(u"ok"_s).toBool());
        QCOMPARE(statusOf(reply).value(u"settings"_s).toObject().value(u"retainFailedTakeAudio"_s).toBool(), false);
        QCOMPARE(rig.fakes.take->discards, 1);
        QVERIFY(rig.fakes.take->discardedWhileEmpty);
        QVERIFY(!QFile::exists(data + u"/retained-audio/take-9.wav"_s));
        QVERIFY(!QFile::exists(data + u"/retained-audio/take-other.wav"_s));
        QVERIFY(raw.until([&] { return !raw.events(u"history"_s).isEmpty() && !raw.events(u"state"_s).isEmpty(); }));
    }

    void clipboardWatcherStartsAndStops() {
        Rig rig;
        QVERIFY(rig.listen());
        QVERIFY(!rig.fakes.desktop->watching);
        signIn(rig, kDemo);
        QVERIFY(!rig.fakes.desktop->watching);
        Lines raw;
        QVERIFY(raw.open());
        QVERIFY(raw.hello());
        raw.request(u"settings_set"_s, {{u"settings"_s, QJsonObject{{u"clipboardHistory"_s, true}}}});
        QVERIFY(rig.fakes.desktop->watching);
        QVERIFY(rig.fakes.desktop->onCopied);

        raw.request(u"settings_set"_s, {{u"settings"_s, QJsonObject{{u"incognito"_s, true}}}});
        QVERIFY(!rig.fakes.desktop->watching);
        const QJsonObject ignored = raw.request(u"clipboard_record"_s, {{u"text"_s, u"secret"_s}});
        QCOMPARE(statusOf(ignored).value(u"count"_s).toInt(), 0);

        raw.request(u"settings_set"_s, {{u"settings"_s, QJsonObject{{u"incognito"_s, false}}}});
        QVERIFY(rig.fakes.desktop->watching);
        raw.forget();
        rig.fakes.desktop->onCopied({}, Message::text(kCaptureStopped));
        QVERIFY(raw.until([&] { return !raw.events(u"clipboard"_s).isEmpty(); }));
        QCOMPARE(raw.events(u"clipboard"_s).last().value(u"error"_s).toString(), kCaptureStopped);

        raw.request(u"settings_set"_s, {{u"settings"_s, QJsonObject{{u"clipboardHistory"_s, false}}}});
        QVERIFY(!rig.fakes.desktop->watching);
    }

    void hotkeysStartAndStopATake() {
        Rig rig(true);
        QVERIFY(rig.listen());
        QVERIFY(rig.fakes.desktop->hotkeyCalls >= 1);
        QVERIFY(rig.fakes.desktop->onHotkey);

        rig.fakes.desktop->onHotkey(HotkeyEvent{HotkeyEvent::Dictate, true});
        QCOMPARE(rig.fakes.take->calls.last().command, TakeCommand::Start);
        rig.fakes.desktop->onHotkey(HotkeyEvent{HotkeyEvent::Dictate, false});
        QCOMPARE(rig.fakes.take->calls.last().command, TakeCommand::Stop);
        rig.fakes.desktop->onHotkey(HotkeyEvent{HotkeyEvent::Edit, true});
        QCOMPARE(rig.fakes.take->calls.last().command, TakeCommand::EditStart);
        rig.fakes.desktop->onHotkey(HotkeyEvent{HotkeyEvent::Edit, false});
        QCOMPARE(rig.fakes.take->calls.last().command, TakeCommand::EditStop);
    }

    void onlyTalkAndEditKeysStartTakes() {
        Rig rig(true);
        QVERIFY(rig.listen());
        rig.fakes.desktop->onHotkey(HotkeyEvent{HotkeyEvent::PasteLast, true});
        rig.fakes.desktop->onHotkey(HotkeyEvent{HotkeyEvent::PasteLast, false});
        rig.fakes.desktop->onHotkey(HotkeyEvent{HotkeyEvent::Cancel, true});
        QCOMPARE(rig.fakes.take->calls.size(), 0);
    }

    void theDesktopsOwnKeysAreBoundUntilOthersAreChosen() {
        Rig rig(true);
        QVERIFY(rig.listen());
        const QList<Shortcuts> &bindings = rig.fakes.desktop->bindings;
        QCOMPARE(bindings.size(), 1);
        QCOMPARE(bindings.last().dictate->storage(), u"Alt_R"_s);
        QCOMPARE(bindings.last().edit->storage(), u"Super+Alt+E"_s);
        QVERIFY(!bindings.last().pasteLast);

        Lines raw;
        QVERIFY(raw.open());
        QVERIFY(raw.hello());
        const auto set = [&](const QJsonObject &changes) {
            QVERIFY(raw.request(u"settings_set"_s, {{u"settings"_s, changes}}).value(u"ok"_s).toBool());
        };
        set({{u"hotkeyChord"_s, u"Ctrl+Alt+Space"_s}, {u"heyKiviChord"_s, u""_s}, {u"pasteLastChord"_s, u"Super+V"_s}});
        QCOMPARE(bindings.size(), 2);
        QCOMPARE(bindings.last().dictate->storage(), u"Ctrl+Alt+Space"_s);
        QVERIFY(!bindings.last().edit);
        QCOMPARE(bindings.last().pasteLast->storage(), u"Super+V"_s);

        set({{u"sounds"_s, true}});
        QCOMPARE(bindings.size(), 2);

        set({{u"hotkeyChord"_s, QJsonValue::Null}, {u"heyKiviChord"_s, QJsonValue::Null}});
        QCOMPARE(bindings.size(), 3);
        QCOMPARE(bindings.last().dictate->storage(), u"Alt_R"_s);
        QCOMPARE(bindings.last().edit->storage(), u"Super+Alt+E"_s);
    }

    void windowsHearWhatIsBound() {
        Rig rig(true);
        QVERIFY(rig.build());
        BoundShortcut talk;
        talk.bound = true;
        talk.keys = u"Right Alt"_s;
        talk.hold = true;
        talk.change = BoundShortcut::Config;
        talk.lines = {u"bind = , Alt_R, exec, kivi"_s};
        talk.problem = Message{QT_TRANSLATE_NOOP("Kivi", "Kivi can't see which app is focused."), {}, {}};
        rig.fakes.desktop->bound = {talk};
        rig.fakes.desktop->escapeGrabs = true;
        QVERIFY(rig.service->listen());
        Lines raw;
        QVERIFY(raw.open());
        QVERIFY(raw.hello());
        QVERIFY(rig.fakes.desktop->onBound);
        rig.fakes.desktop->onBound(rig.fakes.desktop->bound);
        QVERIFY(raw.until([&] { return !raw.events(u"hotkeys"_s).isEmpty(); }));
        const QJsonObject event = raw.events(u"hotkeys"_s).last();
        QVERIFY(event.value(u"canGrabEscape"_s).toBool());
        QCOMPARE(event.value(u"defaults"_s).toObject().value(u"dictate"_s).toString(), u"Alt_R"_s);
        QCOMPARE(event.value(u"defaults"_s).toObject().value(u"pasteLast"_s).toString(), u""_s);
        const QJsonObject line = event.value(u"bound"_s).toArray().at(0).toObject();
        QCOMPARE(line.value(u"action"_s).toString(), u"dictate"_s);
        QCOMPARE(line.value(u"bound"_s).toBool(), true);
        QCOMPARE(line.value(u"keys"_s).toString(), u"Right Alt"_s);
        QCOMPARE(line.value(u"hold"_s).toBool(), true);
        QCOMPARE(line.value(u"change"_s).toString(), u"config"_s);
        QCOMPARE(line.value(u"lines"_s).toArray().at(0).toString(), u"bind = , Alt_R, exec, kivi"_s);
        QCOMPARE(line.value(u"errorSource"_s).toString(), u"Kivi can't see which app is focused."_s);
    }

    void onlyOneServiceOwnsTheSocket() {
        ServiceProfile profile;
        ServiceFakes firstFakes;
        auto first = std::make_unique<kivi::service::Service>(firstFakes.config());
        QVERIFY(first->listen());
        ServiceFakes secondFakes;
        kivi::service::Service second(secondFakes.config());
        QVERIFY(!second.listen());
        QCOMPARE(secondFakes.account->startCalls, 0);
        QVERIFY(QFile::remove(KiviPaths::socketPath()));
        QVERIFY(!second.listen());
        first.reset();
        QVERIFY(second.listen());
        QCOMPARE(secondFakes.account->startCalls, 1);
    }

    void theAccountCanPurgeThePasteText() {
        Rig rig(true);
        QVERIFY(rig.listen());
        signIn(rig, kDemo);
        const QDateTime at = QDateTime::fromString(u"2020-01-02T03:04:05.006Z"_s, Qt::ISODateWithMs);
        QVERIFY(rig.fakes.take->parts.history.add(dictated(u"mine"_s, u"paste me"_s, kDemo.workspaceId, at)));
        emit rig.fakes.take->historyChanged();
        QCOMPARE(rig.fakes.account->parts.textRing.latest(), u"paste me"_s);

        DeletionPurge purge;
        purge.owner = kDemo.userId;
        purge.orgId = kDemo.orgId;
        purge.workspaceId = kDemo.workspaceId;
        purge.beforeUtc = at.addSecs(1);
        QVERIFY(rig.fakes.account->parts.textRing.purge(purge));
        QVERIFY(rig.fakes.account->parts.textRing.latest().isEmpty());
    }

    void anotherWorkspaceIsNotThePasteText() {
        Rig rig(true);
        QVERIFY(rig.listen());
        signIn(rig, kDemo);
        const QDateTime older = QDateTime::fromString(u"2020-01-02T03:04:05.006Z"_s, Qt::ISODateWithMs);
        HistoryStore &history = rig.fakes.take->parts.history;
        QVERIFY(history.add(dictated(u"other"_s, u"other workspace"_s, u"ws-other"_s, older.addSecs(60))));
        QVERIFY(history.add(dictated(u"mine"_s, u"mine"_s, kDemo.workspaceId, older)));
        emit rig.fakes.take->historyChanged();

        const QJsonArray entries = ringEntries();
        QCOMPARE(entries.size(), 1);
        QCOMPARE(entries.at(0).toObject().value(u"text"_s).toString(), u"mine"_s);
    }

    void thePasteTextKeepsTheTakesTime() {
        Rig rig(true);
        QVERIFY(rig.listen());
        signIn(rig, kDemo);
        const QDateTime at = QDateTime::fromString(u"2020-01-02T03:04:05.006Z"_s, Qt::ISODateWithMs);
        QVERIFY(rig.fakes.take->parts.history.add(dictated(u"mine"_s, u"mine"_s, kDemo.workspaceId, at)));
        emit rig.fakes.take->historyChanged();

        const QJsonArray entries = ringEntries();
        QCOMPARE(entries.size(), 1);
        QCOMPARE(entries.at(0).toObject().value(u"at"_s).toString(), at.toUTC().toString(Qt::ISODateWithMs));
    }

    void aRepeatedHistoryChangeDoesNotRewriteTheRing() {
        Rig rig(true);
        QVERIFY(rig.listen());
        signIn(rig, kDemo);
        const QDateTime at = QDateTime::fromString(u"2020-01-02T03:04:05.006Z"_s, Qt::ISODateWithMs);
        QVERIFY(rig.fakes.take->parts.history.add(dictated(u"mine"_s, u"mine"_s, kDemo.workspaceId, at)));
        emit rig.fakes.take->historyChanged();

        QFile file(KiviPaths::textRingFile());
        QVERIFY(file.open(QIODevice::ReadOnly));
        const QByteArray first = file.readAll();
        file.close();
        emit rig.fakes.take->historyChanged();
        QVERIFY(file.open(QIODevice::ReadOnly));
        QCOMPARE(file.readAll(), first);
    }

    void pasteLastCommandPastesTheNewestText() {
        Rig rig(true);
        QVERIFY(rig.listen());
        signIn(rig, kDemo);
        const QDateTime at = QDateTime::fromString(u"2020-01-02T03:04:05.006Z"_s, Qt::ISODateWithMs);
        QVERIFY(rig.fakes.take->parts.history.add(dictated(u"mine"_s, u"paste me"_s, kDemo.workspaceId, at)));
        emit rig.fakes.take->historyChanged();
        rig.fakes.desktop->focused = FocusedWindow{u"notes"_s, u"Notes"_s, u"w1"_s, 42};

        Lines raw;
        QVERIFY(raw.open());
        const QJsonObject reply = raw.request(u"paste_last"_s);
        QVERIFY(reply.value(u"ok"_s).toBool());
        QTRY_COMPARE(rig.fakes.desktop->pasted, QStringList{u"paste me"_s});
        QVERIFY(!rig.fakes.desktop->requireSameWindow);
    }

    void thePasteErrorKeepsTheDesktopsMessage() {
        Rig rig(true);
        QFile settingsFile(rig.profile.dir.path() + u"/config/settings.json"_s);
        QVERIFY(settingsFile.open(QIODevice::ReadOnly));
        QJsonObject settings = QJsonDocument::fromJson(settingsFile.readAll()).object();
        settingsFile.close();
        settings.insert(u"pasteLastChord"_s, u"Ctrl+Alt+P"_s);
        QVERIFY(write(rig.profile.dir.path() + u"/config/settings.json"_s, QJsonDocument(settings).toJson()));
        QVERIFY(rig.listen());
        signIn(rig, kDemo);
        const QDateTime at = QDateTime::fromString(u"2020-01-02T03:04:05.006Z"_s, Qt::ISODateWithMs);
        QVERIFY(rig.fakes.take->parts.history.add(dictated(u"mine"_s, u"paste me"_s, kDemo.workspaceId, at)));
        emit rig.fakes.take->historyChanged();
        rig.fakes.desktop->focused = FocusedWindow{u"notes"_s, u"Notes"_s, u"w1"_s, 42};
        rig.fakes.desktop->deliveryResult =
            DeliveryResult{false, false, Message{QT_TRANSLATE_NOOP("Kivi", "The window refused the paste."), {}, {}}};

        Lines raw;
        QVERIFY(raw.open());
        QVERIFY(raw.hello());
        raw.forget();
        rig.fakes.desktop->onHotkey(HotkeyEvent{HotkeyEvent::PasteLast, true});
        QVERIFY(raw.until([&] { return !raw.events(u"state"_s).isEmpty(); }));
        const QJsonObject state = raw.events(u"state"_s).last().value(u"state"_s).toObject();
        QCOMPARE(state.value(u"pasteLastError"_s).toString(), u"The window refused the paste."_s);
        QCOMPARE(state.value(u"pasteLastErrorSource"_s).toString(), u"The window refused the paste."_s);
        QCOMPARE(state.value(u"pasteLastErrorArgs"_s).toArray().size(), 0);
        const QJsonObject status = raw.request(u"status"_s);
        QVERIFY(!statusOf(status).contains(u"pasteLastError"_s));
    }

    void shutdownAsksTheServiceToStop() {
        Rig rig;
        QVERIFY(rig.listen());
        QSignalSpy spy(rig.service.get(), &kivi::service::Service::shutdownRequested);
        Lines raw;
        QVERIFY(raw.open());
        const QJsonObject reply = raw.request(u"shutdown"_s);
        QVERIFY(reply.value(u"ok"_s).toBool());
        QCOMPARE(spy.count(), 1);
    }
};

QTEST_MAIN(ServiceTests)
#include "service_tests.moc"
