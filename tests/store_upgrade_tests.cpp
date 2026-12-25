// A person who updates keeps everything. tests/fixtures/old-data/update holds
// profiles written by Kivi before the rewrite, all made up, and each
// after-old-start.json is what that same build showed and left on disk after
// one start on its profile.

#include <QCryptographicHash>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QSqlRecord>
#include <QTemporaryDir>
#include <QtTest>

#include "store/securestore.h"

#include "support/fake_keyring.h"
#include "support/fake_kivi.h"
#include "support/harness.h"

#include <signal.h>

using namespace Qt::StringLiterals;
using namespace support;

namespace {

const QString kOrg = u"01a01bd8-2cd7-7c19-be6e-59b037425827"_s;
const QString kWorkspace = u"01a01bd8-2cea-7b61-95e4-7a640cf85023"_s;
const QString kOtherWorkspace = u"01a01bd8-2cf0-7000-8000-000000000002"_s;
// Failed in the other workspace, so it is not retried from this one.
const QString kOtherWorkspaceTake = u"b81aada8-b08d-490c-94d7-5e588e6d7731"_s;
const QString kClipboardKey = u"data-key-clipboard"_s;

QString fixture(const QString &set) { return QStringLiteral(KIVI_TEST_DATA_DIR "/fixtures/old-data/update/") + set; }

QByteArray contents(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

QJsonObject object(const QString &path) { return QJsonDocument::fromJson(contents(path)).object(); }

QString digest(const QByteArray &bytes) {
    return QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex());
}

// The keyring entry the old app kept the sign-in of this profile under.
QString signInEntry(const QString &root) {
    return u"auth-"_s + digest((root + u"/data/session.json"_s).toUtf8()).left(20);
}

// Puts a profile's files where a person's own would be, readable by them only.
bool copyProfile(const QString &set, const QString &root) {
    const QString from = fixture(set);
    QDirIterator walk(from, QDir::Files | QDir::Hidden, QDirIterator::Subdirectories);
    while (walk.hasNext()) {
        const QString source = walk.next();
        QString relative = source.mid(from.size());
        if (relative == u"/after-old-start.json"_s)
            continue;
        if (relative == u"/keyring/session"_s)
            relative = u"/keyring/"_s + signInEntry(root);
        const QString target = root + relative;
        if (!QDir().mkpath(QFileInfo(target).path()) || !QFile::copy(source, target)
            || !QFile::setPermissions(target, QFile::ReadOwner | QFile::WriteOwner))
            return false;
    }
    return true;
}

QJsonArray sqlRows(const QString &database, const QString &sql) {
    QJsonArray rows;
    {
        QSqlDatabase db = QSqlDatabase::addDatabase(u"QSQLITE"_s, u"upgrade"_s);
        db.setDatabaseName(database);
        db.setConnectOptions(u"QSQLITE_OPEN_READONLY"_s);
        if (db.open()) {
            QSqlQuery query(db);
            query.exec(sql);
            while (query.next()) {
                QJsonObject row;
                for (int i = 0; i < query.record().count(); ++i)
                    row.insert(query.record().fieldName(i), QJsonValue::fromVariant(query.value(i)));
                rows.append(row);
            }
        }
    }
    QSqlDatabase::removeDatabase(u"upgrade"_s);
    return rows;
}

QByteArray clipboardKey(const QString &root) {
    const QByteArray held = contents(root + u"/keyring/"_s + kClipboardKey);
    return held.isEmpty() ? contents(root + u"/data/keys/clipboard.key"_s)
                          : QByteArray::fromBase64(held, QByteArray::Base64UrlEncoding);
}

QJsonObject clipboardOnDisk(const QString &root) {
    QByteArray plain;
    Kivi::SecureStore::decrypt(contents(root + u"/data/clipboard-history.json"_s), clipboardKey(root), &plain);
    return QJsonDocument::fromJson(plain).object();
}

QJsonObject digests(const QString &directory) {
    QJsonObject found;
    for (const QFileInfo &file : QDir(directory).entryInfoList(QDir::Files, QDir::Name))
        found.insert(file.fileName(), digest(contents(file.filePath())));
    return found;
}

QString fileDigest(const QString &path) { return QFile::exists(path) ? digest(contents(path)) : QString(); }

// Everything a profile holds, in the shape of after-old-start.json.
QJsonObject stores(const QString &root) {
    const QString data = root + u"/data"_s;
    return QJsonObject{
        {u"history"_s, sqlRows(data + u"/history.sqlite"_s, u"SELECT * FROM takes ORDER BY id"_s)},
        {u"deletion"_s,
         sqlRows(data + u"/deletion.sqlite"_s, u"SELECT * FROM content_deletion_states ORDER BY owner"_s)},
        {u"wipeOwed"_s, QString::fromUtf8(contents(data + u"/wipe-owed.json"_s))},
        {u"recordings"_s, digests(data + u"/retained-audio"_s)},
        {u"keys"_s, digests(data + u"/keys"_s)},
        {u"clipboard"_s, clipboardOnDisk(root)},
        {u"settings"_s, fileDigest(root + u"/config/settings.json"_s)},
        {u"session"_s, fileDigest(data + u"/session.json"_s)},
    };
}

QJsonObject result(DaemonHarness &harness, const QString &command, const QJsonObject &args = {}) {
    QJsonObject response;
    harness.call(command, args, &response);
    return response.value(u"result"_s).toObject();
}

QJsonObject row(const QJsonArray &rows, const QString &id) {
    for (const QJsonValue &value : rows)
        if (value.toObject().value(u"id"_s).toString() == id)
            return value.toObject();
    return {};
}

// What a window is sent when it connects, once the account has been loaded.
QHash<QString, QJsonObject> topics() {
    QHash<QString, QJsonObject> seen;
    kivi::ipc::Client window;
    QObject::connect(&window, &kivi::ipc::Client::event, &window,
                     [&seen](const QString &topic, const QJsonObject &payload) { seen.insert(topic, payload); });
    window.connectToService();
    const bool loaded = QTest::qWaitFor([&seen] {
        return seen.contains(u"state"_s) && seen.contains(u"history"_s) && seen.contains(u"clipboard"_s)
               && seen.value(u"privacy"_s).value(u"loaded"_s).toBool();
    }, 5000);
    return loaded ? seen : QHash<QString, QJsonObject>();
}

// The service on a copy of an old profile, with the account requests faked.
struct Updated {
    explicit Updated(const QString &set) : keyring(harness.dir.path()), set(set) {
        harness.sarvam.respond = fakeKivi;
    }

    QString root() const { return harness.dir.path(); }

    // Copies the profile. A keyring set also gets its secret-tool.
    bool install() {
        if (!copyProfile(set, root()))
            return false;
        if (!QFile::exists(fixture(set) + u"/keyring/session"_s))
            return true;
        secrets.emplace("KIVI_DISABLE_SECRET_SERVICE", "0");
        return keyring.install();
    }

    bool start() { return harness.start(); }

    bool signedIn() { return harness.state().value(u"signedIn"_s).toBool(); }

    DaemonHarness harness;
    FakeKeyring keyring;
    std::optional<ScopedEnv> secrets;
    QString set;
};

void addSets() {
    QTest::addColumn<QString>("set");
    QTest::newRow("key and session files") << u"files"_s;
    QTest::newRow("keyring") << u"keyring"_s;
}

} // namespace

class StoreUpgradeTests : public QObject {
    Q_OBJECT

private slots:
    void everythingTheOldAppKeptIsReadAndShown_data() { addSets(); }

    void everythingTheOldAppKeptIsReadAndShown() {
        QFETCH(QString, set);
        const QJsonObject old = object(fixture(set) + u"/after-old-start.json"_s);
        QVERIFY(!old.isEmpty());
        Updated app(set);
        QVERIFY(app.install());
        const QByteArray clipboardBytes = contents(app.root() + u"/data/clipboard-history.json"_s);
        const QByteArray entry = app.keyring.value(signInEntry(app.root()));
        const QByteArray key = app.keyring.value(kClipboardKey);
        const QJsonArray columns =
            sqlRows(app.root() + u"/data/history.sqlite"_s, u"SELECT name FROM pragma_table_info('takes')"_s);
        QVERIFY(app.start());

        const QHash<QString, QJsonObject> shown = topics();
        QVERIFY(!shown.isEmpty());

        const QJsonObject status = result(app.harness, u"status"_s);
        QCOMPARE(status, old.value(u"status"_s).toObject());
        QCOMPARE(shown.value(u"state"_s).value(u"state"_s).toObject().value(u"settings"_s),
                 status.value(u"settings"_s));

        // Only takes of the workspace in use are retried (section 7.5, item 3).
        QJsonArray rows = old.value(u"historyItems"_s).toArray();
        for (int i = 0; i < rows.size(); ++i) {
            QJsonObject take = rows.at(i).toObject();
            if (take.value(u"id"_s).toString() != kOtherWorkspaceTake)
                continue;
            take.insert(u"canRetry"_s, false);
            rows.replace(i, take);
        }
        QCOMPARE(result(app.harness, u"history_list"_s, {{u"limit"_s, 500}}).value(u"items"_s).toArray(), rows);
        QCOMPARE(shown.value(u"history"_s).value(u"items"_s).toArray(), rows);

        const QJsonArray copies = old.value(u"clipboardRows"_s).toArray();
        QVERIFY(!copies.isEmpty());
        QCOMPARE(result(app.harness, u"clipboard_get"_s).value(u"rows"_s).toArray(), copies);
        QCOMPARE(shown.value(u"clipboard"_s).value(u"rows"_s).toArray(), copies);
        QCOMPARE(shown.value(u"clipboard"_s).value(u"error"_s).toString(), QString());
        QCOMPARE(shown.value(u"privacy"_s).value(u"localWarning"_s).toString(), QString());

        const QJsonObject left = old.value(u"stores"_s).toObject();
        const QJsonObject now = stores(app.root());
        for (const QString &store : left.keys())
            QVERIFY2(now.value(store) == left.value(store), qPrintable(store + u" differs from the old app's"_s));
        QCOMPARE(sqlRows(app.root() + u"/data/history.sqlite"_s, u"SELECT name FROM pragma_table_info('takes')"_s),
                 columns);
        QCOMPARE(app.keyring.value(signInEntry(app.root())), entry);
        QCOMPARE(app.keyring.value(kClipboardKey), key);
        // The owed purge of the file profile covers one workspace, which leaves
        // the clipboard alone.
        if (set == u"files"_s)
            QCOMPARE(contents(app.root() + u"/data/clipboard-history.json"_s), clipboardBytes);

        QVERIFY(app.harness.restart());
        QVERIFY(app.signedIn());
        QVERIFY(!topics().isEmpty());
        QCOMPARE(stores(app.root()), now);
    }

    void retainedRecordingsAreRetriedWithTheirAudio_data() { addSets(); }

    void retainedRecordingsAreRetriedWithTheirAudio() {
        QFETCH(QString, set);
        Updated app(set);
        QVERIFY(app.install());
        QString sent;
        app.harness.service.finalFor = [&sent](const QJsonObject &endOfSpeech) {
            sent = endOfSpeech.value(u"audio_manifest"_s).toObject().value(u"pcm_sha256"_s).toString();
            return finalMessage(u"Said again."_s);
        };
        QVERIFY(app.start());

        const QDir audio(app.root() + u"/data/retained-audio"_s);
        QStringList retryable;
        for (const QJsonValue &take : app.harness.history()) {
            const QString id = take.toObject().value(u"id"_s).toString();
            if (take.toObject().value(u"canRetry"_s).toBool() && audio.exists(id + u".wav"_s))
                retryable << id;
        }
        QCOMPARE(retryable.size(), set == u"files"_s ? 4 : 2);

        for (const QString &id : std::as_const(retryable)) {
            // Canonical PCM WAV, so the samples follow a 44 byte header.
            const QString recorded = digest(contents(audio.filePath(id + u".wav"_s)).mid(44));
            sent.clear();
            QVERIFY(app.harness.call(u"take_retry"_s, {{u"takeId"_s, id}}));
            QTRY_COMPARE_WITH_TIMEOUT(row(app.harness.history(), id).value(u"formatted_text"_s).toString(),
                                      u"Said again."_s, 5000);
            QCOMPARE(sent, recorded);
            QTRY_VERIFY(!audio.exists(id + u".wav"_s));
        }
    }

    void aRecordingOfAnotherWorkspaceIsRetryableThere() {
        Updated app(u"files"_s);
        QVERIFY(app.install());
        const QString file = app.root() + u"/data/session.json"_s;
        QJsonObject session = object(file);
        session.insert(u"orgJwt"_s, fakeOrgJwt({{u"org_id"_s, kOrg}, {u"workspace_id"_s, kOtherWorkspace}}));
        session.insert(u"workspaceId"_s, kOtherWorkspace);
        QVERIFY(write(file, compactJson(session)));
        QVERIFY(app.start());

        QVERIFY(row(app.harness.history(), kOtherWorkspaceTake).value(u"canRetry"_s).toBool());
        QVERIFY(QFile::exists(app.root() + u"/data/retained-audio/"_s + kOtherWorkspaceTake + u".wav"_s));
    }

    void anExpiredTokenIsRefreshedWithTheOldSignIn_data() { addSets(); }

    void anExpiredTokenIsRefreshedWithTheOldSignIn() {
        QFETCH(QString, set);
        Updated app(set);
        QVERIFY(app.install());
        const bool keyring = set == u"keyring"_s;
        const QString file =
            keyring ? app.keyring.item(signInEntry(app.root())) : app.root() + u"/data/session.json"_s;
        QJsonObject session = object(file);
        session.insert(u"orgJwtExpires"_s, u"2020-01-01T00:00:00.000Z"_s);
        QVERIFY(write(file, compactJson(session)));
        const QString token =
            fakeOrgJwt({{u"org_id"_s, kOrg}, {u"workspace_id"_s, kWorkspace}, {u"n"_s, 2}});
        app.harness.sarvam.respond = [token](const FakeSarvam::Request &request) {
            if (request.path == "/api/v2/auth/jwt")
                return FakeSarvam::Response{
                    200, compactJson({{u"token"_s, token}, {u"expires_at"_s, u"2100-01-01T00:00:00.000Z"_s}})};
            return fakeKivi(request);
        };
        QVERIFY(app.start());
        // Only the token and when it ends differ from what the old app saved.
        session.insert(u"orgJwt"_s, token);
        session.insert(u"orgJwtExpires"_s, u"2100-01-01T00:00:00.000Z"_s);
        QTRY_COMPARE(object(file), session);
        QVERIFY(app.signedIn());

        QByteArray minted;
        for (const FakeSarvam::Request &request : std::as_const(app.harness.sarvam.requests)) {
            if (request.path != "/api/v2/auth/jwt")
                continue;
            QCOMPARE(request.headers.value("x-session-token"), QByteArray("session-of-user-1"));
            minted = request.body;
        }
        QCOMPARE(QJsonDocument::fromJson(minted).object(),
                 QJsonObject({{u"org_id"_s, kOrg}, {u"workspace_id"_s, kWorkspace}}));
        QCOMPARE(QFile::exists(app.root() + u"/data/session.json"_s), !keyring);
    }

    void signingOutRemovesTheOldSignIn_data() { addSets(); }

    void signingOutRemovesTheOldSignIn() {
        QFETCH(QString, set);
        Updated app(set);
        QVERIFY(app.install());
        QVERIFY(app.start());
        QVERIFY(app.signedIn());

        QVERIFY(app.harness.call(u"sign_out"_s));
        QTRY_VERIFY(!QFile::exists(app.keyring.item(signInEntry(app.root()))));
        QVERIFY(!QFile::exists(app.root() + u"/data/session.json"_s));
        QVERIFY(!QFile::exists(app.root() + u"/data/clipboard-history.json"_s));
        QVERIFY(app.harness.restart());
        QVERIFY(!app.signedIn());
    }

    // The old app cleared the keyring before it answered, so a service ended
    // right after a sign-out could not come back signed in.
    void signOutAnswersOnceTheOldSignInIsGone() {
        Updated app(u"keyring"_s);
        QVERIFY(app.install());
        QByteArray slow = contents(QStringLiteral(KIVI_TEST_DATA_DIR "/fixtures/secret-tool"));
        slow.replace("#!/bin/bash\n", "#!/bin/bash\n[ \"$1\" = clear ] && sleep 0.5\n");
        QVERIFY(write(app.root() + u"/bin/secret-tool"_s, slow));
        QVERIFY(app.start());
        QVERIFY(app.signedIn());

        QVERIFY(app.harness.call(u"sign_out"_s));
        QVERIFY(!QFile::exists(app.keyring.item(signInEntry(app.root()))));
    }

    // Section 7.10: the old app made a new key here and wrote over the file.
    void aKeyringLockedAtTheFirstStartLosesNothing() {
        Updated app(u"keyring"_s);
        QVERIFY(app.install());
        QVERIFY(app.keyring.become("locked"));
        const QByteArray clipboard = contents(app.root() + u"/data/clipboard-history.json"_s);
        const QByteArray entry = app.keyring.value(signInEntry(app.root()));
        const QByteArray key = app.keyring.value(kClipboardKey);
        const QByteArray settings = contents(app.root() + u"/config/settings.json"_s);
        QVERIFY(app.start());
        QVERIFY(!app.signedIn());

        QCOMPARE(contents(app.root() + u"/data/clipboard-history.json"_s), clipboard);
        QCOMPARE(app.keyring.value(signInEntry(app.root())), entry);
        QCOMPARE(app.keyring.value(kClipboardKey), key);
        QCOMPARE(contents(app.root() + u"/config/settings.json"_s), settings);
        QVERIFY(!QFile::exists(app.root() + u"/data/keys/clipboard.key"_s));
        QVERIFY(!QFile::exists(app.root() + u"/data/session.json"_s));
        // The clipboard's share of the owed purge could not run, so it is still owed.
        QVERIFY(!contents(app.root() + u"/data/wipe-owed.json"_s).isEmpty());

        QVERIFY(app.keyring.become(""));
        QVERIFY(app.harness.restart());
        QVERIFY(app.signedIn());
        const QJsonObject old = object(fixture(u"keyring"_s) + u"/after-old-start.json"_s);
        QCOMPARE(result(app.harness, u"clipboard_get"_s).value(u"rows"_s), old.value(u"clipboardRows"_s));
        QVERIFY(!QFile::exists(app.root() + u"/data/wipe-owed.json"_s));
    }

    // The old app read a key file in each of these forms.
    void aKeyFileInAnyOldFormOpensTheClipboard_data() {
        QTest::addColumn<int>("form");
        QTest::newRow("base64url") << 0;
        QTest::newRow("base64") << 1;
        QTest::newRow("base64 with a newline") << 2;
    }

    void aKeyFileInAnyOldFormOpensTheClipboard() {
        QFETCH(int, form);
        Updated app(u"files"_s);
        QVERIFY(app.install());
        const QString file = app.root() + u"/data/keys/clipboard.key"_s;
        const QByteArray raw = contents(file);
        QCOMPARE(raw.size(), 32);
        const QByteArray encoded = form == 0   ? raw.toBase64(QByteArray::Base64UrlEncoding)
                                   : form == 1 ? raw.toBase64()
                                               : raw.toBase64() + '\n';
        QVERIFY(write(file, encoded));
        QVERIFY(app.start());

        const QJsonObject old = object(fixture(u"files"_s) + u"/after-old-start.json"_s);
        QCOMPARE(result(app.harness, u"clipboard_get"_s).value(u"rows"_s), old.value(u"clipboardRows"_s));
        QCOMPARE(contents(file), encoded);
    }

    void aClipboardSavedInTheClearIsSealedAndKept() {
        Updated app(u"files"_s);
        QVERIFY(app.install());
        const QString file = app.root() + u"/data/clipboard-history.json"_s;
        const QJsonObject saved = clipboardOnDisk(app.root());
        QVERIFY(!saved.isEmpty());
        QVERIFY(write(file, compactJson(saved)));
        QVERIFY(app.start());

        const QJsonObject old = object(fixture(u"files"_s) + u"/after-old-start.json"_s);
        QCOMPARE(result(app.harness, u"clipboard_get"_s).value(u"rows"_s), old.value(u"clipboardRows"_s));
        QVERIFY(Kivi::SecureStore::isEncrypted(contents(file)));
        QCOMPARE(clipboardOnDisk(app.root()), saved);
    }

    // History written before there were accounts has no owner columns.
    void historyWithoutOwnerColumnsGainsThemAndKeepsItsRows() {
        Updated app(u"files"_s);
        QVERIFY(app.install());
        const QString database = app.root() + u"/data/history.sqlite"_s;
        QVERIFY(QFile::remove(database));
        // The owed purge would take a row this old.
        QVERIFY(QFile::remove(app.root() + u"/data/deletion.sqlite"_s));
        QVERIFY(QFile::remove(app.root() + u"/data/wipe-owed.json"_s));
        {
            QSqlDatabase db = QSqlDatabase::addDatabase(u"QSQLITE"_s, u"before"_s);
            db.setDatabaseName(database);
            QVERIFY(db.open());
            QSqlQuery query(db);
            QVERIFY(query.exec(
                u"CREATE TABLE takes (id TEXT PRIMARY KEY, created_at TEXT NOT NULL, mode TEXT NOT NULL, "
                "status TEXT NOT NULL, raw_text TEXT NOT NULL DEFAULT '', "
                "formatted_text TEXT NOT NULL DEFAULT '', app_name TEXT NOT NULL DEFAULT '', "
                "app_class TEXT NOT NULL DEFAULT '', language_hint TEXT NOT NULL DEFAULT '', "
                "style_preset TEXT NOT NULL DEFAULT '', duration_ms INTEGER NOT NULL DEFAULT 0, "
                "error TEXT NOT NULL DEFAULT '')"_s));
            QVERIFY(query.exec(
                u"INSERT INTO takes VALUES ('early', '2020-01-02T03:04:05.000Z', 'dictate', 'complete', "
                "'hello there', 'Hello there.', 'firefox', 'firefox', 'en-IN', 'formal', 1500, '')"_s));
        }
        QSqlDatabase::removeDatabase(u"before"_s);
        QVERIFY(app.start());

        const QJsonObject take = row(app.harness.history(), u"early"_s);
        QCOMPARE(take.value(u"formatted_text"_s).toString(), u"Hello there."_s);
        QCOMPARE(take.value(u"created_at"_s).toString(), u"2020-01-02T03:04:05.000Z"_s);
        QCOMPARE(take.value(u"duration_ms"_s).toInt(), 1500);
        const QJsonArray rows = sqlRows(database, u"SELECT owner_id, workspace_id FROM takes WHERE id = 'early'"_s);
        QCOMPARE(rows, QJsonArray({QJsonObject{{u"owner_id"_s, u"user-1"_s}, {u"workspace_id"_s, kWorkspace}}}));
    }

    void everySettingSurvivesAndOnlyAChangeRewritesTheFile() {
        Updated app(u"settings"_s);
        QVERIFY(app.install());
        const QString file = app.root() + u"/config/settings.json"_s;
        const QByteArray bytes = contents(file);
        QJsonObject saved = object(file);
        QCOMPARE(saved.size(), 21);
        QVERIFY(saved.value(u"incognito"_s).toBool());
        QVERIFY(app.start());

        // Incognito does not outlast a run, in the old app either.
        saved.insert(u"incognito"_s, false);
        QCOMPARE(app.harness.state().value(u"settings"_s).toObject(), saved);
        QCOMPARE(contents(file), bytes);

        QVERIFY(app.harness.call(u"settings_set"_s, {{u"settings"_s, QJsonObject{{u"sounds"_s, true}}}}));
        saved.insert(u"sounds"_s, true);
        QCOMPARE(object(file), saved);
    }

    // What the new service writes has the shape the old files have, so nothing
    // about the data keeps a person from going back.
    void whatIsWrittenNowHasTheOldShape() {
        Updated app(u"files"_s);
        QVERIFY(app.install());
        const QString data = app.root() + u"/data"_s;
        const QDir audio(data + u"/retained-audio"_s);
        const QStringList oldRecordings = audio.entryList({u"*.wav"_s});
        const QStringList oldMeta = object(audio.filePath(u"orphan-failed.json"_s)).keys();
        const QByteArray key = contents(data + u"/keys/clipboard.key"_s);
        QVERIFY(app.start());
        // Nothing on the machine running this is muffled for the take below.
        QVERIFY(app.harness.call(
            u"settings_set"_s,
            {{u"settings"_s, QJsonObject{{u"incognito"_s, false}, {u"audioWhenDictating"_s, u"keepPlaying"_s}}}}));

        app.harness.service.finalFor = [](const QJsonObject &) {
            return QJsonObject{{u"type"_s, u"error"_s}, {u"code"_s, u"INTERNAL_ERROR"_s},
                               {u"message"_s, u"made-up failure"_s}};
        };
        app.harness.service.sawContext = false;
        QVERIFY(app.harness.call(u"start"_s));
        QTRY_VERIFY(app.harness.service.client && app.harness.service.sawContext);
        app.harness.capture.feed(QByteArray(kivi::take::kFrameBytes, 'n'));
        QVERIFY(app.harness.call(u"stop"_s));
        QTRY_COMPARE_WITH_TIMEOUT(app.harness.state().value(u"lastTakeStatus"_s).toString(), u"failed"_s, 5000);
        const QString id = app.harness.state().value(u"lastTakeId"_s).toString();
        QVERIFY(!oldRecordings.contains(id + u".wav"_s));
        QCOMPARE(object(audio.filePath(id + u".json"_s)).keys(), oldMeta);
        const QJsonArray filed =
            sqlRows(data + u"/history.sqlite"_s,
                    u"SELECT owner_id, org_id, workspace_id FROM takes WHERE id = '%1'"_s.arg(id));
        QCOMPARE(filed, QJsonArray({QJsonObject{
                            {u"owner_id"_s, u"user-1"_s}, {u"org_id"_s, kOrg}, {u"workspace_id"_s, kWorkspace}}}));

        QVERIFY(app.harness.call(u"clipboard_record"_s, {{u"text"_s, u"copied after updating"_s}}));
        const QJsonObject clipboard = clipboardOnDisk(app.root());
        QCOMPARE(clipboard.keys(), QStringList({u"entries"_s, u"owner"_s, u"version"_s}));
        QCOMPARE(clipboard.value(u"version"_s).toInt(), 1);
        QCOMPARE(clipboard.value(u"owner"_s).toString(), u"user-1"_s);
        const QJsonObject newest = clipboard.value(u"entries"_s).toArray().first().toObject();
        QCOMPARE(newest.keys(), QStringList({u"createdAt"_s, u"id"_s, u"source"_s, u"text"_s}));
        QCOMPARE(newest.value(u"text"_s).toString(), u"copied after updating"_s);
        QCOMPARE(contents(data + u"/keys/clipboard.key"_s), key);
    }

    // The real program, told nothing but where home is.
    void theProgramLooksWhereTheOldOneSaved() {
        QTemporaryDir dir;
        const QString home = dir.path() + u"/home"_s;
        const QString runtime = dir.path() + u"/run"_s;
        const QString data = home + u"/.local/share/kivi"_s;
        QVERIFY(QDir().mkpath(home + u"/.config/kivi"_s) && QDir().mkpath(data) && QDir().mkpath(runtime));
        QVERIFY(QFile::setPermissions(runtime, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));
        QVERIFY(QFile::copy(fixture(u"settings"_s) + u"/config/settings.json"_s,
                            home + u"/.config/kivi/settings.json"_s));
        // Signed out, so only the two rows from before accounts are shown.
        QVERIFY(QFile::copy(fixture(u"files"_s) + u"/data/history.sqlite"_s, data + u"/history.sqlite"_s));
        QVERIFY(QFile::setPermissions(data + u"/history.sqlite"_s, QFile::ReadOwner | QFile::WriteOwner));

        QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
        for (const char *name : {"KIVI_CONFIG_DIR", "KIVI_DATA_DIR", "KIVI_RUNTIME_DIR", "KIVI_SOCKET_PATH",
                                 "XDG_CONFIG_HOME", "XDG_DATA_HOME", "DBUS_SESSION_BUS_ADDRESS", "WAYLAND_DISPLAY",
                                 "DISPLAY", "SWAYSOCK", "HYPRLAND_INSTANCE_SIGNATURE"})
            environment.remove(QString::fromLatin1(name));
        environment.insert(u"HOME"_s, home);
        environment.insert(u"XDG_RUNTIME_DIR"_s, runtime);
        environment.insert(u"KIVI_DISABLE_SECRET_SERVICE"_s, u"1"_s);
        environment.insert(u"QT_QPA_PLATFORM"_s, u"offscreen"_s);
        QProcess service;
        service.setProcessEnvironment(environment);
        const ScopedEnv socket("KIVI_SOCKET_PATH", (runtime + u"/kivi/control.sock"_s).toUtf8());
        service.start(QStringLiteral(KIVI_TEST_BINARY), {u"--daemon"_s});
        QVERIFY(service.waitForStarted());
        QTRY_VERIFY_WITH_TIMEOUT(QFile::exists(runtime + u"/kivi/control.sock"_s), 8000);

        // A window of the same version as the program; an older one is turned away.
        QCoreApplication::setApplicationVersion(QStringLiteral(KIVI_TEST_VERSION));
        kivi::ipc::Client window;
        QHash<QString, QJsonObject> shown;
        connect(&window, &kivi::ipc::Client::event, &window,
                [&shown](const QString &topic, const QJsonObject &payload) { shown.insert(topic, payload); });
        window.connectToService();
        QTRY_VERIFY_WITH_TIMEOUT(shown.contains(u"state"_s) && shown.contains(u"history"_s), 8000);

        // The pill would start the service again once it is gone.
        // Here it has no desktop to show on and quits by itself; elsewhere it
        // writes its process ID first.
        const int pill = contents(runtime + u"/kivi/pill.lock"_s).split('\n').value(0).toInt();
        if (pill > 0)
            ::kill(pill, SIGKILL);
        window.request(u"shutdown"_s, {}, this, [](bool, const QJsonObject &, const Message &) {});
        QVERIFY(service.waitForFinished(8000));

        QJsonObject settings = object(home + u"/.config/kivi/settings.json"_s);
        settings.insert(u"incognito"_s, false);
        QCOMPARE(shown.value(u"state"_s).value(u"state"_s).toObject().value(u"settings"_s).toObject(), settings);
        const QJsonArray items = shown.value(u"history"_s).value(u"items"_s).toArray();
        QCOMPARE(items.size(), 2);
        QCOMPARE(row(items, u"legacy-complete"_s).value(u"formatted_text"_s).toString(),
                 u"From before accounts."_s);
        QCOMPARE(row(items, u"legacy-raw"_s).value(u"raw_text"_s).toString(), u"raw from before accounts."_s);
    }
};

QTEST_GUILESS_MAIN(StoreUpgradeTests)

#include "store_upgrade_tests.moc"
