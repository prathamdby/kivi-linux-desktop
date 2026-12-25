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
#include <QtTest>

#include "core/paths.h"
#include "ipc/client.h"
#include "ipc/protocol.h"
#include "store/history.h"
#include "store/retainedaudio.h"

#include "support/files.h"
#include "support/service_fakes.h"

using namespace support;

namespace {

const QString kUpdated = QStringLiteral("Kivi was updated. Close this window and open it again.");
const QString kClipboardSignIn = QStringLiteral("Sign in to manage clipboard history.");
const QString kMissingSettings = QStringLiteral("Missing settings.");
const QString kUnknownSource = QStringLiteral("Unknown clipboard source.");
const QString kMissingText = QStringLiteral("Missing clipboard text.");
const QString kCopyFailed = QStringLiteral("Could not copy to the clipboard.");

const QStringList kStatusKeys = {
    QStringLiteral("busy"),         QStringLiteral("email"),
    QStringLiteral("error"),        QStringLiteral("lastRaw"),
    QStringLiteral("lastTakeId"),   QStringLiteral("lastTakeRetryable"),
    QStringLiteral("lastTakeStatus"), QStringLiteral("lastText"),
    QStringLiteral("name"),         QStringLiteral("oauthPending"),
    QStringLiteral("otpSent"),      QStringLiteral("outputWarning"),
    QStringLiteral("partial"),      QStringLiteral("pendingEmail"),
    QStringLiteral("phase"),        QStringLiteral("retrying"),
    QStringLiteral("settings"),     QStringLiteral("signedIn"),
};

const QStringList kSettingKeys = {
    QStringLiteral("appearance"),
    QStringLiteral("audioWhenDictating"),
    QStringLiteral("autoPaste"),
    QStringLiteral("clipboardHistory"),
    QStringLiteral("idleTimeoutSecs"),
    QStringLiteral("incognito"),
    QStringLiteral("inputDevice"),
    QStringLiteral("languageHint"),
    QStringLiteral("pillPosition"),
    QStringLiteral("pillScale"),
    QStringLiteral("pillVisibility"),
    QStringLiteral("retainFailedTakeAudio"),
    QStringLiteral("screenContext"),
    QStringLiteral("sounds"),
    QStringLiteral("stylePreset"),
    QStringLiteral("voiceSendAllowTerminals"),
    QStringLiteral("voiceSendAllowUnverifiedFocus"),
    QStringLiteral("voiceSendAutoStop"),
    QStringLiteral("voiceSendEnabled"),
    QStringLiteral("voiceSendPressEnter"),
    QStringLiteral("voiceSendTrigger"),
};

void settle() { QCoreApplication::processEvents(); }

QJsonObject goldenStatus() {
    QFile file(QStringLiteral(KIVI_TEST_DATA_DIR "/golden/control_signed_out.json"));
    if (!file.open(QIODevice::ReadOnly))
        return {};
    return QJsonDocument::fromJson(file.readAll())
        .array()
        .at(0)
        .toObject()
        .value(QStringLiteral("reply"))
        .toObject()
        .value(QStringLiteral("result"))
        .toObject();
}

QString sqlValue(const QString &path, const QString &statement) {
    const QString name = QStringLiteral("probe-%1").arg(QUuid::createUuid().toString(QUuid::Id128));
    QString value;
    {
        QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), name);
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
    HistoryStore history(dataDir + QStringLiteral("/history.sqlite"));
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
    record.appName = QStringLiteral("firefox");
    record.appClass = QStringLiteral("firefox");
    record.durationMs = 1500;
    record.ownerId = owner;
    record.orgId = org;
    record.workspaceId = workspace;
    return record;
}

bool seedAudio(const QString &dataDir, const QString &takeId, const QString &owner) {
    Kivi::RetainedAudioStore store(dataDir + QStringLiteral("/retained-audio"));
    return store.save(takeId, owner, QByteArray(320, '\x01'), 16000, 1);
}

class Lines {
public:
    bool open() {
        socket.connectToServer(KiviPaths::socketPath());
        return socket.waitForConnected(2000);
    }

    int send(const QString &command, const QJsonObject &args = {}) {
        QJsonObject request{{QStringLiteral("id"), ++nextId}, {QStringLiteral("command"), command}};
        for (auto it = args.constBegin(); it != args.constEnd(); ++it)
            request.insert(it.key(), it.value());
        socket.write(QJsonDocument(request).toJson(QJsonDocument::Compact) + '\n');
        socket.flush();
        return nextId;
    }

    void pull(int waitMs) {
        if (socket.bytesAvailable() == 0)
            socket.waitForReadyRead(waitMs);
        buffer.append(socket.readAll());
        int newline = -1;
        while ((newline = buffer.indexOf('\n')) >= 0) {
            const QJsonDocument document = QJsonDocument::fromJson(buffer.left(newline).trimmed());
            buffer.remove(0, newline + 1);
            if (document.isObject())
                lines.append(document.object());
        }
    }

    QJsonObject request(const QString &command, const QJsonObject &args = {}, int waitMs = 2000) {
        const int id = send(command, args);
        QElapsedTimer timer;
        timer.start();
        while (timer.elapsed() < waitMs) {
            settle();
            pull(30);
            for (int i = lines.size() - 1; i >= 0; --i) {
                const QJsonObject &line = lines.at(i);
                if (!line.contains(QStringLiteral("event")) && line.value(QStringLiteral("id")).toInt() == id)
                    return line;
            }
        }
        return {};
    }

    bool hello() {
        const QJsonObject reply = request(QStringLiteral("hello"),
                                           {{QStringLiteral("protocol"), kivi::ipc::kProtocol},
                                            {QStringLiteral("version"), QStringLiteral("0.2.0")},
                                            {QStringLiteral("role"), QStringLiteral("window")}});
        settle();
        pull(50);
        return reply.value(QStringLiteral("ok")).toBool()
               && reply.value(QStringLiteral("result")).toObject().value(QStringLiteral("protocol")).toInt()
                      == kivi::ipc::kProtocol;
    }

    QList<QJsonObject> events(const QString &topic) const {
        QList<QJsonObject> found;
        for (const QJsonObject &line : lines) {
            if (line.value(QStringLiteral("event")).toString() == topic)
                found.append(line);
        }
        return found;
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
        QDir().mkpath(profile.dir.path() + QStringLiteral("/config"));
        write(profile.dir.path() + QStringLiteral("/config/settings.json"),
              QJsonDocument(QJsonObject{{QStringLiteral("sounds"), false},
                                        {QStringLiteral("audioWhenDictating"), QStringLiteral("keepPlaying")}})
                  .toJson());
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

void signIn(Rig &rig, const AccountScope &scope, const QString &email = QStringLiteral("demo@example.com"),
            const QString &name = QStringLiteral("Demo User")) {
    rig.fakes.account->current = scope;
    rig.fakes.account->signIn.signedIn = true;
    rig.fakes.account->signIn.email = email;
    rig.fakes.account->signIn.name = name;
    emit rig.fakes.account->scopeChanged();
    emit rig.fakes.account->signInStateChanged();
    settle();
}

void signOut(Rig &rig) {
    rig.fakes.account->current.reset();
    rig.fakes.account->signIn = {};
    emit rig.fakes.account->scopeChanged();
    emit rig.fakes.account->signInStateChanged();
    settle();
}

QJsonObject statusOf(const QJsonObject &reply) { return reply.value(QStringLiteral("result")).toObject(); }

void expectStatusShape(const QJsonObject &result) {
    const QStringList keys = result.keys();
    QCOMPARE(QSet<QString>(keys.cbegin(), keys.cend()), QSet<QString>(kStatusKeys.cbegin(), kStatusKeys.cend()));
    const QStringList strings = {QStringLiteral("email"),       QStringLiteral("error"),
                                 QStringLiteral("lastRaw"),     QStringLiteral("lastTakeId"),
                                 QStringLiteral("lastTakeStatus"), QStringLiteral("lastText"),
                                 QStringLiteral("name"),        QStringLiteral("outputWarning"),
                                 QStringLiteral("partial"),     QStringLiteral("pendingEmail"),
                                 QStringLiteral("phase")};
    for (const QString &key : strings)
        QVERIFY2(result.value(key).isString(), qPrintable(key));
    for (const QString &key : {QStringLiteral("busy"), QStringLiteral("lastTakeRetryable"), QStringLiteral("oauthPending"),
                               QStringLiteral("otpSent"), QStringLiteral("retrying"), QStringLiteral("signedIn")})
        QVERIFY2(result.value(key).isBool(), qPrintable(key));
    const QJsonObject settings = result.value(QStringLiteral("settings")).toObject();
    const QStringList settingKeys = settings.keys();
    QCOMPARE(QSet<QString>(settingKeys.cbegin(), settingKeys.cend()),
             QSet<QString>(kSettingKeys.cbegin(), kSettingKeys.cend()));
    QVERIFY(settings.value(QStringLiteral("idleTimeoutSecs")).isDouble());
    QVERIFY(settings.value(QStringLiteral("pillScale")).isDouble());
    QVERIFY(settings.value(QStringLiteral("autoPaste")).isBool());
    QVERIFY(settings.value(QStringLiteral("languageHint")).isString());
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
        const QJsonObject reply = raw.request(QStringLiteral("status"));
        QVERIFY(reply.value(QStringLiteral("ok")).toBool());
        const QJsonObject result = statusOf(reply);
        expectStatusShape(result);
        QCOMPARE(result, goldenStatus());
        QCOMPARE(raw.events(QStringLiteral("state")).size(), 0);

        kivi::ipc::Client client(QStringLiteral("window"));
        client.connectToService();
        QTRY_VERIFY(client.connected());
        QJsonObject throughClient;
        bool done = false;
        client.request(QStringLiteral("status"), {}, &client,
                       [&](bool ok, const QJsonObject &body, const Message &) {
                           throughClient = body;
                           done = ok;
                       });
        QTRY_VERIFY(done);
        QCOMPARE(throughClient, goldenStatus());
    }

    void controlCommandsNeedNoHello() {
        Rig rig(true);
        QVERIFY(rig.listen());
        Lines raw;
        QVERIFY(raw.open());
        const QList<QPair<QString, TakeCommand>> commands = {
            {QStringLiteral("start"), TakeCommand::Start},
            {QStringLiteral("stop"), TakeCommand::Stop},
            {QStringLiteral("toggle"), TakeCommand::Toggle},
            {QStringLiteral("cancel"), TakeCommand::Cancel},
            {QStringLiteral("edit_start"), TakeCommand::EditStart},
            {QStringLiteral("edit_stop"), TakeCommand::EditStop},
            {QStringLiteral("edit_toggle"), TakeCommand::EditToggle},
            {QStringLiteral("edit_cancel"), TakeCommand::EditCancel},
        };
        for (const auto &command : commands) {
            rig.fakes.take->snap.phase = QStringLiteral("listening");
            const QJsonObject reply = raw.request(command.first);
            QVERIFY2(reply.value(QStringLiteral("ok")).toBool(), qPrintable(command.first));
            QCOMPARE(statusOf(reply).value(QStringLiteral("phase")).toString(), QStringLiteral("listening"));
            QCOMPARE(rig.fakes.take->calls.last().command, command.second);
            QCOMPARE(rig.fakes.take->calls.last().takeId, QString());
            QVERIFY(!reply.contains(QStringLiteral("errorSource")));
        }
        QCOMPARE(raw.events(QStringLiteral("state")).size(), 0);

        rig.fakes.take->accept = false;
        rig.fakes.take->failure =
            Message{QT_TRANSLATE_NOOP("Kivi", "Sign in with your Sarvam account first."), {}, {}};
        const QJsonObject refused = raw.request(QStringLiteral("start"));
        QVERIFY(!refused.value(QStringLiteral("ok")).toBool());
        QCOMPARE(refused.value(QStringLiteral("error")).toString(),
                 QStringLiteral("Sign in with your Sarvam account first."));
        QVERIFY(!refused.contains(QStringLiteral("errorSource")));
    }

    void appCommandsNeedHello() {
        Rig rig;
        QVERIFY(rig.listen());
        Lines raw;
        QVERIFY(raw.open());
        for (const char *command : {"settings_set", "clear_error", "history_list", "history_delete", "history_clear",
                                    "clipboard_get", "clipboard_remove", "clipboard_clear", "clipboard_copy",
                                    "desktop_request_access", "take_retry", "take_retry_all"}) {
            const QJsonObject reply = raw.request(QString::fromLatin1(command));
            QVERIFY2(!reply.value(QStringLiteral("ok")).toBool(), command);
            QCOMPARE(reply.value(QStringLiteral("error")).toString(), kUpdated);
        }
        QCOMPARE(rig.fakes.take->calls.size(), 0);
        QCOMPARE(rig.fakes.desktop->accessRequests, 0);

        QVERIFY(raw.hello());
        QStringList topics;
        for (const QJsonObject &line : raw.lines) {
            const QString topic = line.value(QStringLiteral("event")).toString();
            if (!topic.isEmpty())
                topics.append(topic);
        }
        for (const char *topic : {"state", "history", "shortcuts", "clipboard", "memory", "privacy", "styles", "usage"})
            QVERIFY2(topics.contains(QString::fromLatin1(topic)), topic);
    }

    void takeRetryNeedsHelloAndUsesTakeId() {
        Rig rig(true);
        QVERIFY(rig.listen());
        Lines raw;
        QVERIFY(raw.open());
        QVERIFY(raw.hello());
        rig.fakes.take->snap.phase = QStringLiteral("connecting");
        rig.fakes.take->snap.retrying = true;
        const QJsonObject reply =
            raw.request(QStringLiteral("take_retry"), {{QStringLiteral("takeId"), QStringLiteral("take-9")}});
        QVERIFY(reply.value(QStringLiteral("ok")).toBool());
        QCOMPARE(statusOf(reply).value(QStringLiteral("phase")).toString(), QStringLiteral("connecting"));
        QCOMPARE(statusOf(reply).value(QStringLiteral("retrying")).toBool(), true);
        QCOMPARE(rig.fakes.take->calls.last().command, TakeCommand::Retry);
        QCOMPARE(rig.fakes.take->calls.last().takeId, QStringLiteral("take-9"));

        raw.request(QStringLiteral("take_retry_all"));
        QCOMPARE(rig.fakes.take->calls.last().command, TakeCommand::RetryAll);

        rig.fakes.take->defer = true;
        const int id = raw.send(QStringLiteral("take_retry"), {{QStringLiteral("takeId"), QStringLiteral("take-8")}});
        settle();
        raw.pull(40);
        for (const QJsonObject &line : raw.lines)
            QVERIFY(line.value(QStringLiteral("id")).toInt() != id || line.contains(QStringLiteral("event")));
        rig.fakes.take->result = QJsonObject{{QStringLiteral("nope"), true}};
        rig.fakes.take->finish(std::move(rig.fakes.take->pending));
        const QJsonObject late = raw.request(QStringLiteral("status"));
        Q_UNUSED(late)
        raw.pull(40);
        int replies = 0;
        for (const QJsonObject &line : raw.lines) {
            if (line.value(QStringLiteral("id")).toInt() == id && !line.contains(QStringLiteral("event"))) {
                ++replies;
                QVERIFY(line.value(QStringLiteral("ok")).toBool());
                QVERIFY(statusOf(line).contains(QStringLiteral("phase")));
                QVERIFY(!statusOf(line).contains(QStringLiteral("nope")));
            }
        }
        QCOMPARE(replies, 1);
    }

    void settingsSetChangesOnlyGivenKeys() {
        Rig rig;
        QVERIFY(rig.listen());
        Lines raw;
        QVERIFY(raw.open());
        QVERIFY(raw.hello());

        const QJsonObject missing = raw.request(QStringLiteral("settings_set"));
        QVERIFY(!missing.value(QStringLiteral("ok")).toBool());
        QCOMPARE(missing.value(QStringLiteral("error")).toString(), kMissingSettings);

        QJsonObject reply = raw.request(QStringLiteral("settings_set"),
                                        {{QStringLiteral("settings"),
                                          QJsonObject{{QStringLiteral("appearance"), QStringLiteral("light")},
                                                      {QStringLiteral("languageHint"), QStringLiteral("hi-IN")},
                                                      {QStringLiteral("voiceSendTrigger"), QStringLiteral("Send now!")},
                                                      {QStringLiteral("idleTimeoutSecs"), 1}}}});
        QVERIFY(reply.value(QStringLiteral("ok")).toBool());
        QJsonObject settings = statusOf(reply).value(QStringLiteral("settings")).toObject();
        QCOMPARE(settings.value(QStringLiteral("appearance")).toString(), QStringLiteral("light"));
        QCOMPARE(settings.value(QStringLiteral("languageHint")).toString(), QStringLiteral("hi-IN"));
        QCOMPARE(settings.value(QStringLiteral("voiceSendTrigger")).toString(), QStringLiteral("Send now"));
        QCOMPARE(settings.value(QStringLiteral("idleTimeoutSecs")).toInt(), 30);
        QCOMPARE(settings.value(QStringLiteral("autoPaste")).toBool(), true);
        QCOMPARE(settings.value(QStringLiteral("incognito")).toBool(), false);

        reply = raw.request(QStringLiteral("settings_set"),
                            {{QStringLiteral("settings"),
                              QJsonObject{{QStringLiteral("languageHint"), QStringLiteral("ta-IN")}}}});
        QVERIFY(reply.value(QStringLiteral("ok")).toBool());
        settings = statusOf(reply).value(QStringLiteral("settings")).toObject();
        QCOMPARE(settings.value(QStringLiteral("languageHint")).toString(), QStringLiteral("ta-IN"));
        QCOMPARE(settings.value(QStringLiteral("appearance")).toString(), QStringLiteral("light"));
        QCOMPARE(settings.value(QStringLiteral("voiceSendTrigger")).toString(), QStringLiteral("Send now"));

        reply = raw.request(QStringLiteral("settings_set"),
                            {{QStringLiteral("settings"),
                              QJsonObject{{QStringLiteral("voiceSendTrigger"), QStringLiteral("!!!")}}}});
        settings = statusOf(reply).value(QStringLiteral("settings")).toObject();
        QCOMPARE(settings.value(QStringLiteral("voiceSendTrigger")).toString(), QStringLiteral("Send now"));
        QCOMPARE(settings.value(QStringLiteral("voiceSendEnabled")).toBool(), false);

        QFile saved(KiviPaths::settingsFile());
        QVERIFY(saved.open(QIODevice::ReadOnly));
        const QJsonObject onDisk = QJsonDocument::fromJson(saved.readAll()).object();
        QCOMPARE(onDisk.value(QStringLiteral("languageHint")).toString(), QStringLiteral("ta-IN"));
        QCOMPARE(onDisk.value(QStringLiteral("appearance")).toString(), QStringLiteral("light"));

        raw.forget();
        raw.request(QStringLiteral("settings_set"),
                    {{QStringLiteral("settings"), QJsonObject{{QStringLiteral("incognito"), true}}}});
        raw.pull(40);
        QVERIFY(!raw.events(QStringLiteral("state")).isEmpty());
        QCOMPARE(statusOf(raw.request(QStringLiteral("status")))
                     .value(QStringLiteral("settings"))
                     .toObject()
                     .value(QStringLiteral("incognito"))
                     .toBool(),
                 true);

        rig.service.reset();
        kivi::service::Service again(rig.fakes.config());
        QVERIFY(again.listen());
        Lines second;
        QVERIFY(second.open());
        const QJsonObject restarted = second.request(QStringLiteral("status"));
        QCOMPARE(statusOf(restarted)
                     .value(QStringLiteral("settings"))
                     .toObject()
                     .value(QStringLiteral("incognito"))
                     .toBool(),
                 false);
        QCOMPARE(statusOf(restarted)
                     .value(QStringLiteral("settings"))
                     .toObject()
                     .value(QStringLiteral("appearance"))
                     .toString(),
                 QStringLiteral("light"));
        QVERIFY(!missing.contains(QStringLiteral("errorSource")));
    }

    void quittingWithATakeCommandWaitingIsSafe() {
        Rig rig;
        QVERIFY(rig.listen());
        Lines raw;
        QVERIFY(raw.open());
        rig.fakes.take->defer = true;
        raw.send(QStringLiteral("edit_start"));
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
        const Message message{QT_TRANSLATE_NOOP("Kivi", "Copied. Press %1."), {QStringLiteral("Ctrl+V")}, {}};
        rig.fakes.take->parts.notices.error(message);
        settle();
        raw.pull(50);
        const QJsonObject shown = raw.request(QStringLiteral("status"));
        QCOMPARE(statusOf(shown).value(QStringLiteral("error")).toString(), QStringLiteral("Copied. Press Ctrl+V."));
        QVERIFY(!statusOf(shown).contains(QStringLiteral("errorSource")));
        QVERIFY(!statusOf(shown).contains(QStringLiteral("errorArgs")));

        bool sawSource = false;
        for (const QJsonObject &event : raw.events(QStringLiteral("state"))) {
            const QJsonObject state = event.value(QStringLiteral("state")).toObject();
            const QString source = event.contains(QStringLiteral("errorSource"))
                                       ? event.value(QStringLiteral("errorSource")).toString()
                                       : state.value(QStringLiteral("errorSource")).toString();
            if (source == QLatin1String("Copied. Press %1.")) {
                sawSource = true;
                const QJsonArray args = event.contains(QStringLiteral("errorArgs"))
                                            ? event.value(QStringLiteral("errorArgs")).toArray()
                                            : state.value(QStringLiteral("errorArgs")).toArray();
                QCOMPARE(args.at(0).toString(), QStringLiteral("Ctrl+V"));
                QCOMPARE(state.value(QStringLiteral("error")).toString(), QStringLiteral("Copied. Press Ctrl+V."));
            }
        }
        QVERIFY(sawSource);

        raw.forget();
        const QJsonObject cleared = raw.request(QStringLiteral("clear_error"));
        QVERIFY(cleared.value(QStringLiteral("ok")).toBool());
        QCOMPARE(statusOf(cleared).value(QStringLiteral("error")).toString(), QString());
        raw.pull(40);
        QVERIFY(!raw.events(QStringLiteral("state")).isEmpty());
        QCOMPARE(raw.events(QStringLiteral("state")).last().value(QStringLiteral("state")).toObject().value(
                     QStringLiteral("error")).toString(),
                 QString());
    }

    void historyListSearchesAndLimits() {
        Rig rig;
        const QString data = rig.profile.dir.path() + QStringLiteral("/data");
        QVERIFY(seedTake(data, row(QStringLiteral("take-9"), QStringLiteral("Ship the build today."),
                                   QStringLiteral("complete"), QStringLiteral("user-1"), QStringLiteral("org-1"),
                                   QStringLiteral("ws-1"), 9)));
        QVERIFY(seedTake(data, row(QStringLiteral("take-10"), QStringLiteral("Lunch at one?"), QStringLiteral("failed"),
                                   QStringLiteral("user-1"), QStringLiteral("org-1"), QStringLiteral("ws-1"), 10)));
        QVERIFY(seedTake(data, row(QStringLiteral("take-other"), QStringLiteral("Other account"),
                                   QStringLiteral("complete"), QStringLiteral("user-2"), QStringLiteral("org-1"),
                                   QStringLiteral("ws-1"), 11)));
        QVERIFY(rig.listen());
        signIn(rig, {QStringLiteral("user-1"), QStringLiteral("org-1"), QStringLiteral("ws-1")});
        rig.fakes.take->retryable = {QStringLiteral("take-9")};
        Lines raw;
        QVERIFY(raw.open());
        QVERIFY(raw.hello());

        const QJsonArray all =
            statusItems(raw.request(QStringLiteral("history_list")).value(QStringLiteral("result")).toObject());
        QCOMPARE(all.size(), 2);
        QCOMPARE(all.at(0).toObject().value(QStringLiteral("id")).toString(), QStringLiteral("take-10"));
        QCOMPARE(all.at(0).toObject().value(QStringLiteral("canRetry")).toBool(), false);
        QCOMPARE(all.at(1).toObject().value(QStringLiteral("canRetry")).toBool(), true);
        QVERIFY(all.at(0).toObject().value(QStringLiteral("formatted_text")).isString());
        QVERIFY(all.at(0).toObject().value(QStringLiteral("duration_ms")).isDouble());

        const QJsonArray limited = statusItems(
            raw.request(QStringLiteral("history_list"), {{QStringLiteral("limit"), 1}}).value(QStringLiteral("result")).toObject());
        QCOMPARE(limited.size(), 1);
        QCOMPARE(limited.at(0).toObject().value(QStringLiteral("id")).toString(), QStringLiteral("take-10"));

        const QJsonArray found = statusItems(raw.request(QStringLiteral("history_list"),
                                                         {{QStringLiteral("query"), QStringLiteral("ship")}})
                                                 .value(QStringLiteral("result"))
                                                 .toObject());
        QCOMPARE(found.size(), 1);
        QCOMPARE(found.at(0).toObject().value(QStringLiteral("id")).toString(), QStringLiteral("take-9"));
    }

    void historyDeleteAndClear() {
        Rig rig;
        const QString data = rig.profile.dir.path() + QStringLiteral("/data");
        QVERIFY(seedTake(data, row(QStringLiteral("take-9"), QStringLiteral("Ship the build today."),
                                   QStringLiteral("failed"), QStringLiteral("user-1"), QStringLiteral("org-1"),
                                   QStringLiteral("ws-1"), 9)));
        QVERIFY(seedTake(data, row(QStringLiteral("take-10"), QStringLiteral("Lunch at one?"),
                                   QStringLiteral("complete"), QStringLiteral("user-1"), QStringLiteral("org-1"),
                                   QStringLiteral("ws-1"), 10)));
        QVERIFY(seedAudio(data, QStringLiteral("take-9"), QStringLiteral("user-1")));
        QVERIFY(rig.listen());
        signIn(rig, {QStringLiteral("user-1"), QStringLiteral("org-1"), QStringLiteral("ws-1")});
        Lines raw;
        QVERIFY(raw.open());
        QVERIFY(raw.hello());

        QJsonObject reply =
            raw.request(QStringLiteral("history_delete"), {{QStringLiteral("takeId"), QStringLiteral("take-9")}});
        QVERIFY(reply.value(QStringLiteral("ok")).toBool());
        QCOMPARE(statusOf(reply), QJsonObject());
        QVERIFY(rig.fakes.take->deletedWhileGone);
        QCOMPARE(rig.fakes.take->deleted, QStringList{QStringLiteral("take-9")});
        QVERIFY(!QFile::exists(data + QStringLiteral("/retained-audio/take-9.wav")));
        raw.pull(40);
        QVERIFY(!raw.events(QStringLiteral("history")).isEmpty());

        reply = raw.request(QStringLiteral("history_clear"));
        QVERIFY(reply.value(QStringLiteral("ok")).toBool());
        QVERIFY(rig.fakes.take->clearedWhileEmpty);
        QCOMPARE(rig.fakes.take->clears, 1);
        const QJsonArray left =
            statusItems(raw.request(QStringLiteral("history_list")).value(QStringLiteral("result")).toObject());
        QCOMPARE(left.size(), 0);
    }

    void historyDeleteWithoutATakeIdLeavesTheRow() {
        Rig rig;
        const QString data = rig.profile.dir.path() + QStringLiteral("/data");
        QVERIFY(seedTake(data, row(QStringLiteral("take-9"), QStringLiteral("Ship the build today."),
                                   QStringLiteral("failed"), QStringLiteral("user-1"), QStringLiteral("org-1"),
                                   QStringLiteral("ws-1"), 9)));
        QVERIFY(seedAudio(data, QStringLiteral("take-9"), QStringLiteral("user-1")));
        QVERIFY(rig.listen());
        signIn(rig, {QStringLiteral("user-1"), QStringLiteral("org-1"), QStringLiteral("ws-1")});
        Lines raw;
        QVERIFY(raw.open());
        QVERIFY(raw.hello());

        const QJsonObject reply = raw.request(QStringLiteral("history_delete"));
        QVERIFY(reply.value(QStringLiteral("ok")).toBool());
        QVERIFY(QFile::exists(data + QStringLiteral("/retained-audio/take-9.wav")));
        QCOMPARE(statusItems(raw.request(QStringLiteral("history_list")).value(QStringLiteral("result")).toObject()).size(),
                 1);
        QCOMPARE(rig.fakes.take->deleted, QStringList());
    }

    void clipboardCommands() {
        Rig rig;
        QVERIFY(rig.listen());
        Lines raw;
        QVERIFY(raw.open());
        const QJsonObject captured =
            raw.request(QStringLiteral("clipboard_record"),
                        {{QStringLiteral("text"), QStringLiteral("from the helper")},
                         {QStringLiteral("source"), QStringLiteral("general")}});
        QVERIFY(!captured.value(QStringLiteral("ok")).toBool());
        QCOMPARE(captured.value(QStringLiteral("error")).toString(), kClipboardSignIn);
        QVERIFY(!captured.contains(QStringLiteral("errorSource")));

        QVERIFY(raw.hello());
        QJsonObject reply = raw.request(QStringLiteral("clipboard_get"));
        QVERIFY(!reply.value(QStringLiteral("ok")).toBool());
        QCOMPARE(reply.value(QStringLiteral("error")).toString(), kClipboardSignIn);
        QCOMPARE(reply.value(QStringLiteral("errorSource")).toString(), kClipboardSignIn);

        signIn(rig, {QStringLiteral("user-1"), QStringLiteral("org-1"), QStringLiteral("ws-1")});
        reply = raw.request(QStringLiteral("clipboard_get"));
        QVERIFY(reply.value(QStringLiteral("ok")).toBool());
        QJsonObject payload = statusOf(reply);
        QCOMPARE(payload.value(QStringLiteral("enabled")).toBool(), false);
        QCOMPARE(payload.value(QStringLiteral("owner")).toString(), QStringLiteral("user-1"));
        QCOMPARE(payload.value(QStringLiteral("count")).toInt(), 0);
        QVERIFY(payload.value(QStringLiteral("rows")).isArray());
        QVERIFY(payload.value(QStringLiteral("error")).isString());
        QVERIFY(payload.value(QStringLiteral("loading")).isBool());

        reply = raw.request(QStringLiteral("clipboard_record"),
                            {{QStringLiteral("text"), QStringLiteral("not kept")}});
        QVERIFY(reply.value(QStringLiteral("ok")).toBool());
        QCOMPARE(statusOf(reply).value(QStringLiteral("count")).toInt(), 0);

        raw.request(QStringLiteral("settings_set"),
                    {{QStringLiteral("settings"), QJsonObject{{QStringLiteral("clipboardHistory"), true}}}});
        QVERIFY(rig.fakes.desktop->watching);
        reply = raw.request(QStringLiteral("clipboard_record"),
                            {{QStringLiteral("text"), QStringLiteral("first copy")}});
        QCOMPARE(statusOf(reply).value(QStringLiteral("count")).toInt(), 1);
        QCOMPARE(statusOf(reply).value(QStringLiteral("rows")).toArray().at(0).toObject().value(QStringLiteral("text")).toString(),
                 QStringLiteral("first copy"));
        QCOMPARE(statusOf(reply).value(QStringLiteral("rows")).toArray().at(0).toObject().value(QStringLiteral("source")).toString(),
                 QStringLiteral("general"));

        reply = raw.request(QStringLiteral("clipboard_record"),
                            {{QStringLiteral("text"), QStringLiteral("x")},
                             {QStringLiteral("source"), QStringLiteral("other")}});
        QVERIFY(!reply.value(QStringLiteral("ok")).toBool());
        QCOMPARE(reply.value(QStringLiteral("error")).toString(), kUnknownSource);
        QCOMPARE(reply.value(QStringLiteral("errorSource")).toString(), kUnknownSource);

        reply = raw.request(QStringLiteral("clipboard_remove"));
        QVERIFY(!reply.value(QStringLiteral("ok")).toBool());
        QCOMPARE(reply.value(QStringLiteral("error")).toString(), kMissingText);

        reply = raw.request(QStringLiteral("clipboard_remove"),
                            {{QStringLiteral("text"), QStringLiteral("first copy")}});
        QVERIFY(reply.value(QStringLiteral("ok")).toBool());
        QCOMPARE(statusOf(reply).value(QStringLiteral("count")).toInt(), 0);

        rig.fakes.desktop->copyOk = false;
        reply = raw.request(QStringLiteral("clipboard_copy"), {{QStringLiteral("text"), QStringLiteral("paste me")}});
        QVERIFY(!reply.value(QStringLiteral("ok")).toBool());
        QCOMPARE(reply.value(QStringLiteral("error")).toString(), kCopyFailed);
        QCOMPARE(reply.value(QStringLiteral("errorSource")).toString(), kCopyFailed);

        rig.fakes.desktop->copyOk = true;
        rig.fakes.desktop->ownWrites.append(QStringLiteral("paste me"));
        raw.forget();
        reply = raw.request(QStringLiteral("clipboard_copy"),
                            {{QStringLiteral("text"), QStringLiteral("paste me")},
                             {QStringLiteral("source"), QStringLiteral("kivi")}});
        QVERIFY(reply.value(QStringLiteral("ok")).toBool());
        QCOMPARE(statusOf(reply).value(QStringLiteral("count")).toInt(), 1);
        raw.pull(40);
        QVERIFY(!raw.events(QStringLiteral("clipboard")).isEmpty());
        QVERIFY(rig.fakes.desktop->onCopied);
        rig.fakes.desktop->onCopied(QStringLiteral("paste me"), {});
        settle();
        reply = raw.request(QStringLiteral("clipboard_get"));
        QCOMPARE(statusOf(reply).value(QStringLiteral("count")).toInt(), 1);

        rig.fakes.desktop->onCopied(QStringLiteral("from the desktop"), {});
        settle();
        reply = raw.request(QStringLiteral("clipboard_get"));
        QCOMPARE(statusOf(reply).value(QStringLiteral("count")).toInt(), 2);

        reply = raw.request(QStringLiteral("clipboard_clear"));
        QVERIFY(reply.value(QStringLiteral("ok")).toBool());
        QCOMPARE(statusOf(reply).value(QStringLiteral("count")).toInt(), 0);
    }

    void desktopRequestAccessAndStatus() {
        Rig rig;
        DesktopStatus job;
        job.job = QStringLiteral("paste");
        job.ok = false;
        job.detail = Message{QT_TRANSLATE_NOOP("Kivi", "Kivi can't see which app is focused."), {}, {}};
        job.bindings = {QStringLiteral("bind = SUPER, V, exec, kivi")};
        QVERIFY(rig.build());
        rig.fakes.desktop->jobs = {job};
        QVERIFY(rig.service->listen());
        Lines raw;
        QVERIFY(raw.open());
        QVERIFY(raw.hello());
        QVERIFY(rig.fakes.desktop->onStatus);
        rig.fakes.desktop->onStatus(rig.fakes.desktop->jobs);
        settle();
        raw.pull(50);
        const QList<QJsonObject> events = raw.events(QStringLiteral("desktop"));
        QVERIFY(!events.isEmpty());
        const QJsonObject line = events.last().value(QStringLiteral("jobs")).toArray().at(0).toObject();
        QCOMPARE(line.value(QStringLiteral("job")).toString(), QStringLiteral("paste"));
        QCOMPARE(line.value(QStringLiteral("ok")).toBool(), false);
        QCOMPARE(line.value(QStringLiteral("detail")).toString(),
                 QStringLiteral("Kivi can't see which app is focused."));
        QCOMPARE(line.value(QStringLiteral("detailSource")).toString(),
                 QStringLiteral("Kivi can't see which app is focused."));
        QCOMPARE(line.value(QStringLiteral("detailArgs")).toArray().size(), 0);
        QCOMPARE(line.value(QStringLiteral("bindings")).toArray().at(0).toString(),
                 QStringLiteral("bind = SUPER, V, exec, kivi"));

        const QJsonObject reply = raw.request(QStringLiteral("desktop_request_access"));
        QVERIFY(reply.value(QStringLiteral("ok")).toBool());
        QCOMPARE(rig.fakes.desktop->accessRequests, 1);
    }

    void publishesStateHistoryClipboardAndLevel() {
        Rig rig(true);
        QVERIFY(rig.listen());
        Lines quiet;
        QVERIFY(quiet.open());
        Lines raw;
        QVERIFY(raw.open());
        QVERIFY(raw.hello());
        raw.forget();

        rig.fakes.take->snap.phase = QStringLiteral("listening");
        rig.fakes.take->snap.partial = QStringLiteral("hel");
        emit rig.fakes.take->changed();
        settle();
        raw.pull(50);
        quiet.pull(20);
        QCOMPARE(quiet.lines.size(), 0);
        QCOMPARE(raw.events(QStringLiteral("state")).last().value(QStringLiteral("state")).toObject().value(
                     QStringLiteral("phase")).toString(),
                 QStringLiteral("listening"));
        QCOMPARE(raw.events(QStringLiteral("state")).last().value(QStringLiteral("state")).toObject().value(
                     QStringLiteral("partial")).toString(),
                 QStringLiteral("hel"));

        emit rig.fakes.take->level(1.4);
        emit rig.fakes.take->level(-0.2);
        settle();
        raw.pull(50);
        const QList<QJsonObject> levels = raw.events(QStringLiteral("level"));
        QVERIFY(levels.size() >= 2);
        QCOMPARE(levels.at(levels.size() - 2).value(QStringLiteral("level")).toDouble(), 1.0);
        QCOMPARE(levels.last().value(QStringLiteral("level")).toDouble(), 0.0);

        emit rig.fakes.account->historyChanged();
        settle();
        raw.pull(50);
        QVERIFY(!raw.events(QStringLiteral("history")).isEmpty());
        QVERIFY(raw.events(QStringLiteral("history")).last().value(QStringLiteral("items")).isArray());
    }

    void historyFollowsSignInSignOutAndWorkspace() {
        Rig rig;
        const QString data = rig.profile.dir.path() + QStringLiteral("/data");
        const QString db = data + QStringLiteral("/history.sqlite");
        QVERIFY(seedTake(data, row(QStringLiteral("legacy"), QStringLiteral("From before accounts"),
                                   QStringLiteral("complete"), {}, {}, {}, 8)));
        QVERIFY(seedTake(data, row(QStringLiteral("kept"), QStringLiteral("Stays in the first workspace"),
                                   QStringLiteral("complete"), QStringLiteral("user-1"), QStringLiteral("org-1"),
                                   QStringLiteral("ws-1"), 9)));
        QVERIFY(seedAudio(data, QStringLiteral("kept"), QStringLiteral("user-1")));
        QVERIFY(seedAudio(data, QStringLiteral("other-audio"), QStringLiteral("user-2")));
        QVERIFY(rig.listen());
        Lines raw;
        QVERIFY(raw.open());
        QVERIFY(raw.hello());

        const QJsonArray before =
            statusItems(raw.request(QStringLiteral("history_list")).value(QStringLiteral("result")).toObject());
        QCOMPARE(before.size(), 1);
        QCOMPARE(before.at(0).toObject().value(QStringLiteral("id")).toString(), QStringLiteral("legacy"));

        signIn(rig, {QStringLiteral("user-1"), QStringLiteral("org-1"), QStringLiteral("ws-1")});
        QCOMPARE(rig.fakes.take->ownerAtScope, QStringLiteral("user-1"));
        QCOMPARE(rig.fakes.take->orgAtScope, QStringLiteral("org-1"));
        QCOMPARE(rig.fakes.take->workspaceAtScope, QStringLiteral("ws-1"));
        QCOMPARE(sqlValue(db, QStringLiteral("SELECT owner_id FROM takes WHERE id = 'legacy'")),
                 QStringLiteral("user-1"));
        QCOMPARE(sqlValue(db, QStringLiteral("SELECT workspace_id FROM takes WHERE id = 'legacy'")),
                 QStringLiteral("ws-1"));
        const QJsonArray signedInItems =
            statusItems(raw.request(QStringLiteral("history_list")).value(QStringLiteral("result")).toObject());
        QCOMPARE(signedInItems.size(), 2);

        raw.request(QStringLiteral("settings_set"),
                    {{QStringLiteral("settings"), QJsonObject{{QStringLiteral("clipboardHistory"), true}}}});
        raw.request(QStringLiteral("clipboard_record"), {{QStringLiteral("text"), QStringLiteral("keep this")}});
        QVERIFY(rig.fakes.desktop->watching);

        const int scopes = rig.fakes.take->scopeChanges;
        signIn(rig, {QStringLiteral("user-1"), QStringLiteral("org-1"), QStringLiteral("ws-2")});
        QVERIFY(rig.fakes.take->scopeChanges > scopes);
        QCOMPARE(rig.fakes.take->signOuts, 0);
        QCOMPARE(rig.fakes.take->workspaceAtScope, QStringLiteral("ws-2"));
        QCOMPARE(sqlValue(db, QStringLiteral("SELECT workspace_id FROM takes WHERE id = 'kept'")),
                 QStringLiteral("ws-1"));
        QCOMPARE(statusOf(raw.request(QStringLiteral("clipboard_get"))).value(QStringLiteral("count")).toInt(), 1);
        QVERIFY(QFile::exists(data + QStringLiteral("/retained-audio/kept.wav")));
        QVERIFY(rig.fakes.desktop->watching);

        signOut(rig);
        QCOMPARE(statusItems(raw.request(QStringLiteral("history_list")).value(QStringLiteral("result")).toObject()).size(),
                 0);
        QCOMPARE(sqlValue(db, QStringLiteral("SELECT owner_id FROM takes WHERE id = 'kept'")), QStringLiteral("user-1"));
        QVERIFY(QFile::exists(data + QStringLiteral("/retained-audio/other-audio.wav")));
        QVERIFY(!rig.fakes.desktop->watching);
        const QJsonObject after = raw.request(QStringLiteral("status"));
        QCOMPARE(statusOf(after).value(QStringLiteral("signedIn")).toBool(), false);
        QCOMPARE(statusOf(after).value(QStringLiteral("email")).toString(), QString());
    }

    void turningRetentionOffDropsRecordings() {
        Rig rig;
        const QString data = rig.profile.dir.path() + QStringLiteral("/data");
        QVERIFY(seedAudio(data, QStringLiteral("take-9"), QStringLiteral("user-1")));
        QVERIFY(seedAudio(data, QStringLiteral("take-other"), QStringLiteral("user-2")));
        QVERIFY(rig.listen());
        signIn(rig, {QStringLiteral("user-1"), QStringLiteral("org-1"), QStringLiteral("ws-1")});
        Lines raw;
        QVERIFY(raw.open());
        QVERIFY(raw.hello());
        raw.forget();
        const QJsonObject reply = raw.request(
            QStringLiteral("settings_set"),
            {{QStringLiteral("settings"), QJsonObject{{QStringLiteral("retainFailedTakeAudio"), false}}}});
        QVERIFY(reply.value(QStringLiteral("ok")).toBool());
        QCOMPARE(statusOf(reply).value(QStringLiteral("settings")).toObject().value(
                     QStringLiteral("retainFailedTakeAudio")).toBool(),
                 false);
        QCOMPARE(rig.fakes.take->discards, 1);
        QVERIFY(rig.fakes.take->discardedWhileEmpty);
        QVERIFY(!QFile::exists(data + QStringLiteral("/retained-audio/take-9.wav")));
        QVERIFY(!QFile::exists(data + QStringLiteral("/retained-audio/take-other.wav")));
        raw.pull(40);
        QVERIFY(!raw.events(QStringLiteral("history")).isEmpty());
        QVERIFY(!raw.events(QStringLiteral("state")).isEmpty());
    }

    void clipboardWatcherStartsAndStops() {
        Rig rig;
        QVERIFY(rig.listen());
        QVERIFY(!rig.fakes.desktop->watching);
        signIn(rig, {QStringLiteral("user-1"), QStringLiteral("org-1"), QStringLiteral("ws-1")});
        QVERIFY(!rig.fakes.desktop->watching);
        Lines raw;
        QVERIFY(raw.open());
        QVERIFY(raw.hello());
        raw.request(QStringLiteral("settings_set"),
                    {{QStringLiteral("settings"), QJsonObject{{QStringLiteral("clipboardHistory"), true}}}});
        QVERIFY(rig.fakes.desktop->watching);
        QVERIFY(rig.fakes.desktop->onCopied);

        raw.request(QStringLiteral("settings_set"),
                    {{QStringLiteral("settings"), QJsonObject{{QStringLiteral("incognito"), true}}}});
        QVERIFY(!rig.fakes.desktop->watching);
        const QJsonObject ignored =
            raw.request(QStringLiteral("clipboard_record"), {{QStringLiteral("text"), QStringLiteral("secret")}});
        QCOMPARE(statusOf(ignored).value(QStringLiteral("count")).toInt(), 0);

        raw.request(QStringLiteral("settings_set"),
                    {{QStringLiteral("settings"), QJsonObject{{QStringLiteral("incognito"), false}}}});
        QVERIFY(rig.fakes.desktop->watching);
        raw.forget();
        rig.fakes.desktop->onCopied({}, Message::text(QStringLiteral("Clipboard capture stopped. Turn it off and on to retry.")));
        settle();
        raw.pull(50);
        QCOMPARE(raw.events(QStringLiteral("clipboard")).last().value(QStringLiteral("error")).toString(),
                 QStringLiteral("Clipboard capture stopped. Turn it off and on to retry."));

        raw.request(QStringLiteral("settings_set"),
                    {{QStringLiteral("settings"), QJsonObject{{QStringLiteral("clipboardHistory"), false}}}});
        QVERIFY(!rig.fakes.desktop->watching);
    }

    void hotkeysStartAndStopATake() {
        Rig rig(true);
        QVERIFY(rig.listen());
        settle();
        QVERIFY(rig.fakes.desktop->hotkeyCalls >= 1);
        QVERIFY(rig.fakes.desktop->onHotkey);

        rig.fakes.desktop->onHotkey(HotkeyEvent{HotkeyEvent::Dictate, true});
        settle();
        QCOMPARE(rig.fakes.take->calls.last().command, TakeCommand::Start);
        rig.fakes.desktop->onHotkey(HotkeyEvent{HotkeyEvent::Dictate, false});
        settle();
        QCOMPARE(rig.fakes.take->calls.last().command, TakeCommand::Stop);
        rig.fakes.desktop->onHotkey(HotkeyEvent{HotkeyEvent::Edit, true});
        settle();
        QCOMPARE(rig.fakes.take->calls.last().command, TakeCommand::EditStart);
        rig.fakes.desktop->onHotkey(HotkeyEvent{HotkeyEvent::Edit, false});
        settle();
        QCOMPARE(rig.fakes.take->calls.last().command, TakeCommand::EditStop);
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

    void shutdownAsksTheServiceToStop() {
        Rig rig;
        QVERIFY(rig.listen());
        QSignalSpy spy(rig.service.get(), &kivi::service::Service::shutdownRequested);
        Lines raw;
        QVERIFY(raw.open());
        const QJsonObject reply = raw.request(QStringLiteral("shutdown"));
        QVERIFY(reply.value(QStringLiteral("ok")).toBool());
        QCOMPARE(spy.count(), 1);
    }

private:
    static QJsonArray statusItems(const QJsonObject &result) {
        return result.value(QStringLiteral("items")).toArray();
    }
};

QTEST_MAIN(ServiceTests)
#include "service_tests.moc"
