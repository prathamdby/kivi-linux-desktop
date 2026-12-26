// The account commands of the service, each recorded as tests/golden/<name>.json:
// the reply, the events, the requests to the server and the files written.

#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QtTest>

#include "support/golden.h"

using namespace support;

class AccountCommandTests : public QObject {
    Q_OBJECT

private slots:
    void passwordSignInAndOut() {
        DaemonHarness harness;
        QVERIFY(startService(harness, false));
        Recorder recorder(harness);
        QVERIFY(recorder.open());
        recorder.run("wrong password", "login_password", {{"email", "demo@example.com"}, {"password", "wrong"}});
        recorder.run("dismiss the error", "clear_error");
        recorder.run("sign in", "login_password", {{"email", " demo@example.com "}, {"password", "secret"}});
        recorder.run("sign out", "sign_out");
        VERIFY_GOLDEN(recorder, "sign_in_password");
    }

    void emailCodeSignIn() {
        DaemonHarness harness;
        QVERIFY(startService(harness, false));
        Recorder recorder(harness);
        QVERIFY(recorder.open());
        recorder.run("code before an email", "otp_verify", {{"code", "123456"}});
        recorder.run("not an email", "otp_request", {{"email", "demo"}});
        recorder.run("send a code", "otp_request", {{"email", "demo@example.com"}});
        recorder.run("wrong code", "otp_verify", {{"code", "000000"}});
        recorder.run("right code", "otp_verify", {{"code", "123456"}});
        VERIFY_GOLDEN(recorder, "sign_in_email_code");
    }

    void googleSignIn() {
        DaemonHarness harness;
        QVERIFY(startService(harness, false));
        Recorder recorder(harness);
        QVERIFY(recorder.open());
        const QString browser = harness.dir.path() + "/browser";
        recorder.run("start", "google_signin");
        QTRY_VERIFY(QFile::exists(browser));
        QFile opened(browser);
        QVERIFY(opened.open(QIODevice::ReadOnly));
        QCOMPARE(opened.readAll(), QByteArray("https://kivi.sarvam.ai/auth/google/start?to="
                                              "https%3A%2F%2Faccounts.example%2Fo%2Fauthorize%3Fstate%3D1"
                                              "%26prompt%3Dselect_account"));
        QNetworkAccessManager network;
        std::unique_ptr<QNetworkReply> page;
        recorder.observe("the browser comes back", [&] {
            page.reset(network.get(QNetworkRequest(QUrl("http://127.0.0.1:51234/callback?code=back"))));
            return QTest::qWaitFor([&] { return page->isFinished(); }, 4000);
        });
        QVERIFY(page->readAll().contains("You are signed in."));
        recorder.run("sign out", "sign_out");
        recorder.run("start again", "google_signin");
        recorder.run("cancel", "google_cancel");
        VERIFY_GOLDEN(recorder, "sign_in_google");
    }

    void privacyChanges() {
        DaemonHarness harness;
        QVERIFY(startService(harness, true));
        Recorder recorder(harness);
        QVERIFY(recorder.open());
        recorder.run("read", "privacy_get");
        recorder.run("stop keeping data", "privacy_set_retention", {{"enabled", false}});
        recorder.run("schedule deletion", "privacy_schedule_deletion");
        recorder.run("cancel deletion", "privacy_cancel_deletion");
        recorder.run("enforce zero retention", "privacy_set_org_policy", {{"enforceZdr", true}});
        recorder.run("organisation privacy mode", "privacy_set_org_policy", {{"privacyMode", true}});
        recorder.run("no change named", "privacy_set_org_policy");
        VERIFY_GOLDEN(recorder, "privacy");
    }

    void styleChanges() {
        DaemonHarness harness;
        QVERIFY(startService(harness, true));
        Recorder recorder(harness);
        QVERIFY(recorder.open());
        recorder.run("before they load", "styles_set_romanize", {{"enabled", true}});
        recorder.run("read", "styles_get");
        recorder.run("romanize", "styles_set_romanize", {{"enabled", true}});
        recorder.run("card of a style", "styles_set_persona_card", {{"slug", "work"}, {"card", "casual"}});
        recorder.run("move an app", "styles_assign_app",
                     {{"bundleId", "firefox"}, {"personaSlug", "work"}, {"expectedPersonaSlug", "global"}});
        recorder.run("tone of an app", "styles_set_app_tone",
                     {{"bundleId", "slack"}, {"personaSlug", "work"}, {"card", "verbatim"}});
        recorder.run("reset an app", "styles_reset_app", {{"bundleId", "firefox"}});
        recorder.run("undo the reset", "styles_undo_app_reset", {{"bundleId", "firefox"}});
        recorder.run("use an app's style", "styles_apply_app_to_style", {{"bundleId", "slack"}});
        recorder.run("rules everywhere", "styles_save_rules",
                     {{"scope", "everywhere"}, {"baseRevision", 2},
                      {"rules", QJsonArray{QJsonObject{{"id", "e1"}, {"text", " Do not use emoji "}},
                                           QJsonObject{{"text", "Short sentences"}, {"suggestionId", "g1"}},
                                           QJsonObject{{"text", "  "}}}}});
        recorder.run("rules for an app", "styles_save_rules",
                     {{"scope", "app"}, {"scopeBundleId", "slack"}, {"scopePersonaSlug", "work"},
                      {"rules", QJsonArray{QJsonObject{{"text", "No greetings"}}}},
                      {"excludedRuleIds", QJsonArray{"e1", " "}}});
        recorder.run("rules with no style named", "styles_save_rules", {{"scope", "persona"}});
        VERIFY_GOLDEN(recorder, "styles");
    }

    void shortcutChanges() {
        DaemonHarness harness;
        QVERIFY(startService(harness, true));
        Recorder recorder(harness);
        QVERIFY(recorder.open());
        recorder.run("read", "shortcuts_list");
        recorder.run("add", "shortcuts_create",
                     {{"trigger", " my number "}, {"replacement", "000 111"}, {"description", " Phone "}});
        recorder.run("add without words", "shortcuts_create", {{"trigger", " "}, {"replacement", "x"}});
        recorder.run("edit", "shortcuts_update",
                     {{"id", "s1"}, {"trigger", "my address"}, {"replacement", "14 Demo Street"}, {"description", ""}});
        recorder.run("delete", "shortcuts_delete", {{"id", "s2"}});
        VERIFY_GOLDEN(recorder, "shortcuts");
    }

    void memoryChanges() {
        DaemonHarness harness;
        QVERIFY(startService(harness, true));
        Recorder recorder(harness);
        QVERIFY(recorder.open());
        const QJsonObject word{{"canonicalWords", " Sarvam "}, {"description", " The company "},
                               {"category", "technical_terms"}, {"heardForm", " serve em "}};
        recorder.run("add before it loads", "memory_create", word);
        recorder.run("read", "memory_get");
        recorder.run("add", "memory_create", word);
        recorder.run("edit", "memory_update",
                     {{"id", "m1"}, {"canonicalWords", "Kivi"}, {"description", "Dictation"}, {"category", "people"}});
        recorder.run("forget", "memory_delete", {{"id", "m1"}});
        recorder.run("add a wrong form", "memory_add_alias", {{"ownerId", "m1"}, {"heardForm", " kiwi "}});
        recorder.run("remove a wrong form", "memory_delete_alias", {{"id", "a1"}});
        recorder.run("stop learning", "memory_set_learning", {{"id", "m1"}, {"learningEnabled", false}});
        recorder.run("bring back", "memory_restore", {{"id", "t1"}});
        VERIFY_GOLDEN(recorder, "memory");
    }

    void usageRead() {
        DaemonHarness harness;
        QVERIFY(startService(harness, true));
        Recorder recorder(harness);
        QVERIFY(recorder.open());
        recorder.run("read", "usage_get");
        VERIFY_GOLDEN(recorder, "usage");
    }
};

QTEST_GUILESS_MAIN(AccountCommandTests)
#include "account_commands_tests.moc"
