// The data users already have. tests/fixtures/old-data was written by Kivi
// before the rewrite, with made-up content.

#include <QCryptographicHash>
#include <QDirIterator>
#include <QtTest>

#include "support/golden.h"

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
        QVERIFY(harness.call("take_retry", {{"id", "take-failed"}}));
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

        // A session file from a machine that had no keyring moves into it.
        QVERIFY(writeDemoSession(dir + "/data"));
        QVERIFY(harness.restart());
        QVERIFY(signedIn());
        QCOMPARE(object(entry).value("sessionToken").toString(), QString("session-token"));
        QVERIFY(!QFile::exists(file));
    }
};

QTEST_GUILESS_MAIN(StoreTests)
#include "store_tests.moc"
