// The data users already have. tests/fixtures/old-data was written by Kivi
// before the rewrite, with made-up content.

#include <QCryptographicHash>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QtTest>

#include "store/clipboard.h"
#include "store/deletion.h"
#include "store/history.h"
#include "store/retainedaudio.h"
#include "store/sealed_file.h"
#include "store/securestore.h"
#include "store/settings.h"
#include "store/settings_store.h"

#include "support/fake_servers.h"
#include "support/files.h"
#include "support/golden.h"
#include "support/harness.h"

using namespace support;

namespace {

bool copyOldData(const QString &to) {
    const QString from = QStringLiteral(KIVI_TEST_DATA_DIR "/fixtures/old-data");
    QDirIterator walk(from, QDir::Files | QDir::Hidden, QDirIterator::Subdirectories);
    while (walk.hasNext()) {
        const QString source = walk.next();
        const QString target = to + source.mid(from.size());
        if (!QDir().mkpath(QFileInfo(target).path()) || !QFile::copy(source, target)
            || !QFile::setPermissions(target, QFile::ReadOwner | QFile::WriteOwner))
            return false;
    }
    return true;
}

QByteArray read(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

QJsonObject object(const QString &path) { return QJsonDocument::fromJson(read(path)).object(); }

QJsonObject result(DaemonHarness &harness, const QString &command) {
    QJsonObject response;
    harness.call(command, {}, &response);
    return response.value("result").toObject();
}

QStringList ids(const QJsonArray &rows) {
    QStringList found;
    for (const QJsonValue &row : rows)
        found << row.toObject().value("id").toString();
    return found;
}

bool writeFakeSecretTool(const QString &dir) {
    const QByteArray store = "'" + (dir + "/keyring").toUtf8() + "'";
    return QDir().mkpath(dir + "/keyring") && QDir().mkpath(dir + "/bin")
           && writeExecutable(dir + "/bin/secret-tool",
                              "#!/bin/bash\nstore=" + store
                                  + "\nkey=${!#}\ncase $1 in\n"
                                    "lookup) cat \"$store/$key\" 2>/dev/null || exit 1 ;;\n"
                                    "store) cat >\"$store/$key\" ;;\n"
                                    "clear) rm -f \"$store/$key\" ;;\nesac\n");
}

} // namespace

class StoreTests : public QObject {
    Q_OBJECT

private slots:
    void oldDataStillLoads() {
        DaemonHarness harness;
        const QString dir = harness.dir.path();
        QVERIFY(copyOldData(dir));
        const QByteArray settings = read(dir + "/config/settings.json");
        const QByteArray session = read(dir + "/data/session.json");
        QVERIFY(!settings.isEmpty() && !session.isEmpty());
        harness.service.finalFor = [](const QJsonObject &) { return finalMessage("Said again."); };
        QVERIFY(startService(harness, false));

        const QJsonObject status = result(harness, "status");
        QVERIFY(status.value("signedIn").toBool());
        QCOMPARE(status.value("email").toString(), QString("demo@example.com"));
        QCOMPARE(status.value("name").toString(), QString("Demo User"));
        QCOMPARE(status.value("settings").toObject().size(), 21);
        QCOMPARE(status.value("settings").toObject(), object(dir + "/config/settings.json"));
        QCOMPARE(read(dir + "/config/settings.json"), settings);
        QCOMPARE(read(dir + "/data/session.json"), session);

        // The deletion that was still owed runs at startup.
        const QJsonArray rows = harness.history();
        QCOMPARE(ids(rows), QStringList({"take-failed", "take-complete"}));
        QVERIFY(!QFile::exists(dir + "/data/wipe-owed.json"));
        const QJsonObject complete = rows.at(1).toObject();
        QCOMPARE(complete.value("formatted_text").toString(), QString("Hello there."));
        QCOMPARE(complete.value("raw_text").toString(), QString("hello there"));
        QCOMPARE(complete.value("app_name").toString(), QString("firefox"));
        QCOMPARE(complete.value("language_hint").toString(), QString("en-IN"));
        QCOMPARE(complete.value("style_preset").toString(), QString("formal"));
        QCOMPARE(complete.value("duration_ms").toInt(), 1500);

        const QJsonObject clipboard = result(harness, "clipboard_get");
        QStringList copies;
        for (const QJsonValue &row : clipboard.value("rows").toArray())
            copies << row.toObject().value("source").toString() + ": " + row.toObject().value("text").toString();
        QCOMPARE(copies, QStringList({"kivi: a transcript kept from before", "general: a copy kept from before"}));

        QVERIFY(rows.at(0).toObject().value("canRetry").toBool());
        QVERIFY(harness.call("take_retry", {{"takeId", "take-failed"}}));
        QTRY_COMPARE_WITH_TIMEOUT(harness.history().at(0).toObject().value("formatted_text").toString(),
                                  QString("Said again."), 5000);
    }

    void keyringHoldsTheSignInAndTheKeys() {
        DaemonHarness harness;
        qunsetenv("KIVI_DISABLE_SECRET_SERVICE");
        const QString dir = harness.dir.path();
        const QString file = dir + "/data/session.json";
        const QString entry = dir + "/keyring/auth-"
                              + QString::fromLatin1(QCryptographicHash::hash(file.toUtf8(), QCryptographicHash::Sha256)
                                                        .toHex()
                                                        .left(20));
        QVERIFY(writeFakeSecretTool(dir));
        QVERIFY(startService(harness, false));
        const auto signedIn = [&] { return harness.state().value("signedIn").toBool(); };

        QVERIFY(harness.call("login_password", {{"email", "demo@example.com"}, {"password", "secret"}}));
        QTRY_VERIFY(signedIn());
        QCOMPARE(object(entry).keys(), QStringList({"email", "name", "orgId", "orgJwt", "orgJwtExpires",
                                                    "sessionToken", "userId", "workspaceId"}));
        QVERIFY(!QFile::exists(file));
        QVERIFY(harness.restart());
        QVERIFY(signedIn());

        QVERIFY(harness.call("settings_set", {{"settings", QJsonObject{{"clipboardHistory", true}}}}));
        QVERIFY(harness.call("clipboard_record", {{"text", "kept"}}));
        QCOMPARE(QByteArray::fromBase64(read(dir + "/keyring/data-key-clipboard"), QByteArray::Base64UrlEncoding).size(),
                 32);
        QVERIFY(!QDir(dir + "/data/keys").exists());

        QVERIFY(harness.call("sign_out"));
        QVERIFY(!QFile::exists(entry));

        // Sign-out may still be with the keyring; stopping the service finishes it.
        QVERIFY(harness.restart());
        QVERIFY(!signedIn());

        // A session file from a machine that had no keyring moves into it.
        QVERIFY(writeDemoSession(dir + "/data"));
        QVERIFY(harness.restart());
        QVERIFY(signedIn());
        QTRY_VERIFY(!QFile::exists(file)); // the move does not hold up the start
        QCOMPARE(object(entry).value("sessionToken").toString(), QString("session-token"));
        QVERIFY(!QFile::exists(file));
    }

    void settingsPersist() {
        QTemporaryDir dir;
        const QString path = dir.path() + "/settings.json";
        const Settings defaults = Settings::load(path);
        QVERIFY(defaults.languageHint.isEmpty());
        QVERIFY(defaults.stylePreset.isEmpty());
        QCOMPARE(defaults.autoPaste, true);
        QCOMPARE(defaults.voiceSendEnabled, false);
        QCOMPARE(defaults.voiceSendTrigger, QStringLiteral("send"));
        QCOMPARE(defaults.voiceSendAutoStop, true);
        QCOMPARE(defaults.voiceSendPressEnter, true);
        QCOMPARE(defaults.voiceSendAllowTerminals, false);
        QCOMPARE(defaults.voiceSendAllowUnverifiedFocus, false);
        QCOMPARE(defaults.screenContext, false);
        QCOMPARE(defaults.clipboardHistory, false);
        QCOMPARE(defaults.appearance, QStringLiteral("system"));
        QCOMPARE(defaults.incognito, false);
        QCOMPARE(defaults.idleTimeoutSecs, 180);
        QCOMPARE(defaults.pillVisibility, QStringLiteral("show"));
        QCOMPARE(defaults.pillPosition, QStringLiteral("bottom"));
        QVERIFY(qFuzzyCompare(defaults.pillScale, 1.3));
        QCOMPARE(defaults.sounds, true);
        QCOMPARE(defaults.audioWhenDictating, QStringLiteral("keepPlaying"));
        QCOMPARE(Settings::audioWhenDictatingModes().size(), 5);
        for (const QString &mode : Settings::audioWhenDictatingModes()) {
            QCOMPARE(Settings::fromJson(QJsonObject{{QStringLiteral("audioWhenDictating"), mode}})
                         .audioWhenDictating,
                     mode);
        }

        Settings settings = defaults;
        settings.languageHint = QStringLiteral("hi-IN");
        settings.stylePreset = QStringLiteral("casual");
        settings.appearance = QStringLiteral("light");
        settings.incognito = true;
        settings.autoPaste = false;
        settings.voiceSendEnabled = true;
        settings.voiceSendTrigger = QStringLiteral("Send now");
        settings.voiceSendAutoStop = false;
        settings.voiceSendPressEnter = false;
        settings.voiceSendAllowTerminals = true;
        settings.voiceSendAllowUnverifiedFocus = true;
        settings.inputDevice = QStringLiteral("alsa_input.test");
        settings.screenContext = true;
        settings.clipboardHistory = true;
        settings.idleTimeoutSecs = 600;
        settings.pillVisibility = QStringLiteral("auto");
        settings.pillPosition = QStringLiteral("top");
        settings.pillScale = 1.5;
        settings.sounds = false;
        settings.audioWhenDictating = QStringLiteral("muffle");
        QVERIFY(settings.save(path));

        const Settings loaded = Settings::load(path);
        QCOMPARE(loaded.languageHint, QStringLiteral("hi-IN"));
        QCOMPARE(loaded.stylePreset, QStringLiteral("casual"));
        QCOMPARE(loaded.appearance, QStringLiteral("light"));
        QCOMPARE(loaded.incognito, true);
        QCOMPARE(loaded.autoPaste, false);
        QCOMPARE(loaded.voiceSendEnabled, true);
        QCOMPARE(loaded.voiceSendTrigger, QStringLiteral("Send now"));
        QCOMPARE(loaded.voiceSendAutoStop, false);
        QCOMPARE(loaded.voiceSendPressEnter, false);
        QCOMPARE(loaded.voiceSendAllowTerminals, true);
        QCOMPARE(loaded.voiceSendAllowUnverifiedFocus, true);
        QCOMPARE(loaded.inputDevice, QStringLiteral("alsa_input.test"));
        QCOMPARE(loaded.screenContext, true);
        QCOMPARE(loaded.clipboardHistory, true);
        QCOMPARE(loaded.idleTimeoutSecs, 600);
        QCOMPARE(loaded.pillVisibility, QStringLiteral("auto"));
        QCOMPARE(loaded.pillPosition, QStringLiteral("top"));
        QVERIFY(qFuzzyCompare(loaded.pillScale, 1.5));
        QCOMPARE(loaded.sounds, false);
        QCOMPARE(loaded.audioWhenDictating, QStringLiteral("muffle"));

        const Settings invalid = Settings::fromJson(QJsonObject{
            {QStringLiteral("languageHint"), QStringLiteral("xx")},
            {QStringLiteral("stylePreset"), QStringLiteral("bogus")},
            {QStringLiteral("appearance"), QStringLiteral("bogus")},
            {QStringLiteral("idleTimeoutSecs"), 5},
            {QStringLiteral("pillVisibility"), QStringLiteral("bogus")},
            {QStringLiteral("pillPosition"), QStringLiteral("bogus")},
            {QStringLiteral("pillScale"), 9.0},
            {QStringLiteral("autoPaste"), false},
            {QStringLiteral("voiceSendEnabled"), true},
            {QStringLiteral("voiceSendTrigger"), QStringLiteral("!!!")},
            {QStringLiteral("audioWhenDictating"), QStringLiteral("bogus")},
        });
        QVERIFY(invalid.languageHint.isEmpty());
        QVERIFY(invalid.stylePreset.isEmpty());
        QCOMPARE(invalid.appearance, QStringLiteral("system"));
        QCOMPARE(invalid.idleTimeoutSecs, 30);
        QCOMPARE(invalid.autoPaste, false);
        QCOMPARE(invalid.voiceSendEnabled, false);
        QCOMPARE(invalid.voiceSendTrigger, QStringLiteral("send"));
        QCOMPARE(invalid.voiceSendAutoStop, true);
        QCOMPARE(invalid.voiceSendPressEnter, true);
        QCOMPARE(invalid.voiceSendAllowTerminals, false);
        QCOMPARE(invalid.voiceSendAllowUnverifiedFocus, false);
        QCOMPARE(invalid.screenContext, false);
        QCOMPARE(invalid.clipboardHistory, false);
        QCOMPARE(invalid.pillVisibility, QStringLiteral("show"));
        QCOMPARE(invalid.pillPosition, QStringLiteral("bottom"));
        QVERIFY(qFuzzyCompare(invalid.pillScale, 1.6));
        QCOMPARE(invalid.sounds, true);
        QCOMPARE(invalid.audioWhenDictating, QStringLiteral("keepPlaying"));

        const Settings normalized = Settings::fromJson(QJsonObject{
            {QStringLiteral("voiceSendTrigger"), QStringLiteral("  Send   now! ")},
        });
        QCOMPARE(normalized.voiceSendTrigger, QStringLiteral("Send now"));
        QCOMPARE(normalized.voiceSendEnabled, false);
    }

    void clipboardHistoryBehavior() {
        QTemporaryDir dir;
        const QString path = dir.path() + "/clipboard-history.json";

        Kivi::ClipboardHistory history(path);
        history.setEnabled(true);
        history.setOwner(QStringLiteral("owner-a"));
        QCOMPARE(history.count(), 0);
        QCOMPARE(history.owner(), QStringLiteral("owner-a"));

        history.recordText(QStringLiteral("hello"), QStringLiteral("general"));
        QCOMPARE(history.count(), 1);
        history.recordText(QStringLiteral("hello"), QStringLiteral("general"));
        QCOMPARE(history.count(), 1);
        QVariantList rows = history.rows();
        QCOMPARE(rows.size(), 1);
        QCOMPARE(rows.first().toMap().value(QStringLiteral("source")).toString(), QStringLiteral("general"));

        history.recordText(QStringLiteral("hello"), QStringLiteral("kivi"));
        QCOMPARE(history.count(), 2);
        rows = history.rows();
        QCOMPARE(rows.size(), 1);
        QCOMPARE(rows.first().toMap().value(QStringLiteral("source")).toString(), QStringLiteral("clubbed"));
        QCOMPARE(history.rows(QStringLiteral("kivi")).size(), 1);
        QCOMPARE(history.rows(QStringLiteral("general")).size(), 1);

        history.recordText(QStringLiteral("world"), QStringLiteral("general"));
        QCOMPARE(history.count(), 3);
        QCOMPARE(history.rows().size(), 2);
        QCOMPARE(history.rows(QStringLiteral("general")).size(), 2);
        QCOMPARE(history.rows(QStringLiteral("all"), QStringLiteral("wor")).size(), 1);

        Kivi::ClipboardHistory other(path);
        other.setEnabled(true);
        other.setOwner(QStringLiteral("owner-b"));
        QCOMPARE(other.count(), 0);
        QVERIFY(other.rows().isEmpty());
        other.setOwner(QStringLiteral("owner-a"));
        QCOMPARE(other.count(), 3);
        QCOMPARE(other.rows().size(), 2);

        other.setEnabled(false);
        QCOMPARE(other.count(), 0);
        QVERIFY(other.rows().isEmpty());
        other.recordText(QStringLiteral("ignored"), QStringLiteral("general"));
        QCOMPARE(other.count(), 0);
        other.setEnabled(true);
        QCOMPARE(other.count(), 3);

        other.setIncognito(true);
        other.recordText(QStringLiteral("secret"), QStringLiteral("general"));
        QCOMPARE(other.count(), 3);
        QVERIFY(other.rows(QStringLiteral("all"), QStringLiteral("secret")).isEmpty());
        QCOMPARE(other.rows().size(), 2);
        other.setIncognito(false);

        other.recordText(QString(20001, QLatin1Char('x')), QStringLiteral("general"));
        QCOMPARE(other.count(), 3);

        other.removeText(QStringLiteral("world"));
        QCOMPARE(other.count(), 2);
        QCOMPARE(other.rows().size(), 1);
        other.clear();
        QCOMPARE(other.count(), 0);
        QVERIFY(other.rows().isEmpty());
        QVERIFY(!QFile::exists(path));
        QVERIFY(other.persistenceError().isEmpty());
    }

    void historyRoundTrip() {
        QTemporaryDir dir;
        HistoryStore store(dir.path() + "/history.sqlite");
        QVERIFY(store.isValid());
        QCOMPARE(store.count(), 0);

        TakeRecord first;
        first.id = QStringLiteral("a");
        first.createdAt = QDateTime::fromString(QStringLiteral("2026-12-24T10:00:00.000Z"), Qt::ISODateWithMs);
        first.rawText = QStringLiteral("um hello");
        first.formattedText = QStringLiteral("hello world");
        first.appName = QStringLiteral("Slack");
        first.durationMs = 1200;

        TakeRecord second = first;
        second.id = QStringLiteral("b");
        second.createdAt = QDateTime::fromString(QStringLiteral("2026-12-24T10:01:00.000Z"), Qt::ISODateWithMs);
        second.formattedText = QStringLiteral("namaste");
        second.rawText = QStringLiteral("namaste");

        QVERIFY(store.add(first));
        QVERIFY(store.add(second));
        QCOMPARE(store.count(), 2);
        const QVariantList rows = store.list();
        QCOMPARE(rows.size(), 2);
        QCOMPARE(rows[0].toMap().value(QStringLiteral("id")).toString(), QStringLiteral("b"));
        QCOMPARE(rows[1].toMap().value(QStringLiteral("formatted_text")).toString(), QStringLiteral("hello world"));
        const QVariantList found = store.list(10, QStringLiteral("namaste"));
        QCOMPARE(found.size(), 1);
        QCOMPARE(found[0].toMap().value(QStringLiteral("id")).toString(), QStringLiteral("b"));
        QVERIFY(store.remove(QStringLiteral("b")));
        QCOMPARE(store.count(), 1);
        QVERIFY(store.clear());
        QCOMPARE(store.count(), 0);
    }

    void secureStorageHistoryAndDeletionLedger() {
        QTemporaryDir dir;
        ScopedEnv dataEnv("KIVI_DATA_DIR", (dir.path() + "/data").toUtf8());
        ScopedEnv disableSecrets("KIVI_DISABLE_SECRET_SERVICE", "1");

        const QString sealedFile = dir.path() + "/selftest";
        kivi::store::SealedFile writer(sealedFile, QStringLiteral("selftest"));
        QVERIFY(writer.read().bytes.isEmpty());
        QVERIFY(writer.write(QByteArrayLiteral("kept")));
        QFile keyFile(dir.path() + "/data/keys/selftest.key");
        QVERIFY(keyFile.open(QIODevice::ReadOnly));
        const QByteArray key = keyFile.readAll();
        QCOMPARE(key.size(), 32);
        kivi::store::SealedFile reader(sealedFile, QStringLiteral("selftest"));
        QCOMPARE(reader.read().bytes, QByteArrayLiteral("kept"));
        const QByteArray encrypted = Kivi::SecureStore::encrypt(QByteArrayLiteral("hello secret"), key);
        QVERIFY(Kivi::SecureStore::isEncrypted(encrypted));
        QVERIFY(!encrypted.contains("hello secret"));
        QByteArray plain;
        QVERIFY(Kivi::SecureStore::decrypt(encrypted, key, &plain));
        QCOMPARE(plain, QByteArrayLiteral("hello secret"));
        QVERIFY(Kivi::SecureStore::decrypt(Kivi::SecureStore::encrypt(QByteArray(), key), key, &plain));
        QVERIFY(plain.isEmpty());
        QByteArray tampered = encrypted;
        tampered[tampered.size() / 2] = static_cast<char>(tampered.at(tampered.size() / 2) ^ 0x55);
        QVERIFY(!Kivi::SecureStore::decrypt(tampered, key, &plain));

        HistoryStore history(dir.path() + "/history.sqlite");
        QVERIFY(history.isValid());
        TakeRecord first;
        first.id = QStringLiteral("a-old");
        first.ownerId = QStringLiteral("user-a");
        first.orgId = QStringLiteral("org-1");
        first.workspaceId = QStringLiteral("ws-1");
        first.createdAt = QDateTime::fromString(QStringLiteral("2026-12-24T10:00:00.000Z"), Qt::ISODateWithMs);
        first.rawText = QStringLiteral("old");
        first.formattedText = QStringLiteral("old");
        TakeRecord second = first;
        second.id = QStringLiteral("a-new");
        second.createdAt = QDateTime::fromString(QStringLiteral("2026-12-24T11:00:00.000Z"), Qt::ISODateWithMs);
        second.workspaceId = QStringLiteral("ws-2");
        second.formattedText = QStringLiteral("new");
        TakeRecord other = first;
        other.id = QStringLiteral("b-old");
        other.ownerId = QStringLiteral("user-b");
        QVERIFY(history.add(first));
        QVERIFY(history.add(second));
        QVERIFY(history.add(other));
        history.setOwner(QStringLiteral("user-a"), QStringLiteral("org-1"), QStringLiteral("ws-1"));
        QCOMPARE(history.count(), 2);
        QCOMPARE(history.listForOwner(QStringLiteral("user-b")).size(), 1);
        QVERIFY(history.purgeOwnerBefore(QStringLiteral("user-a"),
                                         second.createdAt.addSecs(-1), QStringLiteral("org-1"),
                                         QStringLiteral("ws-1"), false));
        QCOMPARE(history.count(), 1);
        QCOMPARE(history.list().first().toMap().value(QStringLiteral("id")).toString(),
                 QStringLiteral("a-new"));
        QVERIFY(history.clear());
        QCOMPARE(history.count(), 0);
        QCOMPARE(history.listForOwner(QStringLiteral("user-b")).size(), 1);
        TakeRecord legacy = first;
        legacy.id = QStringLiteral("legacy");
        legacy.ownerId.clear();
        history.setOwner(QString());
        QVERIFY(history.add(legacy));
        history.setOwner(QStringLiteral("user-a"), QStringLiteral("org-1"), QStringLiteral("ws-1"));
        QVERIFY(history.claimUnclaimed(QStringLiteral("user-a"), QStringLiteral("org-1"),
                                       QStringLiteral("ws-1")) >= 1);
        QCOMPARE(history.listForOwner(QStringLiteral("user-a")).size(), 1);
        QCOMPARE(history.listForOwner(QStringLiteral("user-a")).first().toMap().value(QStringLiteral("id")).toString(),
                 QStringLiteral("legacy"));

        Kivi::RetainedAudioStore audio(dir.path() + "/retained");
        const QByteArray pcm(kivi::take::kFrameBytes * 2, 'x');
        QVERIFY(audio.save(QStringLiteral("take-old"), QStringLiteral("user-a"), pcm, 16000, 1,
                           QJsonObject{{QStringLiteral("createdAt"), QStringLiteral("2026-12-24T10:00:00.000Z")}}));
        QVERIFY(audio.save(QStringLiteral("take-new"), QStringLiteral("user-a"), pcm, 16000, 1,
                           QJsonObject{{QStringLiteral("createdAt"), QStringLiteral("2026-12-24T11:00:00.000Z")}}));
        QVERIFY(audio.save(QStringLiteral("take-b"), QStringLiteral("user-b"), pcm, 16000, 1,
                           QJsonObject{{QStringLiteral("createdAt"), QStringLiteral("2026-12-24T10:00:00.000Z")}}));
        const QDateTime cutoff = QDateTime::fromString(QStringLiteral("2026-12-24T10:30:00.000Z"),
                                                       Qt::ISODateWithMs);
        QCOMPARE(audio.purgeBefore(QStringLiteral("user-a"), cutoff), 1);
        QVERIFY(!audio.contains(QStringLiteral("take-old")));
        QVERIFY(audio.contains(QStringLiteral("take-new")));
        QVERIFY(audio.contains(QStringLiteral("take-b")));
        const QFileDevice::Permissions perms =
            QFile::permissions(dir.path() + "/retained/take-new.wav");
        QVERIFY((perms & (QFileDevice::ReadGroup | QFileDevice::ReadOther)) == 0);
        QVERIFY(audio.clearOwner(QStringLiteral("user-a")));
        QVERIFY(!audio.contains(QStringLiteral("take-new")));
        QVERIFY(audio.contains(QStringLiteral("take-b")));

        DeletionLedger ledger(dir.path() + "/deletion.sqlite");
        QVERIFY(ledger.isValid());
        QDateTime parsed;
        QVERIFY(!DeletionLedger::parseUtcStrict(QStringLiteral("2026-12-24T10:00:00"), &parsed));
        QVERIFY(DeletionLedger::parseUtcStrict(QStringLiteral("2026-12-24T10:00:00.123Z"), &parsed));
        const QString org = QStringLiteral("01a01bd8-2cd7-7c19-be6e-59b037425827");
        const QString ws = QStringLiteral("01a01bd8-2cea-7b61-95e4-7a640cf85023");
        DeletionPurge accepted;
        QVERIFY(!ledger.applyCompleted(QStringLiteral("u"), QStringLiteral("bad"), parsed,
                                       QStringLiteral("not-a-guid"), QString(), &accepted));
        QVERIFY(ledger.recordPreflight(QStringLiteral("u")));
        QVERIFY(ledger.read(QStringLiteral("u")).reconciliationRequired);
        QVERIFY(ledger.recordScheduled(QStringLiteral("u"), QStringLiteral("req"),
                                       parsed.addDays(7), org, ws));
        QVERIFY(!ledger.read(QStringLiteral("u")).reconciliationRequired);
        QVERIFY(ledger.recordCancelled(QStringLiteral("u")));
        QVERIFY(ledger.read(QStringLiteral("u")).pendingId.isEmpty());
        QVERIFY(ledger.applyCompleted(QStringLiteral("u"), QStringLiteral("del-1"), parsed, org, ws,
                                      &accepted));
        QCOMPARE(accepted.id, QStringLiteral("del-1"));
        QVERIFY(!accepted.accountWide);
        QVERIFY(ledger.read(QStringLiteral("u")).hasPurgeOwed());
        accepted = DeletionPurge();
        QVERIFY(ledger.applyCompleted(QStringLiteral("u"), QStringLiteral("del-1"), parsed, org, ws,
                                      &accepted));
        QVERIFY(accepted.id.isEmpty());
        accepted = DeletionPurge();
        QVERIFY(ledger.applyCompleted(QStringLiteral("u"), QStringLiteral("del-2"), parsed.addSecs(1),
                                      QString(), QString(), &accepted));
        QCOMPARE(accepted.id, QStringLiteral("del-2"));
        QVERIFY(accepted.accountWide);
        QCOMPARE(ledger.owedPurges().size(), 1);
        QVERIFY(ledger.markWipeOwed(QStringLiteral("u"), QStringLiteral("del-2")));
        QVERIFY(ledger.wipeOwedOwners().contains(QStringLiteral("u")));
        QVERIFY(ledger.finishPurge(QStringLiteral("u"), QStringLiteral("del-2")));
        QVERIFY(ledger.owedPurges().isEmpty());
        QVERIFY(ledger.clearWipeOwed(QStringLiteral("u"), QStringLiteral("del-2")));
        QVERIFY(!ledger.wipeOwedOwners().contains(QStringLiteral("u")));
    }

    void clipboardEncryptionAndOwnerPurge() {
        QTemporaryDir dir;
        ScopedEnv dataEnv("KIVI_DATA_DIR", (dir.path() + "/data").toUtf8());
        ScopedEnv disableSecrets("KIVI_DISABLE_SECRET_SERVICE", "1");
        const QString path = dir.path() + "/clipboard-history.json";
        Kivi::ClipboardHistory clipboard(path);
        clipboard.setOwner(QStringLiteral("user-a"));
        clipboard.recordText(QStringLiteral("secret alpha"), QStringLiteral("kivi"));
        QFile stored(path);
        QVERIFY(stored.open(QIODevice::ReadOnly));
        const QByteArray raw = stored.readAll();
        stored.close();
        QVERIFY(Kivi::SecureStore::isEncrypted(raw));
        QVERIFY(!raw.contains("secret alpha"));
        Kivi::ClipboardHistory reloaded(path);
        reloaded.setOwner(QStringLiteral("user-a"));
        QCOMPARE(reloaded.count(), 1);
        QCOMPARE(reloaded.rows().first().toMap().value(QStringLiteral("text")).toString(),
                 QStringLiteral("secret alpha"));
        const QDateTime future = QDateTime::currentDateTimeUtc().addSecs(5);
        QVERIFY(reloaded.purgeOwnerBefore(QStringLiteral("someone-else"), future));
        QVERIFY(QFile::exists(path));
        QVERIFY(reloaded.purgeOwnerBefore(QStringLiteral("user-a"), future));
        QVERIFY(!QFile::exists(path));
        QCOMPARE(reloaded.count(), 0);
    }
    void settingsStoreChangesOnlyTheKeysGiven() {
        QTemporaryDir dir;
        ScopedEnv config("KIVI_CONFIG_DIR", dir.path().toUtf8());
        Settings saved;
        saved.stylePreset = QStringLiteral("formal");
        saved.incognito = true;
        QVERIFY(saved.save());

        SettingsStore store;
        QVERIFY(!store.current().incognito);
        QList<Settings> before;
        connect(&store, &SettingsStore::changed, this, [&](const Settings &was) { before << was; });

        store.apply({{QStringLiteral("sounds"), false}});
        QVERIFY(!store.current().sounds);
        QCOMPARE(store.current().stylePreset, QStringLiteral("formal"));
        QCOMPARE(before.size(), 1);
        QVERIFY(before.first().sounds);
        QVERIFY(!Settings::load().sounds);

        store.apply({{QStringLiteral("voiceSendTrigger"), QStringLiteral("!!!")},
                     {QStringLiteral("voiceSendEnabled"), true}});
        QCOMPARE(store.current().voiceSendTrigger, QStringLiteral("send"));
        QVERIFY(store.current().voiceSendEnabled);
        store.apply({{QStringLiteral("voiceSendTrigger"), QStringLiteral("  Send  now. ")}});
        QCOMPARE(store.current().voiceSendTrigger, QStringLiteral("Send now"));
        QCOMPARE(before.size(), 3);
    }

    void historyKeepsTheWorkspaceItIsGiven() {
        QTemporaryDir dir;
        HistoryStore history(dir.path() + "/history.sqlite");
        history.setOwner(QStringLiteral("user-1"), QStringLiteral("org-1"), QStringLiteral("workspace-1"));
        TakeRecord current;
        current.id = QStringLiteral("current");
        QVERIFY(history.add(current));
        TakeRecord owned;
        owned.id = QStringLiteral("owned");
        owned.ownerId = QStringLiteral("user-1");
        owned.rawText = QStringLiteral("raw words");
        QVERIFY(history.add(owned));

        const auto first = history.find(QStringLiteral("current"));
        QVERIFY(first.has_value());
        QCOMPARE(first->workspaceId, QStringLiteral("workspace-1"));
        const auto second = history.find(QStringLiteral("owned"));
        QVERIFY(second.has_value());
        QCOMPARE(second->rawText, QStringLiteral("raw words"));
        QVERIFY(second->orgId.isEmpty());
        QVERIFY(second->workspaceId.isEmpty());
        QVERIFY(!history.find(QStringLiteral("nothing")).has_value());
    }

};

QTEST_GUILESS_MAIN(StoreTests)
#include "store_tests.moc"
