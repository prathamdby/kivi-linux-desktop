// The window's view models against the service socket.

#include "window_fake.h"

#include <QClipboard>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QQmlEngine>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

using namespace window_test;

namespace {

QJsonObject sampleForest()
{
    return QJsonDocument::fromJson(R"({
      "scope_catalog":[{"id":"scope-all","scope_type":"everywhere","ancestor_scope_node_ids":[]}],
      "trees":[{"node":{"id":"m1","canonical_words":"Kivi","description":"The app","state":"active",
        "kind":"term","origin":"manual","learning_enabled":true,"created_at":"2020-05-01T09:00:00Z",
        "scopes":[{"scope_node_id":"scope-all","display_name":"Everywhere"}]},
        "aliases":[{"id":"a1","heard_form":"keevee","state":"active"}],"children":[]}],
      "dictionary_metadata":{"terms":[{"object_id":"m1","categories":["technical_terms"],"usage_count":3}]},
      "tombstones":[{"id":"t1","canonical_words":"Old Name","description":"Forgotten","reason":"user_forgot",
        "learning_enabled":true,"scopes":[],"created_at":"2020-04-01T09:00:00Z"}]
    })").object();
}

QJsonObject sampleSnapshot()
{
    return QJsonDocument::fromJson(R"({
      "romanize":false,
      "everywhere":{"rules_revision":2,"rules":[{"id":"e1","text":"Do not use emoji","applied":true}]},
      "personas":[
        {"slug":"global","display_name":"Other Apps","is_global":true,"sort_index":0,"active_card":"standard","rules_revision":1,"rules":[]},
        {"slug":"work","display_name":"Work","is_global":false,"sort_index":1,"active_card":"formal","rules_revision":1,"rules":[]}],
      "apps":[
        {"bundle_id":"firefox","name":"Firefox","persona_slug":"global","use_count":3,"placement":"assigned"},
        {"bundle_id":"slack","name":"Slack","persona_slug":"work","use_count":2,"placement":"assigned",
         "rules_revision":4,"rules":[{"id":"s1","text":"Keep it short"}],"excluded_rule_ids":["e1"]}]
    })").object();
}

} // namespace

class WindowModelTests : public QObject {
    Q_OBJECT

private slots:
    void serviceLinkMirrorsConnectionAndError() {
        Service service;
        QVERIFY(service.ready);
        kivi::ui::Models models(service.client);
        auto *link = models.serviceLink();
        QVERIFY(link->connected());
        QVERIFY(!link->serviceFailed());
        QVERIFY(!link->outdated());

        service.publish(QStringLiteral("state"),
                        QJsonObject{{QStringLiteral("error"), QStringLiteral("raw server text")}});
        QTRY_COMPARE(link->error(), QStringLiteral("raw server text"));

        QTemporaryDir dir;
        QVERIFY(QDir().mkpath(dir.path()));
        QFile language(dir.path() + "/language");
        QVERIFY(language.open(QIODevice::WriteOnly));
        language.write("da\n");
        language.close();
        Translator translator(dir.path() + "/language");
        QCoreApplication::installTranslator(&translator);

        service.publish(QStringLiteral("state"),
                        QJsonObject{{QStringLiteral("error"), QStringLiteral("Sign in with your Sarvam account first.")},
                                    {QStringLiteral("errorSource"), QStringLiteral("Sign in with your Sarvam account first.")},
                                    {QStringLiteral("errorArgs"), QJsonArray()}});
        QTRY_COMPARE(link->error(), QStringLiteral("Log først ind med din Sarvam-konto."));

        service.publish(QStringLiteral("state"),
                        QJsonObject{{QStringLiteral("error"), QStringLiteral("Failed: boom")},
                                    {QStringLiteral("errorSource"), QStringLiteral("Failed: %1")},
                                    {QStringLiteral("errorArgs"), QJsonArray{QStringLiteral("boom")}}});
        QTRY_COMPARE(link->error(), QStringLiteral("Fejlede: boom"));

        service.handler = [&](const QString &command, const QJsonObject &, Reply reply) {
            if (command == QLatin1String("clear_error"))
                service.publish(QStringLiteral("state"), QJsonObject{{QStringLiteral("error"), QString()}});
            return replyOk(reply);
        };
        link->clearError();
        QTRY_COMPARE(link->error(), QString());
        QTRY_COMPARE(service.count(QStringLiteral("clear_error")), 1);
        QCoreApplication::removeTranslator(&translator);

        QSignalSpy changed(link, &kivi::ui::ServiceLink::changed);
        service.client.keepServiceRunning([] { return false; }, 200);
        service.closeServer();
        QTRY_VERIFY_WITH_TIMEOUT(!link->connected(), 2000);
        QTRY_VERIFY_WITH_TIMEOUT(link->serviceFailed(), 2000);
        QVERIFY(service.listenNewer());
        QTRY_VERIFY_WITH_TIMEOUT(link->outdated(), 2000);
        QVERIFY(changed.count() >= 3);
    }

    void accountModelCommandsAndState() {
        Service service;
        QVERIFY(service.ready);
        kivi::ui::Models models(service.client);
        auto *account = models.accountModel();
        auto *link = models.serviceLink();

        service.publish(QStringLiteral("state"), state(true));
        QTRY_VERIFY(account->signedIn());
        QCOMPARE(account->email(), QStringLiteral("demo@example.com"));
        QCOMPARE(account->name(), QStringLiteral("Demo User"));
        QVERIFY(!account->busy());

        account->signInWithPassword(QStringLiteral("a@b.c"), QStringLiteral("pw"));
        account->requestOtp(QStringLiteral("a@b.c"));
        account->submitOtp(QStringLiteral("123456"));
        account->signInWithGoogle();
        account->cancelGoogleSignIn();
        account->signOut();
        QTRY_COMPARE(service.requests.size(), 6);
        QCOMPARE(service.requests.at(0).command, QStringLiteral("login_password"));
        QCOMPARE(service.requests.at(0).params.value(QStringLiteral("email")).toString(), QStringLiteral("a@b.c"));
        QCOMPARE(service.requests.at(0).params.value(QStringLiteral("password")).toString(), QStringLiteral("pw"));
        QCOMPARE(service.requests.at(1).command, QStringLiteral("otp_request"));
        QCOMPARE(service.requests.at(1).params.value(QStringLiteral("email")).toString(), QStringLiteral("a@b.c"));
        QCOMPARE(service.requests.at(2).command, QStringLiteral("otp_verify"));
        QCOMPARE(service.requests.at(2).params.value(QStringLiteral("code")).toString(), QStringLiteral("123456"));
        QCOMPARE(service.requests.at(3).command, QStringLiteral("google_signin"));
        QCOMPARE(service.requests.at(4).command, QStringLiteral("google_cancel"));
        QCOMPARE(service.requests.at(5).command, QStringLiteral("sign_out"));

        service.handler = [&](const QString &command, const QJsonObject &, Reply reply) {
            if (command == QLatin1String("sign_out"))
                return replyOk(reply, state(false));
            return replyOk(reply);
        };
        account->signOut();
        QTRY_VERIFY(!account->signedIn());

        service.handler = [&](const QString &, const QJsonObject &, Reply reply) {
            return replyFail(reply, QStringLiteral("Bad password"));
        };
        account->signInWithPassword(QStringLiteral("a@b.c"), QStringLiteral("wrong"));
        QTRY_COMPARE(link->error(), QStringLiteral("Bad password"));

        service.publish(QStringLiteral("state"),
                        QJsonObject{{QStringLiteral("signedIn"), false},
                                    {QStringLiteral("otpSent"), true},
                                    {QStringLiteral("pendingEmail"), QStringLiteral("a@b.c")},
                                    {QStringLiteral("busy"), true},
                                    {QStringLiteral("oauthPending"), true}});
        QTRY_VERIFY(account->otpSent());
        QCOMPARE(account->pendingEmail(), QStringLiteral("a@b.c"));
        QVERIFY(account->busy());
        QVERIFY(account->oauthPending());
    }

    void recordModelStateAndCommands() {
        Service service;
        QVERIFY(service.ready);
        kivi::ui::Models models(service.client);
        auto *record = models.recordModel();
        auto *link = models.serviceLink();

        QCOMPARE(record->phase(), QStringLiteral("idle"));
        QSignalSpy levelSpy(record, &kivi::ui::RecordModel::micLevelChanged);
        service.publish(QStringLiteral("state"),
                        QJsonObject{{QStringLiteral("phase"), QStringLiteral("listening")},
                                    {QStringLiteral("partial"), QStringLiteral("hello")},
                                    {QStringLiteral("lastText"), QStringLiteral("done")},
                                    {QStringLiteral("lastRaw"), QStringLiteral("raw")},
                                    {QStringLiteral("outputWarning"), QStringLiteral("warn")},
                                    {QStringLiteral("lastTakeStatus"), QStringLiteral("failed")},
                                    {QStringLiteral("lastTakeRetryable"), true},
                                    {QStringLiteral("lastTakeId"), QStringLiteral("t1")},
                                    {QStringLiteral("retrying"), true}});
        QTRY_COMPARE(record->phase(), QStringLiteral("listening"));
        QCOMPARE(record->partialText(), QStringLiteral("hello"));
        QCOMPARE(record->lastText(), QStringLiteral("done"));
        QCOMPARE(record->lastRaw(), QStringLiteral("raw"));
        QCOMPARE(record->outputWarning(), QStringLiteral("warn"));
        QCOMPARE(record->lastTakeStatus(), QStringLiteral("failed"));
        QVERIFY(record->lastTakeRetryable());
        QCOMPARE(record->lastTakeId(), QStringLiteral("t1"));
        QVERIFY(record->retrying());

        service.publish(QStringLiteral("level"), QJsonObject{{QStringLiteral("level"), 0.75}});
        QTRY_COMPARE(record->micLevel(), 0.75);
        QTRY_VERIFY(levelSpy.count() >= 1);
        service.publish(QStringLiteral("level"), QJsonObject{{QStringLiteral("level"), 4.0}});
        QTRY_COMPARE(record->micLevel(), 1.0);
        service.publish(QStringLiteral("level"), QJsonObject{{QStringLiteral("level"), -1.0}});
        QTRY_COMPARE(record->micLevel(), 0.0);

        record->startDictation();
        record->stopDictation();
        record->cancelDictation();
        QTRY_COMPARE(service.requests.size(), 3);
        QCOMPARE(service.requests.at(0).command, QStringLiteral("start"));
        QCOMPARE(service.requests.at(1).command, QStringLiteral("stop"));
        QCOMPARE(service.requests.at(2).command, QStringLiteral("cancel"));

        service.publish(QStringLiteral("level"), QJsonObject{{QStringLiteral("level"), 0.5}});
        QTRY_COMPARE(record->micLevel(), 0.5);
        service.publish(QStringLiteral("state"), QJsonObject{{QStringLiteral("phase"), QStringLiteral("idle")}});
        QTRY_COMPARE(record->phase(), QStringLiteral("idle"));
        QCOMPARE(record->micLevel(), 0.0);

        service.handler = [&](const QString &, const QJsonObject &, Reply reply) {
            return replyFail(reply, QStringLiteral("finish dictating first"));
        };
        record->startDictation();
        QTRY_COMPARE(link->error(), QStringLiteral("finish dictating first"));
    }

    void settingsModelStateAndSingleKeyUpdates() {
        Service service;
        QVERIFY(service.ready);
        kivi::ui::Models models(service.client);
        auto *settings = models.settingsModel();
        auto *link = models.serviceLink();

        service.publish(QStringLiteral("state"),
                        QJsonObject{{QStringLiteral("settings"),
                                     QJsonObject{{QStringLiteral("languageHint"), QStringLiteral("hi-IN")},
                                                 {QStringLiteral("appearance"), QStringLiteral("light")},
                                                 {QStringLiteral("incognito"), true},
                                                 {QStringLiteral("idleTimeoutSecs"), 10},
                                                 {QStringLiteral("pillVisibility"), QStringLiteral("auto")},
                                                 {QStringLiteral("pillPosition"), QStringLiteral("top")},
                                                 {QStringLiteral("pillScale"), 9.0},
                                                 {QStringLiteral("sounds"), false},
                                                 {QStringLiteral("autoPaste"), false},
                                                 {QStringLiteral("voiceSendEnabled"), true},
                                                 {QStringLiteral("voiceSendTrigger"), QStringLiteral("Send now!")},
                                                 {QStringLiteral("voiceSendAutoStop"), false},
                                                 {QStringLiteral("voiceSendPressEnter"), false},
                                                 {QStringLiteral("voiceSendAllowTerminals"), true},
                                                 {QStringLiteral("voiceSendAllowUnverifiedFocus"), true},
                                                 {QStringLiteral("screenContext"), true},
                                                 {QStringLiteral("clipboardHistory"), true},
                                                 {QStringLiteral("retainFailedTakeAudio"), false},
                                                 {QStringLiteral("audioWhenDictating"), QStringLiteral("??")},
                                                 {QStringLiteral("inputDevice"), QStringLiteral("mic-1")}}}});
        QTRY_COMPARE(settings->languageHint(), QStringLiteral("hi-IN"));
        QCOMPARE(settings->appearance(), QStringLiteral("light"));
        QVERIFY(settings->incognito());
        QCOMPARE(settings->idleTimeoutSecs(), 30);
        QCOMPARE(settings->pillVisibility(), QStringLiteral("auto"));
        QCOMPARE(settings->pillPosition(), QStringLiteral("top"));
        QCOMPARE(settings->pillScale(), 1.6);
        QCOMPARE(settings->sounds(), false);
        QCOMPARE(settings->autoPaste(), false);
        QVERIFY(settings->voiceSendEnabled());
        QCOMPARE(settings->voiceSendTrigger(), QStringLiteral("Send now!"));
        QVERIFY(!settings->voiceSendAutoStop());
        QVERIFY(!settings->voiceSendPressEnter());
        QVERIFY(settings->voiceSendAllowTerminals());
        QVERIFY(settings->voiceSendAllowUnverifiedFocus());
        QVERIFY(settings->screenContext());
        QVERIFY(settings->clipboardHistory());
        QVERIFY(!settings->retainFailedTakeAudio());
        QCOMPARE(settings->audioWhenDictating(), QStringLiteral("keepPlaying"));
        QCOMPARE(settings->inputDevice(), QStringLiteral("mic-1"));

        service.publish(QStringLiteral("state"), QJsonObject{{QStringLiteral("settings"), defaultSettings()}});
        QTRY_COMPARE(settings->appearance(), QStringLiteral("system"));
        service.requests.clear();

        const auto waitSetting = [&](const QString &key, const QJsonValue &value) {
            return QTest::qWaitFor([&] {
                const QJsonObject sent = service.lastParams(QStringLiteral("settings_set"))
                                             .value(QStringLiteral("settings"))
                                             .toObject();
                return sent.keys() == QStringList{key} && sent.value(key) == value;
            }, 2000);
        };

        settings->setAutoPaste(false);
        QVERIFY(waitSetting(QStringLiteral("autoPaste"), false));

        settings->setAppearance(QStringLiteral(" LIGHT "));
        QCOMPARE(settings->appearance(), QStringLiteral("light"));
        QVERIFY(waitSetting(QStringLiteral("appearance"), QStringLiteral("light")));
        settings->setAppearance(QStringLiteral("weird"));
        QCOMPARE(settings->appearance(), QStringLiteral("system"));
        QVERIFY(waitSetting(QStringLiteral("appearance"), QStringLiteral("system")));

        settings->setVoiceSendTrigger(QStringLiteral("Send now!"));
        QCOMPARE(settings->voiceSendTrigger(), QStringLiteral("Send now"));
        QVERIFY(waitSetting(QStringLiteral("voiceSendTrigger"), QStringLiteral("Send now")));
        const int beforeInvalid = service.requests.size();
        settings->setVoiceSendTrigger(QStringLiteral("!!!"));
        QCOMPARE(settings->voiceSendTrigger(), QStringLiteral("Send now"));
        QTest::qWait(50);
        QCOMPARE(service.requests.size(), beforeInvalid);

        settings->setIdleTimeoutSecs(10);
        QCOMPARE(settings->idleTimeoutSecs(), 30);
        QVERIFY(waitSetting(QStringLiteral("idleTimeoutSecs"), 30));
        settings->setIdleTimeoutSecs(5000);
        QCOMPARE(settings->idleTimeoutSecs(), 1800);
        QVERIFY(waitSetting(QStringLiteral("idleTimeoutSecs"), 1800));
        settings->setPillVisibility(QStringLiteral("hide"));
        QCOMPARE(settings->pillVisibility(), QStringLiteral("hide"));
        QVERIFY(waitSetting(QStringLiteral("pillVisibility"), QStringLiteral("hide")));
        settings->setPillVisibility(QStringLiteral("weird"));
        QCOMPARE(settings->pillVisibility(), QStringLiteral("show"));
        QVERIFY(waitSetting(QStringLiteral("pillVisibility"), QStringLiteral("show")));
        settings->setPillPosition(QStringLiteral("TOP"));
        QCOMPARE(settings->pillPosition(), QStringLiteral("top"));
        QVERIFY(waitSetting(QStringLiteral("pillPosition"), QStringLiteral("top")));
        settings->setPillPosition(QStringLiteral("middle"));
        QCOMPARE(settings->pillPosition(), QStringLiteral("bottom"));
        QVERIFY(waitSetting(QStringLiteral("pillPosition"), QStringLiteral("bottom")));
        settings->setPillScale(1.234);
        QCOMPARE(settings->pillScale(), 1.23);
        QVERIFY(waitSetting(QStringLiteral("pillScale"), 1.23));
        settings->setPillScale(0.1);
        QCOMPARE(settings->pillScale(), 0.8);
        QVERIFY(waitSetting(QStringLiteral("pillScale"), 0.8));
        settings->setAudioWhenDictating(QStringLiteral("lower"));
        QCOMPARE(settings->audioWhenDictating(), QStringLiteral("lower"));
        QVERIFY(waitSetting(QStringLiteral("audioWhenDictating"), QStringLiteral("lower")));
        settings->setAudioWhenDictating(QStringLiteral("??"));
        QCOMPARE(settings->audioWhenDictating(), QStringLiteral("keepPlaying"));
        QVERIFY(waitSetting(QStringLiteral("audioWhenDictating"), QStringLiteral("keepPlaying")));
        settings->setInputDevice(QStringLiteral("  mic-2  "));
        QCOMPARE(settings->inputDevice(), QStringLiteral("mic-2"));
        QVERIFY(waitSetting(QStringLiteral("inputDevice"), QStringLiteral("mic-2")));
        settings->setIncognito(true);
        settings->setClipboardHistory(true);
        settings->setScreenContext(true);
        settings->setRetainFailedTakeAudio(false);
        settings->setSounds(false);
        settings->setLanguageHint(QStringLiteral("ta-IN"));
        settings->setStylePreset(QStringLiteral("formal"));
        settings->setVoiceSendEnabled(true);
        settings->setVoiceSendAutoStop(false);
        settings->setVoiceSendPressEnter(false);
        settings->setVoiceSendAllowTerminals(true);
        settings->setVoiceSendAllowUnverifiedFocus(true);
        QTRY_COMPARE(service.count(QStringLiteral("settings_set")), 27);

        service.handler = [&](const QString &command, const QJsonObject &, Reply reply) {
            if (command == QLatin1String("settings_set"))
                return replyOk(reply, stateWithSettings({{QStringLiteral("sounds"), true},
                                                          {QStringLiteral("languageHint"), QStringLiteral("reply")}}));
            return replyOk(reply);
        };
        settings->setSounds(true);
        QTRY_COMPARE(settings->languageHint(), QStringLiteral("reply"));
        QVERIFY(settings->sounds());
        QVERIFY(!settings->incognito());

        service.closeServer();
        QTRY_VERIFY_WITH_TIMEOUT(!service.client.connected(), 2000);
        settings->setIncognito(true);
        QVERIFY(settings->incognito());
        QTRY_COMPARE(link->error(), QStringLiteral("Kivi is not running."));
    }

    void historyModelListSearchMutations() {
        Service service;
        QVERIFY(service.ready);
        kivi::ui::Models models(service.client);
        auto *history = models.historyModel();
        auto *link = models.serviceLink();

        service.publish(QStringLiteral("history"),
                        QJsonObject{{QStringLiteral("items"),
                                     QJsonArray{QJsonObject{{QStringLiteral("id"), QStringLiteral("t1")},
                                                            {QStringLiteral("formatted_text"), QStringLiteral("hi")}}}}});
        QTRY_COMPARE(history->items().size(), 1);

        history->refresh();
        QTRY_COMPARE(service.count(QStringLiteral("history_list")), 1);
        QCOMPARE(service.lastParams(QStringLiteral("history_list")).value(QStringLiteral("limit")).toInt(), 200);
        QVERIFY(!service.lastParams(QStringLiteral("history_list")).contains(QStringLiteral("query")));

        service.handler = [&](const QString &command, const QJsonObject &params, Reply reply) {
            if (command != QLatin1String("history_list"))
                return replyOk(reply);
            return replyOk(reply, QJsonObject{
                                      {QStringLiteral("items"),
                                       QJsonArray{QJsonObject{{QStringLiteral("id"), QStringLiteral("match")},
                                                              {QStringLiteral("formatted_text"),
                                                               params.value(QStringLiteral("query")).toString()}}}}});
        };
        history->search(QStringLiteral("  foo  "));
        QTRY_COMPARE(service.count(QStringLiteral("history_list")), 2);
        QCOMPARE(service.lastParams(QStringLiteral("history_list")).value(QStringLiteral("query")).toString(),
                 QStringLiteral("foo"));
        QTRY_VERIFY(!history->items().isEmpty()
                    && history->items().first().toMap().value(QStringLiteral("id")).toString() == QLatin1String("match"));

        const int beforeDelete = service.requests.size();
        history->deleteTake(QStringLiteral("t1"));
        QTRY_COMPARE(service.requests.size(), beforeDelete + 2);
        QCOMPARE(service.requests.at(beforeDelete).command, QStringLiteral("history_delete"));
        QCOMPARE(service.requests.at(beforeDelete).params.value(QStringLiteral("takeId")).toString(),
                 QStringLiteral("t1"));
        QCOMPARE(service.requests.at(beforeDelete + 1).command, QStringLiteral("history_list"));
        QCOMPARE(service.requests.at(beforeDelete + 1).params.value(QStringLiteral("query")).toString(),
                 QStringLiteral("foo"));

        const int beforeClear = service.requests.size();
        history->clear();
        QTRY_COMPARE(service.requests.size(), beforeClear + 2);
        QCOMPARE(service.requests.at(beforeClear).command, QStringLiteral("history_clear"));
        QCOMPARE(service.requests.at(beforeClear + 1).command, QStringLiteral("history_list"));

        history->search(QString());
        QTRY_VERIFY(!service.lastParams(QStringLiteral("history_list")).contains(QStringLiteral("query")));
        const int beforeRetry = service.requests.size();
        history->retry(QStringLiteral("t2"));
        QTRY_COMPARE(service.requests.size(), beforeRetry + 1);
        QCOMPARE(service.requests.at(beforeRetry).command, QStringLiteral("take_retry"));
        QCOMPARE(service.requests.at(beforeRetry).params.value(QStringLiteral("takeId")).toString(),
                 QStringLiteral("t2"));
        history->retry(QString());
        QTest::qWait(50);
        QCOMPARE(service.requests.size(), beforeRetry + 1);
        history->retryAll();
        QTRY_COMPARE(service.count(QStringLiteral("take_retry_all")), 1);

        service.handler = [&](const QString &, const QJsonObject &, Reply reply) {
            return replyFail(reply, QStringLiteral("Another recording or retry is already running."));
        };
        history->retryAll();
        QTRY_COMPARE(link->error(), QStringLiteral("Another recording or retry is already running."));
    }

    void historySearchStaysFilteredWhenHistoryChanges() {
        Service service;
        QVERIFY(service.ready);
        kivi::ui::Models models(service.client);
        auto *history = models.historyModel();
        const auto row = [](const QString &id) {
            return QJsonObject{{QStringLiteral("items"),
                                QJsonArray{QJsonObject{{QStringLiteral("id"), id}}}}};
        };
        service.handler = [&](const QString &, const QJsonObject &, Reply reply) {
            return replyOk(reply, row(QStringLiteral("match")));
        };
        const auto shown = [&] {
            return history->items().isEmpty()
                       ? QString()
                       : history->items().first().toMap().value(QStringLiteral("id")).toString();
        };
        history->search(QStringLiteral("mango"));
        QTRY_COMPARE(shown(), QStringLiteral("match"));

        QSignalSpy arrived(&service.client, &kivi::ipc::Client::event);
        QSignalSpy changed(history, &kivi::ui::HistoryModel::changed);
        service.publish(QStringLiteral("history"), row(QStringLiteral("newest")));
        QTRY_COMPARE(arrived.count(), 1);
        QTRY_COMPARE(service.count(QStringLiteral("history_list")), 2);
        QCOMPARE(service.lastParams(QStringLiteral("history_list")).value(QStringLiteral("query")).toString(),
                 QStringLiteral("mango"));
        QTRY_COMPARE(changed.count(), 1);
        QCOMPARE(shown(), QStringLiteral("match"));

        service.publish(QStringLiteral("state"), state(true));
        QTRY_COMPARE(arrived.count(), 2);
        service.handler = [&](const QString &, const QJsonObject &, Reply reply) {
            return replyOk(reply, QJsonObject{{QStringLiteral("items"), QJsonArray{}}});
        };
        service.publish(QStringLiteral("history"), row(QStringLiteral("signed-out")));
        service.publish(QStringLiteral("state"), state(false));
        QTRY_COMPARE(shown(), QString());
    }

    void refusedSaveStaysBusyWhileTheServiceReloads() {
        Service service;
        QVERIFY(service.ready);
        kivi::ui::Models models(service.client);
        auto *styles = models.stylesModel();
        const auto event = [](bool loading, const QString &error) {
            return QJsonObject{{QStringLiteral("snapshot"), sampleSnapshot()},
                               {QStringLiteral("loaded"), true},
                               {QStringLiteral("loading"), loading},
                               {QStringLiteral("error"), error}};
        };
        service.publish(QStringLiteral("state"), state(true));
        service.publish(QStringLiteral("styles"), event(false, QString()));
        QTRY_VERIFY(styles->loaded() && models.accountModel()->signedIn());

        service.handler = [&](const QString &, const QJsonObject &, Reply reply) {
            service.publish(QStringLiteral("styles"), event(true, QStringLiteral("rules changed")));
            return replyFail(reply, QStringLiteral("rules changed"));
        };
        styles->addRule(QStringLiteral("Be brief"));
        QTRY_COMPARE(service.count(QStringLiteral("styles_save_rules")), 1);
        QTest::qWait(100);
        QCOMPARE(styles->error(), QStringLiteral("rules changed"));
        QVERIFY(styles->loading());

        service.publish(QStringLiteral("styles"), event(false, QString()));
        QTRY_VERIFY(!styles->loading());
    }

    void shortcutsModelListAndForms() {
        Service service;
        QVERIFY(service.ready);
        kivi::ui::Models models(service.client);
        auto *shortcuts = models.shortcutsModel();
        auto *link = models.serviceLink();

        shortcuts->refresh();
        QTest::qWait(50);
        QVERIFY(service.requests.isEmpty());
        QVERIFY(shortcuts->items().isEmpty());

        service.publish(QStringLiteral("state"), state(true));
        QTRY_VERIFY(models.accountModel()->signedIn());
        service.requests.clear();
        shortcuts->refresh();
        QTRY_COMPARE(service.count(QStringLiteral("shortcuts_list")), 1);
        QCOMPARE(service.lastParams(QStringLiteral("shortcuts_list")).value(QStringLiteral("limit")).toInt(), 100);
        QVERIFY(shortcuts->loading());

        service.publish(QStringLiteral("shortcuts"),
                        QJsonObject{{QStringLiteral("shortcuts"),
                                     QJsonArray{QJsonObject{{QStringLiteral("id"), QStringLiteral("s1")},
                                                            {QStringLiteral("trigger"), QStringLiteral("hello")}}}},
                                    {QStringLiteral("activeCount"), 1},
                                    {QStringLiteral("activeLimit"), 20},
                                    {QStringLiteral("loading"), false},
                                    {QStringLiteral("error"), QString()}});
        QTRY_VERIFY(!shortcuts->loading());
        QCOMPARE(shortcuts->items().size(), 1);
        QCOMPARE(shortcuts->activeCount(), 1);
        QCOMPARE(shortcuts->activeLimit(), 20);

        QSignalSpy finished(shortcuts, &kivi::ui::ShortcutsModel::requestFinished);
        const int first = shortcuts->createShortcut(QStringLiteral("say"), QStringLiteral("text"),
                                                   QStringLiteral("note"));
        QTRY_COMPARE(service.count(QStringLiteral("shortcuts_create")), 1);
        QCOMPARE(service.lastParams(QStringLiteral("shortcuts_create")).value(QStringLiteral("trigger")).toString(),
                 QStringLiteral("say"));
        QCOMPARE(service.lastParams(QStringLiteral("shortcuts_create")).value(QStringLiteral("replacement")).toString(),
                 QStringLiteral("text"));
        QCOMPARE(service.lastParams(QStringLiteral("shortcuts_create")).value(QStringLiteral("description")).toString(),
                 QStringLiteral("note"));
        QTRY_COMPARE(finished.count(), 1);
        QCOMPARE(finished.at(0).at(0).toInt(), first);
        QCOMPARE(finished.at(0).at(1).toBool(), true);

        service.handler = [&](const QString &command, const QJsonObject &, Reply reply) {
            if (command == QLatin1String("shortcuts_update")) {
                service.hold(std::move(reply));
                return true;
            }
            return replyOk(reply);
        };
        const int second = shortcuts->updateShortcut(QStringLiteral("item-1"), QStringLiteral("my sign off"),
                                                    QStringLiteral("Regards"), QString());
        const int third = shortcuts->updateShortcut(QStringLiteral("item-1"), QStringLiteral("my sign off"),
                                                   QStringLiteral("Regards"), QString());
        QVERIFY(second != third);
        QVERIFY(shortcuts->loading());
        QTRY_COMPARE(service.count(QStringLiteral("shortcuts_update")), 2);
        QCOMPARE(service.lastParams(QStringLiteral("shortcuts_update")).value(QStringLiteral("itemId")).toString(),
                 QStringLiteral("item-1"));
        QTRY_COMPARE(service.held.size(), 2);
        service.releaseAll();
        QTRY_COMPARE(finished.count(), 3);
        QCOMPARE(finished.at(1).at(1).toBool(), true);
        QCOMPARE(finished.at(2).at(1).toBool(), true);

        service.handler = [&](const QString &, const QJsonObject &, Reply reply) {
            return replyFail(reply, QStringLiteral("trigger too long"));
        };
        shortcuts->updateShortcut(QStringLiteral("item-1"), QString(121, QLatin1Char('a')), QStringLiteral("x"),
                                  QString());
        QTRY_VERIFY(!shortcuts->loading());
        QCOMPARE(shortcuts->error(), QStringLiteral("trigger too long"));
        QVERIFY(link->error().isEmpty());

        shortcuts->deleteShortcut(QStringLiteral("item-1"));
        QTRY_COMPARE(service.count(QStringLiteral("shortcuts_delete")), 1);
        QCOMPARE(service.lastParams(QStringLiteral("shortcuts_delete")).value(QStringLiteral("itemId")).toString(),
                 QStringLiteral("item-1"));
        QTRY_VERIFY(!shortcuts->loading());
        QCOMPARE(shortcuts->error(), QStringLiteral("trigger too long"));

        service.closeServer();
        QTRY_VERIFY_WITH_TIMEOUT(!service.client.connected(), 2000);
        service.requests.clear();
        QCOMPARE(shortcuts->createShortcut(QStringLiteral("a"), QStringLiteral("b"), QString()), -1);
        QTest::qWait(50);
        QVERIFY(service.requests.isEmpty());
        QCOMPARE(shortcuts->error(), QStringLiteral("Kivi is not running."));
    }

    void dictionaryAndMemoryModels() {
        Service service;
        QVERIFY(service.ready);
        kivi::ui::Models models(service.client);
        auto *dictionary = models.dictionaryModel();
        auto *memory = models.memoryModel();
        auto *link = models.serviceLink();

        dictionary->refresh();
        QTest::qWait(50);
        QVERIFY(service.requests.isEmpty());
        QVERIFY(dictionary->terms().isEmpty());
        service.publish(QStringLiteral("state"), state(true));
        service.publish(QStringLiteral("memory"),
                        QJsonObject{{QStringLiteral("forest"), sampleForest()},
                                    {QStringLiteral("loaded"), true},
                                    {QStringLiteral("loading"), false},
                                    {QStringLiteral("error"), QString()}});
        QTRY_COMPARE(dictionary->terms().size(), 1);
        QVERIFY(dictionary->loaded());
        QVERIFY(!dictionary->loading());
        QCOMPARE(dictionary->terms().first().toMap().value(QStringLiteral("canonicalWords")).toString(),
                 QStringLiteral("Kivi"));
        QCOMPARE(memory->items().size(), 1);
        QCOMPARE(memory->tombstones().size(), 1);
        QCOMPARE(memory->tombstones().first().toMap().value(QStringLiteral("canonicalWords")).toString(),
                 QStringLiteral("Old Name"));

        service.requests.clear();
        dictionary->refresh();
        memory->refresh();
        QTRY_COMPARE(service.count(QStringLiteral("memory_get")), 2);

        QSignalSpy finished(dictionary, &kivi::ui::DictionaryModel::requestFinished);
        const int ticket = dictionary->createTerm(QStringLiteral("Quorvyn"), QStringLiteral("name"),
                                                  QStringLiteral("people"), QStringLiteral("Corvin"));
        QTRY_COMPARE(service.count(QStringLiteral("memory_create")), 1);
        QCOMPARE(service.lastParams(QStringLiteral("memory_create")).value(QStringLiteral("canonicalWords")).toString(),
                 QStringLiteral("Quorvyn"));
        QCOMPARE(service.lastParams(QStringLiteral("memory_create")).value(QStringLiteral("heardForm")).toString(),
                 QStringLiteral("Corvin"));
        QTRY_COMPARE(finished.count(), 1);
        QCOMPARE(finished.at(0).at(0).toInt(), ticket);
        QCOMPARE(finished.at(0).at(1).toBool(), true);

        dictionary->updateTerm(QStringLiteral("m1"), QStringLiteral("Kivi"), QStringLiteral("App"),
                               QStringLiteral("other"));
        QTRY_COMPARE(service.count(QStringLiteral("memory_update")), 1);
        QCOMPARE(service.lastParams(QStringLiteral("memory_update")).value(QStringLiteral("itemId")).toString(),
                 QStringLiteral("m1"));
        QTRY_COMPARE(finished.count(), 2);
        dictionary->deleteTerm(QStringLiteral("m1"));
        QTRY_COMPARE(service.count(QStringLiteral("memory_delete")), 1);
        QCOMPARE(service.lastParams(QStringLiteral("memory_delete")).value(QStringLiteral("itemId")).toString(),
                 QStringLiteral("m1"));
        dictionary->addAlias(QStringLiteral("m1"), QStringLiteral("keevee"));
        QTRY_COMPARE(service.count(QStringLiteral("memory_add_alias")), 1);
        QCOMPARE(service.lastParams(QStringLiteral("memory_add_alias")).value(QStringLiteral("ownerId")).toString(),
                 QStringLiteral("m1"));
        QCOMPARE(service.lastParams(QStringLiteral("memory_add_alias")).value(QStringLiteral("heardForm")).toString(),
                 QStringLiteral("keevee"));
        QTRY_VERIFY(finished.count() >= 3);
        dictionary->removeAlias(QStringLiteral("a1"));
        QTRY_COMPARE(service.count(QStringLiteral("memory_delete_alias")), 1);
        QCOMPARE(service.lastParams(QStringLiteral("memory_delete_alias")).value(QStringLiteral("itemId")).toString(),
                 QStringLiteral("a1"));

        memory->setLearning(QStringLiteral("m1"), false);
        QTRY_COMPARE(service.count(QStringLiteral("memory_set_learning")), 1);
        QCOMPARE(service.lastParams(QStringLiteral("memory_set_learning")).value(QStringLiteral("itemId")).toString(),
                 QStringLiteral("m1"));
        QCOMPARE(service.lastParams(QStringLiteral("memory_set_learning")).value(QStringLiteral("learningEnabled")).toBool(),
                 false);
        memory->restore(QStringLiteral("t1"));
        QTRY_COMPARE(service.count(QStringLiteral("memory_restore")), 1);
        QCOMPARE(service.lastParams(QStringLiteral("memory_restore")).value(QStringLiteral("itemId")).toString(),
                 QStringLiteral("t1"));
        memory->forget(QStringLiteral("m1"));
        QTRY_COMPARE(service.count(QStringLiteral("memory_delete")), 2);
        QCOMPARE(service.lastParams(QStringLiteral("memory_delete")).value(QStringLiteral("itemId")).toString(),
                 QStringLiteral("m1"));

        service.handler = [&](const QString &, const QJsonObject &, Reply reply) {
            return replyFail(reply, QStringLiteral("Add a word or name first."));
        };
        dictionary->updateTerm(QStringLiteral("m1"), QString(), QString(), QStringLiteral("other"));
        QTRY_COMPARE(dictionary->error(), QStringLiteral("Add a word or name first."));
        QVERIFY(link->error().isEmpty());

        service.publish(QStringLiteral("state"), state(false));
        QTRY_VERIFY(!models.accountModel()->signedIn());
        dictionary->refresh();
        QVERIFY(dictionary->terms().isEmpty());
        QVERIFY(!dictionary->loaded());
        memory->refresh();
        QVERIFY(memory->items().isEmpty());
        QVERIFY(memory->tombstones().isEmpty());
    }

    void stylesModelSnapshotAndRules() {
        Service service;
        QVERIFY(service.ready);
        kivi::ui::Models models(service.client);
        auto *styles = models.stylesModel();
        auto *link = models.serviceLink();

        styles->refresh();
        QTest::qWait(50);
        QVERIFY(service.requests.isEmpty());
        QVERIFY(!styles->loaded());
        service.publish(QStringLiteral("state"), state(true));
        service.publish(QStringLiteral("styles"),
                        QJsonObject{{QStringLiteral("snapshot"), sampleSnapshot()},
                                    {QStringLiteral("loaded"), true},
                                    {QStringLiteral("loading"), false},
                                    {QStringLiteral("error"), QString()},
                                    {QStringLiteral("undoResetBundleId"), QStringLiteral("firefox")},
                                    {QStringLiteral("undoResetAvailable"), true}});
        QTRY_VERIFY(styles->loaded());
        QVERIFY(!styles->romanize());
        QCOMPARE(styles->personas().size(), 2);
        QCOMPARE(styles->apps().size(), 2);
        QCOMPARE(styles->everywhereRules().size(), 1);
        QCOMPARE(styles->everywhereRulesRevision(), 2);
        QCOMPARE(styles->undoResetBundleId(), QStringLiteral("firefox"));
        QVERIFY(styles->undoResetAvailable());

        service.requests.clear();
        styles->refresh();
        QTRY_COMPARE(service.count(QStringLiteral("styles_get")), 1);
        QVERIFY(styles->loading());

        styles->setRomanize(false);
        QTRY_COMPARE(service.count(QStringLiteral("styles_set_romanize")), 1);
        QCOMPARE(service.lastParams(QStringLiteral("styles_set_romanize")).value(QStringLiteral("enabled")).toBool(),
                 false);
        styles->setPersonaCard(QStringLiteral("work"), QStringLiteral("formal"));
        QTRY_COMPARE(service.count(QStringLiteral("styles_set_persona_card")), 1);
        QCOMPARE(service.lastParams(QStringLiteral("styles_set_persona_card")).value(QStringLiteral("slug")).toString(),
                 QStringLiteral("work"));
        QCOMPARE(service.lastParams(QStringLiteral("styles_set_persona_card")).value(QStringLiteral("card")).toString(),
                 QStringLiteral("formal"));
        styles->assignApp(QStringLiteral("slack"), QStringLiteral("work"), QStringLiteral("global"));
        QTRY_COMPARE(service.count(QStringLiteral("styles_assign_app")), 1);
        QCOMPARE(service.lastParams(QStringLiteral("styles_assign_app"))
                     .value(QStringLiteral("expectedPersonaSlug"))
                     .toString(),
                 QStringLiteral("global"));
        styles->setAppTone(QStringLiteral("slack"), QStringLiteral(" Work "), QStringLiteral("FORMAL"));
        QTRY_COMPARE(service.count(QStringLiteral("styles_set_app_tone")), 1);
        QCOMPARE(service.lastParams(QStringLiteral("styles_set_app_tone")).value(QStringLiteral("personaSlug")).toString(),
                 QStringLiteral("Work"));
        QCOMPARE(service.lastParams(QStringLiteral("styles_set_app_tone")).value(QStringLiteral("card")).toString(),
                 QStringLiteral("formal"));
        styles->resetApp(QStringLiteral("slack"));
        QTRY_COMPARE(service.count(QStringLiteral("styles_reset_app")), 1);
        styles->undoAppReset(QStringLiteral("slack"));
        QTRY_COMPARE(service.count(QStringLiteral("styles_undo_app_reset")), 1);
        styles->applyAppToStyle(QStringLiteral("slack"));
        QTRY_COMPARE(service.count(QStringLiteral("styles_apply_app_to_style")), 1);
        QCOMPARE(service.lastParams(QStringLiteral("styles_apply_app_to_style")).value(QStringLiteral("bundleId")).toString(),
                 QStringLiteral("slack"));

        styles->addScopedRule(QStringLiteral("everywhere"), QString(), QStringLiteral("  Be brief  "));
        QTRY_COMPARE(service.count(QStringLiteral("styles_save_rules")), 1);
        QJsonObject params = service.lastParams(QStringLiteral("styles_save_rules"));
        QCOMPARE(params.value(QStringLiteral("scope")).toString(), QStringLiteral("everywhere"));
        QCOMPARE(params.value(QStringLiteral("baseRevision")).toInt(), 2);
        QCOMPARE(params.value(QStringLiteral("rules")).toArray().size(), 2);
        QCOMPARE(params.value(QStringLiteral("rules")).toArray().at(0).toObject().value(QStringLiteral("id")).toString(),
                 QStringLiteral("e1"));
        QCOMPARE(params.value(QStringLiteral("rules")).toArray().at(1).toObject().value(QStringLiteral("text")).toString(),
                 QStringLiteral("Be brief"));

        styles->removeScopedRule(QStringLiteral("everywhere"), QString(), QStringLiteral("e1"));
        QTRY_COMPARE(service.count(QStringLiteral("styles_save_rules")), 2);
        params = service.lastParams(QStringLiteral("styles_save_rules"));
        QCOMPARE(params.value(QStringLiteral("rules")).toArray().size(), 0);

        styles->addScopedRule(QStringLiteral("persona"), QStringLiteral("work"), QStringLiteral("Rule"));
        QTRY_COMPARE(service.count(QStringLiteral("styles_save_rules")), 3);
        params = service.lastParams(QStringLiteral("styles_save_rules"));
        QCOMPARE(params.value(QStringLiteral("scope")).toString(), QStringLiteral("persona"));
        QCOMPARE(params.value(QStringLiteral("scopePersonaSlug")).toString(), QStringLiteral("work"));
        QCOMPARE(params.value(QStringLiteral("baseRevision")).toInt(), 1);

        styles->addScopedRule(QStringLiteral("app"), QStringLiteral("slack"), QStringLiteral("App rule"));
        QTRY_COMPARE(service.count(QStringLiteral("styles_save_rules")), 4);
        params = service.lastParams(QStringLiteral("styles_save_rules"));
        QCOMPARE(params.value(QStringLiteral("scope")).toString(), QStringLiteral("app"));
        QCOMPARE(params.value(QStringLiteral("scopeBundleId")).toString(), QStringLiteral("slack"));
        QCOMPARE(params.value(QStringLiteral("baseRevision")).toInt(), 4);
        QCOMPARE(params.value(QStringLiteral("rules")).toArray().size(), 2);

        styles->setInheritedRule(QStringLiteral("slack"), QStringLiteral("s1"), false);
        QTRY_COMPARE(service.count(QStringLiteral("styles_save_rules")), 5);
        params = service.lastParams(QStringLiteral("styles_save_rules"));
        QCOMPARE(params.value(QStringLiteral("scope")).toString(), QStringLiteral("app"));
        QJsonArray excluded = params.value(QStringLiteral("excludedRuleIds")).toArray();
        QCOMPARE(excluded.size(), 2);
        QVERIFY(excluded.contains(QStringLiteral("e1")));
        QVERIFY(excluded.contains(QStringLiteral("s1")));

        styles->setInheritedRule(QStringLiteral("slack"), QStringLiteral("e1"), true);
        QTRY_COMPARE(service.count(QStringLiteral("styles_save_rules")), 6);
        excluded = service.lastParams(QStringLiteral("styles_save_rules")).value(QStringLiteral("excludedRuleIds")).toArray();
        QCOMPARE(excluded.size(), 0);

        service.handler = [&](const QString &, const QJsonObject &, Reply reply) {
            return replyFail(reply, QStringLiteral("Style request failed."));
        };
        styles->resetApp(QStringLiteral("slack"));
        QTRY_COMPARE(styles->error(), QStringLiteral("Style request failed."));
        QVERIFY(link->error().isEmpty());
    }

    void privacyModelStateAndMutations() {
        Service service;
        QVERIFY(service.ready);
        kivi::ui::Models models(service.client);
        auto *privacy = models.privacyModel();
        auto *link = models.serviceLink();
        service.closeServer();
        QTRY_VERIFY_WITH_TIMEOUT(!service.client.connected(), 2000);

        privacy->refresh();
        QCOMPARE(privacy->error(), QStringLiteral("Kivi is not running."));
        QVERIFY(service.listen());
        QTRY_VERIFY_WITH_TIMEOUT(service.client.connected(), 2500);
        service.publish(QStringLiteral("state"), state(true));
        QTRY_VERIFY(models.accountModel()->signedIn());
        privacy->refresh();
        QTRY_COMPARE(service.count(QStringLiteral("privacy_get")), 1);

        const QJsonObject privacyState{
            {QStringLiteral("privacyMode"), true},
            {QStringLiteral("dataRetentionEnabled"), true},
            {QStringLiteral("zdrActive"), false},
            {QStringLiteral("enforcedByOrg"), true},
            {QStringLiteral("trainingOptOut"), false},
            {QStringLiteral("enforceZdr"), false},
            {QStringLiteral("orgRoleKnown"), true},
            {QStringLiteral("orgCanEdit"), true},
            {QStringLiteral("orgPolicyKnown"), true},
            {QStringLiteral("orgName"), QStringLiteral("Team")},
            {QStringLiteral("pendingDeletion"), QJsonObject{{QStringLiteral("id"), QStringLiteral("d1")},
                                                            {QStringLiteral("purgeAt"), QStringLiteral("2020-01-01")}}},
            {QStringLiteral("latestCompletedDeletion"),
             QJsonObject{{QStringLiteral("completedAt"), QStringLiteral("2019-01-01")}}},
        };
        service.publish(QStringLiteral("privacy"),
                        QJsonObject{{QStringLiteral("state"), privacyState},
                                    {QStringLiteral("loaded"), true},
                                    {QStringLiteral("loading"), false},
                                    {QStringLiteral("error"), QString()},
                                    {QStringLiteral("localWarning"), QStringLiteral("warning")}});
        QTRY_VERIFY(privacy->loaded());
        QVERIFY(privacy->mode());
        QVERIFY(privacy->dataRetentionEnabled());
        QVERIFY(privacy->enforcedByOrg());
        QVERIFY(privacy->orgRoleKnown());
        QVERIFY(privacy->orgCanEdit());
        QVERIFY(privacy->orgPolicyKnown());
        QCOMPARE(privacy->orgName(), QStringLiteral("Team"));
        QCOMPARE(privacy->pendingDeletionId(), QStringLiteral("d1"));
        QCOMPARE(privacy->pendingDeletionPurgeAt(), QStringLiteral("2020-01-01"));
        QCOMPARE(privacy->latestCompletedDeletionAt(), QStringLiteral("2019-01-01"));
        QCOMPARE(privacy->localWarning(), QStringLiteral("warning"));

        privacy->setDataRetention(false);
        QVERIFY(!privacy->dataRetentionEnabled());
        QTRY_COMPARE(service.count(QStringLiteral("privacy_set_retention")), 1);
        QCOMPARE(service.lastParams(QStringLiteral("privacy_set_retention")).value(QStringLiteral("enabled")).toBool(),
                 false);
        privacy->setOrgTrainingOptOut(true);
        QVERIFY(privacy->orgTrainingOptOut());
        QVERIFY(privacy->zdrActive());
        QTRY_COMPARE(service.count(QStringLiteral("privacy_set_org_policy")), 1);
        QCOMPARE(service.lastParams(QStringLiteral("privacy_set_org_policy")).value(QStringLiteral("privacyMode")).toBool(),
                 true);
        privacy->setOrgEnforceZdr(true);
        QVERIFY(privacy->orgEnforceZdr());
        QVERIFY(privacy->zdrActive());
        QVERIFY(!privacy->dataRetentionEnabled());
        QTRY_COMPARE(service.count(QStringLiteral("privacy_set_org_policy")), 2);
        QCOMPARE(service.lastParams(QStringLiteral("privacy_set_org_policy")).value(QStringLiteral("enforceZdr")).toBool(),
                 true);
        privacy->scheduleDeletion();
        QTRY_COMPARE(service.count(QStringLiteral("privacy_schedule_deletion")), 1);
        privacy->cancelDeletion();
        QTRY_COMPARE(service.count(QStringLiteral("privacy_cancel_deletion")), 1);

        service.handler = [&](const QString &, const QJsonObject &, Reply reply) {
            return replyFail(reply, QStringLiteral("Privacy request failed."));
        };
        privacy->cancelDeletion();
        QTRY_COMPARE(privacy->error(), QStringLiteral("Privacy request failed."));
        QVERIFY(link->error().isEmpty());

        service.publish(QStringLiteral("state"), state(false));
        QTRY_VERIFY(!models.accountModel()->signedIn());
        privacy->refresh();
        QVERIFY(!privacy->loaded());
        QVERIFY(!privacy->loading());
        QVERIFY(privacy->error().isEmpty());
    }

    void usageModelEventsAndRefresh() {
        Service service;
        QVERIFY(service.ready);
        kivi::ui::Models models(service.client);
        auto *usage = models.usageModel();
        service.closeServer();
        QTRY_VERIFY_WITH_TIMEOUT(!service.client.connected(), 2000);

        usage->refresh();
        QCOMPARE(usage->planUsage().value(QStringLiteral("error")).toString(), QStringLiteral("Kivi is not running."));
        QVERIFY(service.listen());
        QTRY_VERIFY_WITH_TIMEOUT(service.client.connected(), 2500);
        usage->refresh();
        QVERIFY(usage->planUsage().isEmpty());

        service.publish(QStringLiteral("state"), state(true));
        QTRY_VERIFY(models.accountModel()->signedIn());
        service.requests.clear();
        service.handler = [&](const QString &command, const QJsonObject &, Reply reply) {
            if (command == QLatin1String("usage_get"))
                return replyOk(reply, QJsonObject{{QStringLiteral("loaded"), true},
                                                   {QStringLiteral("loading"), false},
                                                   {QStringLiteral("plan"), QStringLiteral("pro")}});
            return replyOk(reply);
        };
        usage->refresh();
        QTRY_COMPARE(service.count(QStringLiteral("usage_get")), 1);
        QCOMPARE(service.lastParams(QStringLiteral("usage_get")).value(QStringLiteral("retry")).toBool(), false);
        QTRY_VERIFY(usage->planUsage().value(QStringLiteral("loaded")).toBool());
        QCOMPARE(usage->planUsage().value(QStringLiteral("plan")).toString(), QStringLiteral("pro"));

        service.publish(QStringLiteral("usage"),
                        QJsonObject{{QStringLiteral("event"), QStringLiteral("usage")},
                                    {QStringLiteral("loaded"), true},
                                    {QStringLiteral("usageText"), QStringLiteral("12 words")}});
        QTRY_COMPARE(usage->planUsage().value(QStringLiteral("usageText")).toString(), QStringLiteral("12 words"));
        QVERIFY(!usage->planUsage().contains(QStringLiteral("event")));

        service.handler = [&](const QString &, const QJsonObject &, Reply reply) {
            return replyFail(reply, QStringLiteral("Could not load usage."));
        };
        usage->refresh();
        QTRY_VERIFY(!usage->planUsage().value(QStringLiteral("loading")).toBool());
        QCOMPARE(usage->planUsage().value(QStringLiteral("error")).toString(), QStringLiteral("Could not load usage."));
    }

    void clipboardModelEventsAndMutations() {
        Service service;
        QVERIFY(service.ready);
        kivi::ui::Models models(service.client);
        auto *clipboard = models.clipboardModel();

        clipboard->refresh();
        QTest::qWait(50);
        QVERIFY(service.requests.isEmpty());
        QVERIFY(clipboard->rows().isEmpty());
        service.publish(QStringLiteral("state"), state(true));
        QTRY_VERIFY(models.accountModel()->signedIn());
        service.requests.clear();
        clipboard->refresh();
        QTRY_COMPARE(service.count(QStringLiteral("clipboard_get")), 1);
        QVERIFY(clipboard->loading());

        const QJsonObject rows{
            {QStringLiteral("rows"), QJsonArray{QJsonObject{{QStringLiteral("id"), QStringLiteral("c1")},
                                                            {QStringLiteral("text"), QStringLiteral("hello")},
                                                            {QStringLiteral("source"), QStringLiteral("kivi")}}}},
            {QStringLiteral("count"), 1},
            {QStringLiteral("enabled"), true},
            {QStringLiteral("owner"), QStringLiteral("user-1")},
            {QStringLiteral("error"), QString()},
            {QStringLiteral("loading"), false},
        };
        service.handler = [&](const QString &, const QJsonObject &, Reply reply) { return replyOk(reply, rows); };
        clipboard->refresh();
        QTRY_COMPARE(clipboard->rows().size(), 1);
        QCOMPARE(clipboard->count(), 1);
        QVERIFY(clipboard->enabled());
        QCOMPARE(clipboard->owner(), QStringLiteral("user-1"));
        QVERIFY(!clipboard->loading());

        clipboard->copyText(QStringLiteral("copy me"));
        QTRY_COMPARE(service.count(QStringLiteral("clipboard_copy")), 1);
        QCOMPARE(service.lastParams(QStringLiteral("clipboard_copy")).value(QStringLiteral("text")).toString(),
                 QStringLiteral("copy me"));
        QCOMPARE(service.lastParams(QStringLiteral("clipboard_copy")).value(QStringLiteral("source")).toString(),
                 QStringLiteral("kivi"));
        clipboard->copyClip(QStringLiteral("row text"));
        QTRY_COMPARE(service.count(QStringLiteral("clipboard_copy")), 2);
        QCOMPARE(service.lastParams(QStringLiteral("clipboard_copy")).value(QStringLiteral("text")).toString(),
                 QStringLiteral("row text"));
        QVERIFY(!service.lastParams(QStringLiteral("clipboard_copy")).contains(QStringLiteral("source")));

        clipboard->remove(QStringLiteral("hello"));
        QTRY_COMPARE(service.count(QStringLiteral("clipboard_remove")), 1);
        QCOMPARE(service.lastParams(QStringLiteral("clipboard_remove")).value(QStringLiteral("text")).toString(),
                 QStringLiteral("hello"));
        clipboard->clear();
        QTRY_COMPARE(service.count(QStringLiteral("clipboard_clear")), 1);

        service.publish(QStringLiteral("clipboard"), rows);
        QTRY_COMPARE(clipboard->rows().size(), 1);

        service.closeServer();
        QTRY_VERIFY_WITH_TIMEOUT(!service.client.connected(), 2000);
        clipboard->copyText(QStringLiteral("offline"));
        QCOMPARE(QGuiApplication::clipboard()->text(), QStringLiteral("offline"));
        clipboard->remove(QStringLiteral("x"));
        QCOMPARE(clipboard->error(), QStringLiteral("Kivi is not running."));

        QVERIFY(service.listen());
        QTRY_VERIFY_WITH_TIMEOUT(service.client.connected(), 2500);
        service.publish(QStringLiteral("state"), state(false));
        QTRY_VERIFY(!models.accountModel()->signedIn());
        clipboard->refresh();
        QVERIFY(clipboard->rows().isEmpty());
        QVERIFY(clipboard->owner().isEmpty());
        clipboard->remove(QStringLiteral("x"));
        QCOMPARE(clipboard->error(), QStringLiteral("Sign in to manage clipboard history."));
    }

    void appearanceCallbackFiresWhenAppearanceChanges() {
        Service service;
        QVERIFY(service.ready);
        QQmlEngine engine;
        QStringList seen;
        kivi::ui::addViewModels(service.client, *engine.rootContext(), [&](const QString &appearance) {
            seen.append(appearance);
        });
        QCOMPARE(seen, QStringList{QStringLiteral("system")});

        service.publish(QStringLiteral("state"),
                        QJsonObject{{QStringLiteral("settings"),
                                     QJsonObject{{QStringLiteral("appearance"), QStringLiteral("dark")},
                                                 {QStringLiteral("sounds"), false}}}});
        QTRY_COMPARE(seen, QStringList({QStringLiteral("system"), QStringLiteral("dark")}));

        service.publish(QStringLiteral("state"),
                        QJsonObject{{QStringLiteral("settings"),
                                     QJsonObject{{QStringLiteral("appearance"), QStringLiteral("dark")},
                                                 {QStringLiteral("languageHint"), QStringLiteral("en")}}}});
        QTest::qWait(50);
        QCOMPARE(seen, QStringList({QStringLiteral("system"), QStringLiteral("dark")}));
    }

    void aScopeWithoutAnEverywhereIdStaysEditable() {
        Service service;
        QVERIFY(service.ready);
        kivi::ui::Models models(service.client);
        const QJsonObject forest = QJsonDocument::fromJson(R"({
          "scope_catalog":[
            {"id":""},
            {"id":"mine","ancestor_scope_node_ids":[1]},
            {"id":"org","ancestor_scope_node_ids":["org"]}
          ],
          "trees":[
            {"node":{"id":"own","canonical_words":"Own","state":"active","kind":"term",
                     "scopes":[{"scope_node_id":"mine"}]},"aliases":[],"children":[]},
            {"node":{"id":"shared","canonical_words":"Shared","state":"active","kind":"term",
                     "scopes":[{"scope_node_id":"org"}]},"aliases":[],"children":[]}
          ]
        })").object();
        service.publish(QStringLiteral("memory"),
                        QJsonObject{{QStringLiteral("forest"), forest},
                                    {QStringLiteral("loaded"), true}});
        QTRY_COMPARE(models.dictionaryModel()->terms().size(), 2);
        bool own = false;
        bool shared = false;
        for (const QVariant &entry : models.dictionaryModel()->terms()) {
            const QVariantMap row = entry.toMap();
            if (row.value(QStringLiteral("id")).toString() == QStringLiteral("own")) {
                own = true;
                QVERIFY(!row.value(QStringLiteral("readOnly")).toBool());
            }
            if (row.value(QStringLiteral("id")).toString() == QStringLiteral("shared")) {
                shared = true;
                QVERIFY(row.value(QStringLiteral("readOnly")).toBool());
            }
        }
        QVERIFY(own && shared);
    }

    void anOutdatedWindowDoesNotSayTheServiceIsDown() {
        Service service;
        QVERIFY(service.ready);
        kivi::ui::Models models(service.client);
        service.publish(QStringLiteral("state"), state(true));
        QTRY_VERIFY(models.accountModel()->signedIn());
        QVERIFY(service.listenNewer());
        QTRY_VERIFY_WITH_TIMEOUT(service.client.outdated(), 3000);
        QVERIFY(models.accountModel()->signedIn());

        QStringList notices;
        QObject::connect(models.settingsModel(), &kivi::ui::SettingsModel::notice, &models,
                         [&](const QString &text) { notices.append(text); });
        models.settingsModel()->setSounds(false);
        models.stylesModel()->refresh();
        models.privacyModel()->refresh();
        models.usageModel()->refresh();
        models.dictionaryModel()->refresh();
        models.memoryModel()->refresh();
        models.shortcutsModel()->refresh();
        models.clipboardModel()->refresh();
        QCOMPARE(notices, QStringList());
        QCOMPARE(models.stylesModel()->error(), QString());
        QCOMPARE(models.privacyModel()->error(), QString());
        QCOMPARE(models.usageModel()->planUsage().value(QStringLiteral("error")).toString(), QString());
        QCOMPARE(models.dictionaryModel()->error(), QString());
        QCOMPARE(models.memoryModel()->error(), QString());
        QCOMPARE(models.shortcutsModel()->error(), QString());
        QCOMPARE(models.clipboardModel()->error(), QString());
    }

    void signOutClearsLoadedAccountData() {
        Service service;
        QVERIFY(service.ready);
        kivi::ui::Models models(service.client);
        service.publish(QStringLiteral("state"), state(true));
        QTRY_VERIFY(models.accountModel()->signedIn());

        service.publish(QStringLiteral("usage"),
                        QJsonObject{{QStringLiteral("loaded"), true},
                                    {QStringLiteral("plan"), QStringLiteral("pro")},
                                    {QStringLiteral("usageText"), QStringLiteral("12 words")}});
        service.publish(QStringLiteral("clipboard"),
                        QJsonObject{{QStringLiteral("rows"),
                                     QJsonArray{QJsonObject{{QStringLiteral("text"), QStringLiteral("secret")}}}},
                                    {QStringLiteral("count"), 1},
                                    {QStringLiteral("enabled"), true},
                                    {QStringLiteral("owner"), QStringLiteral("user-1")},
                                    {QStringLiteral("error"), QStringLiteral("clip error")},
                                    {QStringLiteral("loading"), true}});
        service.publish(QStringLiteral("privacy"),
                        QJsonObject{{QStringLiteral("loaded"), true},
                                    {QStringLiteral("loading"), true},
                                    {QStringLiteral("error"), QStringLiteral("privacy error")},
                                    {QStringLiteral("state"),
                                     QJsonObject{{QStringLiteral("orgName"), QStringLiteral("Northwind")}}}});
        service.publish(QStringLiteral("styles"),
                        QJsonObject{{QStringLiteral("loaded"), true},
                                    {QStringLiteral("loading"), true},
                                    {QStringLiteral("error"), QStringLiteral("styles error")},
                                    {QStringLiteral("undoResetBundleId"), QStringLiteral("firefox")},
                                    {QStringLiteral("undoResetAvailable"), true},
                                    {QStringLiteral("snapshot"), sampleSnapshot()}});
        service.publish(QStringLiteral("memory"),
                        QJsonObject{{QStringLiteral("loading"), true},
                                    {QStringLiteral("error"), QStringLiteral("memory error")}});
        service.publish(QStringLiteral("shortcuts"),
                        QJsonObject{{QStringLiteral("loading"), true},
                                    {QStringLiteral("error"), QStringLiteral("shortcut error")},
                                    {QStringLiteral("shortcuts"),
                                     QJsonArray{QJsonObject{{QStringLiteral("trigger"), QStringLiteral("brb")}}}}});
        QTRY_COMPARE(models.usageModel()->planUsage().value(QStringLiteral("plan")).toString(),
                     QStringLiteral("pro"));
        QTRY_COMPARE(models.clipboardModel()->owner(), QStringLiteral("user-1"));
        QTRY_COMPARE(models.privacyModel()->orgName(), QStringLiteral("Northwind"));
        QTRY_VERIFY(models.stylesModel()->undoResetAvailable());
        QTRY_VERIFY(!models.stylesModel()->personas().isEmpty());
        QTRY_COMPARE(models.dictionaryModel()->error(), QStringLiteral("memory error"));
        QTRY_VERIFY(models.dictionaryModel()->loading());
        QTRY_COMPARE(models.shortcutsModel()->error(), QStringLiteral("shortcut error"));
        QTRY_VERIFY(models.shortcutsModel()->loading());

        service.publish(QStringLiteral("state"), state(false));
        QTRY_VERIFY(!models.accountModel()->signedIn());
        QVERIFY(models.usageModel()->planUsage().isEmpty());
        QVERIFY(models.clipboardModel()->rows().isEmpty());
        QCOMPARE(models.clipboardModel()->count(), 0);
        QVERIFY(!models.clipboardModel()->enabled());
        QVERIFY(models.clipboardModel()->owner().isEmpty());
        QVERIFY(models.clipboardModel()->error().isEmpty());
        QVERIFY(!models.clipboardModel()->loading());
        QVERIFY(!models.privacyModel()->loading());
        QVERIFY(models.privacyModel()->error().isEmpty());
        QCOMPARE(models.privacyModel()->orgName(), QStringLiteral("Northwind"));
        QVERIFY(!models.stylesModel()->loading());
        QVERIFY(models.stylesModel()->error().isEmpty());
        QVERIFY(!models.stylesModel()->undoResetAvailable());
        QVERIFY(models.stylesModel()->undoResetBundleId().isEmpty());
        QVERIFY(!models.stylesModel()->personas().isEmpty());
        QCOMPARE(models.dictionaryModel()->error(), QString());
        QVERIFY(!models.dictionaryModel()->loading());
        QCOMPARE(models.memoryModel()->error(), QString());
        QVERIFY(!models.memoryModel()->loading());
        QCOMPARE(models.shortcutsModel()->error(), QString());
        QVERIFY(!models.shortcutsModel()->loading());
        QCOMPARE(models.shortcutsModel()->items().size(), 1);
    }

    void signOutThenSignInLeavesPagesUsable() {
        Service service;
        QVERIFY(service.ready);
        kivi::ui::Models models(service.client);
        service.publish(QStringLiteral("state"), state(true));
        QTRY_VERIFY(models.accountModel()->signedIn());

        service.handler = [&](const QString &command, const QJsonObject &, Reply reply) {
            if (command == QLatin1String("memory_get") || command == QLatin1String("shortcuts_list")) {
                service.hold(std::move(reply), false, {}, QStringLiteral("late"));
                return true;
            }
            return false;
        };
        models.dictionaryModel()->refresh();
        models.memoryModel()->refresh();
        models.shortcutsModel()->refresh();
        QTRY_VERIFY(models.dictionaryModel()->loading());
        QTRY_VERIFY(models.memoryModel()->loading());
        QTRY_VERIFY(models.shortcutsModel()->loading());
        QTRY_COMPARE(service.held.size(), 3);

        service.publish(QStringLiteral("state"), state(false));
        QTRY_VERIFY(!models.accountModel()->signedIn());
        service.releaseAll();
        service.publish(QStringLiteral("state"), state(true));
        QTRY_VERIFY(models.accountModel()->signedIn());
        QVERIFY(!models.dictionaryModel()->loading());
        QVERIFY(models.dictionaryModel()->error().isEmpty());
        QVERIFY(!models.memoryModel()->loading());
        QVERIFY(models.memoryModel()->error().isEmpty());
        QVERIFY(!models.shortcutsModel()->loading());
        QVERIFY(models.shortcutsModel()->error().isEmpty());
    }

    void signOutDropsRepliesStillInFlight() {
        Service service;
        QVERIFY(service.ready);
        kivi::ui::Models models(service.client);
        service.publish(QStringLiteral("state"), state(true));
        QTRY_VERIFY(models.accountModel()->signedIn());

        service.handler = [&](const QString &command, const QJsonObject &, Reply reply) {
            if (command == QLatin1String("usage_get") || command == QLatin1String("clipboard_get")
                || command == QLatin1String("privacy_get") || command == QLatin1String("styles_get")
                || command == QLatin1String("memory_get") || command == QLatin1String("shortcuts_list")) {
                service.hold(std::move(reply), false, {}, QStringLiteral("late"));
                return true;
            }
            return false;
        };
        models.usageModel()->refresh();
        models.clipboardModel()->refresh();
        models.privacyModel()->refresh();
        models.stylesModel()->refresh();
        models.dictionaryModel()->refresh();
        models.memoryModel()->refresh();
        models.shortcutsModel()->refresh();
        QTRY_COMPARE(service.held.size(), 7);

        service.publish(QStringLiteral("state"), state(false));
        QTRY_VERIFY(!models.accountModel()->signedIn());
        QSignalSpy arrived(&service.client, &kivi::ipc::Client::event);
        const int before = arrived.count();
        service.releaseAll();
        service.publish(QStringLiteral("state"), state(false));
        QTRY_VERIFY(arrived.count() > before);
        QVERIFY(models.usageModel()->planUsage().isEmpty());
        QCOMPARE(models.clipboardModel()->error(), QString());
        QCOMPARE(models.privacyModel()->error(), QString());
        QCOMPARE(models.stylesModel()->error(), QString());
        QCOMPARE(models.dictionaryModel()->error(), QString());
        QCOMPARE(models.memoryModel()->error(), QString());
        QCOMPARE(models.shortcutsModel()->error(), QString());
    }

    void refusedSettingReturnsToTheLastReportedValue() {
        Service service;
        QVERIFY(service.ready);
        kivi::ui::Models models(service.client);
        auto *settings = models.settingsModel();
        service.publish(QStringLiteral("state"),
                        stateWithSettings({{QStringLiteral("languageHint"), QStringLiteral("en")}}));
        QTRY_COMPARE(settings->languageHint(), QStringLiteral("en"));

        service.handler = [&](const QString &command, const QJsonObject &, Reply reply) {
            if (command == QLatin1String("settings_set"))
                return replyFail(reply, QStringLiteral("Could not save settings."));
            return replyOk(reply);
        };
        settings->setLanguageHint(QStringLiteral("hi"));
        QTRY_COMPARE(settings->languageHint(), QStringLiteral("en"));
        QTRY_COMPARE(models.serviceLink()->error(), QStringLiteral("Could not save settings."));
    }

    void desktopStatusLinesComeFromTheService() {
        Service service;
        QVERIFY(service.ready);
        kivi::ui::Models models(service.client);
        auto *desktop = models.desktopModel();
        QVERIFY(desktop->jobs().isEmpty());
        QVERIFY(!desktop->needsAccess());

        service.publish(QStringLiteral("desktop"), QJsonDocument::fromJson(R"({"jobs":[
            {"job":"pasting","ok":true,"detail":"raw","detailSource":"Bind %1 to %2.",
             "detailArgs":["Alt+Space","kivi"],"bindings":[]},
            {"job":"shortcuts","ok":false,"detail":"Paste these lines.","bindings":["first line","second line"]}
        ]})").object());
        QTRY_COMPARE(desktop->jobs().size(), 2);
        const QVariantMap pasting = desktop->jobs().at(0).toMap();
        QCOMPARE(pasting.value(QStringLiteral("detail")).toString(), QStringLiteral("Bind Alt+Space to kivi."));
        QVERIFY(pasting.value(QStringLiteral("ok")).toBool());
        QVERIFY(pasting.value(QStringLiteral("bindings")).toString().isEmpty());
        const QVariantMap shortcuts = desktop->jobs().at(1).toMap();
        QCOMPARE(shortcuts.value(QStringLiteral("detail")).toString(), QStringLiteral("Paste these lines."));
        QVERIFY(!shortcuts.value(QStringLiteral("ok")).toBool());
        QCOMPARE(shortcuts.value(QStringLiteral("bindings")).toString(), QStringLiteral("first line\nsecond line"));
        QVERIFY(desktop->needsAccess());

        service.publish(QStringLiteral("state"), state(true));
        service.publish(QStringLiteral("state"), state(false));
        service.publish(QStringLiteral("desktop"), QJsonDocument::fromJson(R"({"jobs":[
            {"job":"pasting","ok":true,"detail":"Fine.","bindings":[]}]})").object());
        QTRY_COMPARE(desktop->jobs().size(), 1);
        QVERIFY(!desktop->needsAccess());
    }

    void askingForAccessAgainReachesTheService() {
        Service service;
        QVERIFY(service.ready);
        kivi::ui::Models models(service.client);
        models.desktopModel()->requestAccess();
        QTRY_COMPARE(service.count(QStringLiteral("desktop_request_access")), 1);
        QVERIFY(models.serviceLink()->error().isEmpty());

        service.handler = [&](const QString &, const QJsonObject &, Reply reply) {
            return replyFail(reply, QStringLiteral("Could not ask."));
        };
        models.desktopModel()->requestAccess();
        QTRY_COMPARE(models.serviceLink()->error(), QStringLiteral("Could not ask."));
    }

    void aSavedMicrophoneReportedAfterTheListIsStillListed() {
        Service service;
        QVERIFY(service.ready);
        kivi::ui::Models models(service.client);
        auto *settings = models.settingsModel();
        settings->refreshAudioDevices();
        QTRY_VERIFY(!settings->audioDevices().isEmpty());

        service.publish(QStringLiteral("state"),
                        stateWithSettings({{QStringLiteral("inputDevice"), QStringLiteral("unplugged-mic")}}));
        QTRY_COMPARE(settings->inputDevice(), QStringLiteral("unplugged-mic"));
        QCOMPARE(settings->audioDevices().constLast().toMap().value(QStringLiteral("name")).toString(),
                 QStringLiteral("unplugged-mic"));
    }

    void signedOutPageRefreshEmitsOnce() {
        Service service;
        QVERIFY(service.ready);
        kivi::ui::Models models(service.client);
        service.publish(QStringLiteral("state"), state(false));
        QTRY_VERIFY(!models.accountModel()->signedIn());
        QSignalSpy privacy(models.privacyModel(), &kivi::ui::PrivacyModel::changed);
        QSignalSpy styles(models.stylesModel(), &kivi::ui::StylesModel::changed);
        models.privacyModel()->refresh();
        models.stylesModel()->refresh();
        QCOMPARE(privacy.count(), 1);
        QCOMPARE(styles.count(), 1);
    }
};

QTEST_MAIN(WindowModelTests)
#include "window_model_tests.moc"
