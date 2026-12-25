// The window's view models against a fake service client.

#include "window_fake.h"

#include <QClipboard>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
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
        FakeClient client;
        kivi::ui::Models models(&client);
        auto *link = models.serviceLink();
        QVERIFY(link->connected());
        QVERIFY(!link->serviceFailed());
        QVERIFY(!link->outdated());
        QSignalSpy changed(link, &kivi::ui::ServiceLink::changed);

        client.setConnected(false);
        QVERIFY(!link->connected());
        client.setServiceFailed(true);
        QVERIFY(link->serviceFailed());
        client.setOutdated(true);
        QVERIFY(link->outdated());
        QVERIFY(changed.count() >= 3);

        client.emitEvent(QStringLiteral("state"),
                         QJsonObject{{QStringLiteral("error"), QStringLiteral("raw server text")}});
        QCOMPARE(link->error(), QStringLiteral("raw server text"));

        QTemporaryDir dir;
        QVERIFY(QDir().mkpath(dir.path()));
        QFile language(dir.path() + "/language");
        QVERIFY(language.open(QIODevice::WriteOnly));
        language.write("da\n");
        language.close();
        Translator translator(dir.path() + "/language");
        QCoreApplication::installTranslator(&translator);

        client.emitEvent(QStringLiteral("state"),
                         QJsonObject{{QStringLiteral("error"), QStringLiteral("Finish the current edit first.")},
                                     {QStringLiteral("errorSource"), QStringLiteral("Finish the current edit first.")},
                                     {QStringLiteral("errorArgs"), QJsonArray()}});
        QCOMPARE(link->error(), QStringLiteral("Fuldfør først den aktuelle redigering."));

        client.emitEvent(QStringLiteral("state"),
                         QJsonObject{{QStringLiteral("error"), QStringLiteral("Failed: boom")},
                                     {QStringLiteral("errorSource"), QStringLiteral("Failed: %1")},
                                     {QStringLiteral("errorArgs"), QJsonArray{QStringLiteral("boom")}}});
        QCOMPARE(link->error(), QStringLiteral("Fejlede: boom"));

        client.setOutdated(false);
        client.handler = [&](const QString &command, const QJsonObject &) {
            FakeClient::Answer answer;
            if (command == QLatin1String("clear_error")) {
                client.emitEvent(QStringLiteral("state"), QJsonObject{{QStringLiteral("error"), QString()}});
            }
            return answer;
        };
        link->clearError();
        QTRY_COMPARE(link->error(), QString());
        QCOMPARE(client.count(QStringLiteral("clear_error")), 1);
        QCoreApplication::removeTranslator(&translator);
    }

    void accountModelCommandsAndState() {
        FakeClient client;
        kivi::ui::Models models(&client);
        auto *account = models.accountModel();
        auto *link = models.serviceLink();

        client.emitEvent(QStringLiteral("state"), state(true));
        QVERIFY(account->signedIn());
        QCOMPARE(account->email(), QStringLiteral("demo@example.com"));
        QCOMPARE(account->name(), QStringLiteral("Demo User"));
        QVERIFY(!account->busy());

        account->signInWithPassword(QStringLiteral("a@b.c"), QStringLiteral("pw"));
        QCOMPARE(client.requests.last().command, QStringLiteral("login_password"));
        QCOMPARE(client.requests.last().params.value(QStringLiteral("email")).toString(), QStringLiteral("a@b.c"));
        QCOMPARE(client.requests.last().params.value(QStringLiteral("password")).toString(), QStringLiteral("pw"));

        account->requestOtp(QStringLiteral("a@b.c"));
        QCOMPARE(client.requests.last().command, QStringLiteral("otp_request"));
        QCOMPARE(client.requests.last().params.value(QStringLiteral("email")).toString(), QStringLiteral("a@b.c"));
        account->submitOtp(QStringLiteral("123456"));
        QCOMPARE(client.requests.last().command, QStringLiteral("otp_verify"));
        QCOMPARE(client.requests.last().params.value(QStringLiteral("code")).toString(), QStringLiteral("123456"));
        account->signInWithGoogle();
        QCOMPARE(client.requests.last().command, QStringLiteral("google_signin"));
        account->cancelGoogleSignIn();
        QCOMPARE(client.requests.last().command, QStringLiteral("google_cancel"));
        account->signOut();
        QCOMPARE(client.requests.last().command, QStringLiteral("sign_out"));

        client.handler = [&](const QString &command, const QJsonObject &) {
            FakeClient::Answer answer;
            if (command == QLatin1String("sign_out")) {
                QJsonObject result = state(false);
                answer.result = result;
            }
            return answer;
        };
        account->signOut();
        QTRY_VERIFY(!account->signedIn());

        client.handler = [&](const QString &, const QJsonObject &) {
            FakeClient::Answer answer;
            answer.ok = false;
            answer.error = QStringLiteral("Bad password");
            return answer;
        };
        account->signInWithPassword(QStringLiteral("a@b.c"), QStringLiteral("wrong"));
        QTRY_COMPARE(link->error(), QStringLiteral("Bad password"));

        client.emitEvent(QStringLiteral("state"),
                         QJsonObject{{QStringLiteral("signedIn"), false},
                                     {QStringLiteral("otpSent"), true},
                                     {QStringLiteral("pendingEmail"), QStringLiteral("a@b.c")},
                                     {QStringLiteral("busy"), true},
                                     {QStringLiteral("oauthPending"), true}});
        QVERIFY(account->otpSent());
        QCOMPARE(account->pendingEmail(), QStringLiteral("a@b.c"));
        QVERIFY(account->busy());
        QVERIFY(account->oauthPending());
    }

    void recordModelStateAndCommands() {
        FakeClient client;
        kivi::ui::Models models(&client);
        auto *record = models.recordModel();
        auto *link = models.serviceLink();

        QCOMPARE(record->phase(), QStringLiteral("idle"));
        QSignalSpy levelSpy(record, &kivi::ui::RecordModel::micLevelChanged);
        client.emitEvent(QStringLiteral("state"),
                         QJsonObject{{QStringLiteral("phase"), QStringLiteral("listening")},
                                     {QStringLiteral("partial"), QStringLiteral("hello")},
                                     {QStringLiteral("lastText"), QStringLiteral("done")},
                                     {QStringLiteral("lastRaw"), QStringLiteral("raw")},
                                     {QStringLiteral("outputWarning"), QStringLiteral("warn")},
                                     {QStringLiteral("lastTakeStatus"), QStringLiteral("failed")},
                                     {QStringLiteral("lastTakeRetryable"), true},
                                     {QStringLiteral("lastTakeId"), QStringLiteral("t1")},
                                     {QStringLiteral("retrying"), true}});
        QCOMPARE(record->phase(), QStringLiteral("listening"));
        QCOMPARE(record->partialText(), QStringLiteral("hello"));
        QCOMPARE(record->lastText(), QStringLiteral("done"));
        QCOMPARE(record->lastRaw(), QStringLiteral("raw"));
        QCOMPARE(record->outputWarning(), QStringLiteral("warn"));
        QCOMPARE(record->lastTakeStatus(), QStringLiteral("failed"));
        QVERIFY(record->lastTakeRetryable());
        QCOMPARE(record->lastTakeId(), QStringLiteral("t1"));
        QVERIFY(record->retrying());

        client.emitEvent(QStringLiteral("level"), QJsonObject{{QStringLiteral("level"), 0.75}});
        QCOMPARE(record->micLevel(), 0.75);
        QTRY_VERIFY(levelSpy.count() >= 1);
        client.emitEvent(QStringLiteral("level"), QJsonObject{{QStringLiteral("level"), 4.0}});
        QCOMPARE(record->micLevel(), 1.0);
        client.emitEvent(QStringLiteral("level"), QJsonObject{{QStringLiteral("level"), -1.0}});
        QCOMPARE(record->micLevel(), 0.0);

        record->startDictation();
        QCOMPARE(client.requests.last().command, QStringLiteral("start"));
        record->stopDictation();
        QCOMPARE(client.requests.last().command, QStringLiteral("stop"));
        record->cancelDictation();
        QCOMPARE(client.requests.last().command, QStringLiteral("cancel"));

        client.emitEvent(QStringLiteral("level"), QJsonObject{{QStringLiteral("level"), 0.5}});
        QCOMPARE(record->micLevel(), 0.5);
        client.emitEvent(QStringLiteral("state"),
                         QJsonObject{{QStringLiteral("phase"), QStringLiteral("idle")}});
        QCOMPARE(record->micLevel(), 0.0);
        QCOMPARE(record->phase(), QStringLiteral("idle"));

        client.handler = [&](const QString &, const QJsonObject &) {
            FakeClient::Answer answer;
            answer.ok = false;
            answer.error = QStringLiteral("finish dictating first");
            return answer;
        };
        record->startDictation();
        QTRY_COMPARE(link->error(), QStringLiteral("finish dictating first"));
    }

    void settingsModelStateAndSingleKeyUpdates() {
        FakeClient client;
        kivi::ui::Models models(&client);
        auto *settings = models.settingsModel();
        auto *link = models.serviceLink();

        client.emitEvent(QStringLiteral("state"),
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
        QCOMPARE(settings->languageHint(), QStringLiteral("hi-IN"));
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

        client.emitEvent(QStringLiteral("state"),
                         QJsonObject{{QStringLiteral("settings"), defaultSettings()}});
        client.requests.clear();

        settings->setAutoPaste(false);
        QCOMPARE(client.requests.last().command, QStringLiteral("settings_set"));
        QJsonObject sent = client.requests.last().params.value(QStringLiteral("settings")).toObject();
        QCOMPARE(sent.keys(), QStringList{QStringLiteral("autoPaste")});
        QCOMPARE(sent.value(QStringLiteral("autoPaste")).toBool(), false);

        settings->setAppearance(QStringLiteral(" LIGHT "));
        QCOMPARE(settings->appearance(), QStringLiteral("light"));
        sent = client.requests.last().params.value(QStringLiteral("settings")).toObject();
        QCOMPARE(sent.keys(), QStringList{QStringLiteral("appearance")});
        QCOMPARE(sent.value(QStringLiteral("appearance")).toString(), QStringLiteral("light"));
        settings->setAppearance(QStringLiteral("weird"));
        QCOMPARE(settings->appearance(), QStringLiteral("system"));

        settings->setVoiceSendTrigger(QStringLiteral("Send now!"));
        QCOMPARE(settings->voiceSendTrigger(), QStringLiteral("Send now"));
        sent = client.requests.last().params.value(QStringLiteral("settings")).toObject();
        QCOMPARE(sent.keys(), QStringList{QStringLiteral("voiceSendTrigger")});
        const int beforeInvalid = client.requests.size();
        settings->setVoiceSendTrigger(QStringLiteral("!!!"));
        QCOMPARE(settings->voiceSendTrigger(), QStringLiteral("Send now"));
        QCOMPARE(client.requests.size(), beforeInvalid);

        settings->setIdleTimeoutSecs(10);
        QCOMPARE(settings->idleTimeoutSecs(), 30);
        settings->setIdleTimeoutSecs(5000);
        QCOMPARE(settings->idleTimeoutSecs(), 1800);
        settings->setPillVisibility(QStringLiteral("hide"));
        QCOMPARE(settings->pillVisibility(), QStringLiteral("hide"));
        settings->setPillVisibility(QStringLiteral("weird"));
        QCOMPARE(settings->pillVisibility(), QStringLiteral("show"));
        settings->setPillPosition(QStringLiteral("TOP"));
        QCOMPARE(settings->pillPosition(), QStringLiteral("top"));
        settings->setPillPosition(QStringLiteral("middle"));
        QCOMPARE(settings->pillPosition(), QStringLiteral("bottom"));
        settings->setPillScale(1.234);
        QCOMPARE(settings->pillScale(), 1.23);
        settings->setPillScale(0.1);
        QCOMPARE(settings->pillScale(), 0.8);
        settings->setAudioWhenDictating(QStringLiteral("lower"));
        QCOMPARE(settings->audioWhenDictating(), QStringLiteral("lower"));
        settings->setAudioWhenDictating(QStringLiteral("??"));
        QCOMPARE(settings->audioWhenDictating(), QStringLiteral("keepPlaying"));
        settings->setInputDevice(QStringLiteral("  mic-2  "));
        QCOMPARE(settings->inputDevice(), QStringLiteral("mic-2"));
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

        client.handler = [&](const QString &command, const QJsonObject &) {
            FakeClient::Answer answer;
            if (command == QLatin1String("settings_set"))
                answer.result = stateWithSettings({{QStringLiteral("sounds"), true},
                                                   {QStringLiteral("languageHint"), QStringLiteral("reply")}});
            return answer;
        };
        settings->setSounds(true);
        QTRY_COMPARE(settings->languageHint(), QStringLiteral("reply"));
        QVERIFY(settings->sounds());
        QVERIFY(!settings->incognito());

        client.setConnected(false);
        settings->setIncognito(true);
        QVERIFY(settings->incognito());
        QTRY_COMPARE(link->error(), QStringLiteral("Kivi is not running."));
    }

    void historyModelListSearchMutations() {
        FakeClient client;
        kivi::ui::Models models(&client);
        auto *history = models.historyModel();
        auto *link = models.serviceLink();

        client.emitEvent(QStringLiteral("history"),
                         QJsonObject{{QStringLiteral("items"),
                                      QJsonArray{QJsonObject{{QStringLiteral("id"), QStringLiteral("t1")},
                                                             {QStringLiteral("formatted_text"), QStringLiteral("hi")}}}}});
        QCOMPARE(history->items().size(), 1);

        history->refresh();
        QCOMPARE(client.requests.last().command, QStringLiteral("history_list"));
        QCOMPARE(client.requests.last().params.value(QStringLiteral("limit")).toInt(), 200);
        QVERIFY(!client.requests.last().params.contains(QStringLiteral("query")));

        client.handler = [&](const QString &command, const QJsonObject &params) {
            FakeClient::Answer answer;
            if (command == QLatin1String("history_list")) {
                answer.result = QJsonObject{
                    {QStringLiteral("items"),
                     QJsonArray{QJsonObject{{QStringLiteral("id"), QStringLiteral("match")},
                                            {QStringLiteral("formatted_text"),
                                             params.value(QStringLiteral("query")).toString()}}}}};
            }
            return answer;
        };
        history->search(QStringLiteral("  foo  "));
        QCOMPARE(client.requests.last().command, QStringLiteral("history_list"));
        QCOMPARE(client.requests.last().params.value(QStringLiteral("query")).toString(), QStringLiteral("foo"));
        QTRY_VERIFY(!history->items().isEmpty()
                    && history->items().first().toMap().value(QStringLiteral("id")).toString()
                           == QLatin1String("match"));

        client.requests.clear();
        history->deleteTake(QStringLiteral("t1"));
        QCOMPARE(client.requests.size(), 2);
        QCOMPARE(client.requests.at(0).command, QStringLiteral("history_delete"));
        QCOMPARE(client.requests.at(0).params.value(QStringLiteral("takeId")).toString(), QStringLiteral("t1"));
        QCOMPARE(client.requests.at(1).command, QStringLiteral("history_list"));
        QCOMPARE(client.requests.at(1).params.value(QStringLiteral("query")).toString(), QStringLiteral("foo"));

        client.requests.clear();
        history->clear();
        QCOMPARE(client.requests.size(), 2);
        QCOMPARE(client.requests.at(0).command, QStringLiteral("history_clear"));
        QCOMPARE(client.requests.at(1).command, QStringLiteral("history_list"));

        client.requests.clear();
        history->search(QString());
        QCOMPARE(client.requests.last().command, QStringLiteral("history_list"));
        QVERIFY(!client.requests.last().params.contains(QStringLiteral("query")));
        client.requests.clear();
        history->retry(QStringLiteral("t2"));
        QCOMPARE(client.requests.last().command, QStringLiteral("take_retry"));
        QCOMPARE(client.requests.last().params.value(QStringLiteral("takeId")).toString(), QStringLiteral("t2"));
        history->retry(QString());
        QCOMPARE(client.requests.size(), 1);
        history->retryAll();
        QCOMPARE(client.requests.last().command, QStringLiteral("take_retry_all"));

        client.handler = [&](const QString &, const QJsonObject &) {
            FakeClient::Answer answer;
            answer.ok = false;
            answer.error = QStringLiteral("Another recording or retry is already running.");
            return answer;
        };
        history->retryAll();
        QTRY_COMPARE(link->error(), QStringLiteral("Another recording or retry is already running."));
    }

    void shortcutsModelListAndForms() {
        FakeClient client;
        kivi::ui::Models models(&client);
        auto *shortcuts = models.shortcutsModel();
        auto *link = models.serviceLink();

        shortcuts->refresh();
        QVERIFY(client.requests.isEmpty());
        QVERIFY(shortcuts->items().isEmpty());

        client.emitEvent(QStringLiteral("state"), state(true));
        client.requests.clear();
        shortcuts->refresh();
        QCOMPARE(client.requests.last().command, QStringLiteral("shortcuts_list"));
        QCOMPARE(client.requests.last().params.value(QStringLiteral("limit")).toInt(), 100);
        QVERIFY(shortcuts->loading());

        client.emitEvent(QStringLiteral("shortcuts"),
                         QJsonObject{{QStringLiteral("shortcuts"),
                                      QJsonArray{QJsonObject{{QStringLiteral("id"), QStringLiteral("s1")},
                                                             {QStringLiteral("trigger"), QStringLiteral("hello")}}}},
                                     {QStringLiteral("activeCount"), 1},
                                     {QStringLiteral("activeLimit"), 20},
                                     {QStringLiteral("loading"), false},
                                     {QStringLiteral("error"), QString()}});
        QVERIFY(!shortcuts->loading());
        QCOMPARE(shortcuts->items().size(), 1);
        QCOMPARE(shortcuts->activeCount(), 1);
        QCOMPARE(shortcuts->activeLimit(), 20);

        QSignalSpy finished(shortcuts, &kivi::ui::ShortcutsModel::requestFinished);
        const int first = shortcuts->createShortcut(QStringLiteral("say"), QStringLiteral("text"),
                                                    QStringLiteral("note"));
        QCOMPARE(client.requests.last().command, QStringLiteral("shortcuts_create"));
        QCOMPARE(client.requests.last().params.value(QStringLiteral("trigger")).toString(), QStringLiteral("say"));
        QCOMPARE(client.requests.last().params.value(QStringLiteral("replacement")).toString(),
                 QStringLiteral("text"));
        QCOMPARE(client.requests.last().params.value(QStringLiteral("description")).toString(),
                 QStringLiteral("note"));
        QTRY_COMPARE(finished.count(), 1);
        QCOMPARE(finished.at(0).at(0).toInt(), first);
        QCOMPARE(finished.at(0).at(1).toBool(), true);

        client.handler = [&](const QString &command, const QJsonObject &) {
            FakeClient::Answer answer;
            answer.hold = command == QLatin1String("shortcuts_update");
            answer.ok = true;
            return answer;
        };
        const int second = shortcuts->updateShortcut(QStringLiteral("item-1"), QStringLiteral("my sign off"),
                                                     QStringLiteral("Regards"), QString());
        QCOMPARE(client.requests.last().command, QStringLiteral("shortcuts_update"));
        QCOMPARE(client.requests.last().params.value(QStringLiteral("itemId")).toString(),
                 QStringLiteral("item-1"));
        const int third = shortcuts->updateShortcut(QStringLiteral("item-1"), QStringLiteral("my sign off"),
                                                    QStringLiteral("Regards"), QString());
        QVERIFY(second != third);
        QVERIFY(shortcuts->loading());
        QCOMPARE(client.held.size(), 2);
        client.releaseAll();
        QTRY_COMPARE(finished.count(), 3);
        QCOMPARE(finished.at(1).at(1).toBool(), true);
        QCOMPARE(finished.at(2).at(1).toBool(), true);

        client.handler = [&](const QString &, const QJsonObject &) {
            FakeClient::Answer answer;
            answer.ok = false;
            answer.error = QStringLiteral("trigger too long");
            return answer;
        };
        shortcuts->updateShortcut(QStringLiteral("item-1"), QString(121, QLatin1Char('a')),
                                  QStringLiteral("x"), QString());
        QTRY_VERIFY(!shortcuts->loading());
        QCOMPARE(shortcuts->error(), QStringLiteral("trigger too long"));
        QVERIFY(link->error().isEmpty());

        shortcuts->deleteShortcut(QStringLiteral("item-1"));
        QCOMPARE(client.requests.last().command, QStringLiteral("shortcuts_delete"));
        QCOMPARE(client.requests.last().params.value(QStringLiteral("itemId")).toString(),
                 QStringLiteral("item-1"));
        QTRY_VERIFY(!shortcuts->loading());
        QCOMPARE(shortcuts->error(), QStringLiteral("trigger too long"));

        client.setConnected(false);
        client.requests.clear();
        QCOMPARE(shortcuts->createShortcut(QStringLiteral("a"), QStringLiteral("b"), QString()), -1);
        QVERIFY(client.requests.isEmpty());
        QCOMPARE(shortcuts->error(), QStringLiteral("Kivi is not running."));
    }

    void dictionaryAndMemoryModels() {
        FakeClient client;
        kivi::ui::Models models(&client);
        auto *dictionary = models.dictionaryModel();
        auto *memory = models.memoryModel();
        auto *link = models.serviceLink();

        dictionary->refresh();
        QVERIFY(client.requests.isEmpty());
        QVERIFY(dictionary->terms().isEmpty());
        client.emitEvent(QStringLiteral("state"), state(true));
        client.emitEvent(QStringLiteral("memory"),
                         QJsonObject{{QStringLiteral("forest"), sampleForest()},
                                     {QStringLiteral("loaded"), true},
                                     {QStringLiteral("loading"), false},
                                     {QStringLiteral("error"), QString()}});
        QCOMPARE(dictionary->terms().size(), 1);
        QVERIFY(dictionary->loaded());
        QVERIFY(!dictionary->loading());
        QCOMPARE(dictionary->terms().first().toMap().value(QStringLiteral("canonicalWords")).toString(),
                 QStringLiteral("Kivi"));
        QCOMPARE(memory->items().size(), 1);
        QCOMPARE(memory->tombstones().size(), 1);
        QCOMPARE(memory->tombstones().first().toMap().value(QStringLiteral("canonicalWords")).toString(),
                 QStringLiteral("Old Name"));

        client.requests.clear();
        dictionary->refresh();
        QCOMPARE(client.requests.last().command, QStringLiteral("memory_get"));
        memory->refresh();
        QCOMPARE(client.requests.last().command, QStringLiteral("memory_get"));

        QSignalSpy finished(dictionary, &kivi::ui::DictionaryModel::requestFinished);
        const int ticket = dictionary->createTerm(QStringLiteral("Quorvyn"), QStringLiteral("name"),
                                                  QStringLiteral("people"), QStringLiteral("Corvin"));
        QCOMPARE(client.requests.last().command, QStringLiteral("memory_create"));
        QCOMPARE(client.requests.last().params.value(QStringLiteral("canonicalWords")).toString(),
                 QStringLiteral("Quorvyn"));
        QCOMPARE(client.requests.last().params.value(QStringLiteral("heardForm")).toString(),
                 QStringLiteral("Corvin"));
        QTRY_COMPARE(finished.count(), 1);
        QCOMPARE(finished.at(0).at(0).toInt(), ticket);
        QCOMPARE(finished.at(0).at(1).toBool(), true);

        dictionary->updateTerm(QStringLiteral("m1"), QStringLiteral("Kivi"), QStringLiteral("App"),
                               QStringLiteral("other"));
        QCOMPARE(client.requests.last().command, QStringLiteral("memory_update"));
        QCOMPARE(client.requests.last().params.value(QStringLiteral("itemId")).toString(), QStringLiteral("m1"));
        QTRY_COMPARE(finished.count(), 2);
        dictionary->deleteTerm(QStringLiteral("m1"));
        QCOMPARE(client.requests.last().command, QStringLiteral("memory_delete"));
        QCOMPARE(client.requests.last().params.value(QStringLiteral("itemId")).toString(), QStringLiteral("m1"));
        dictionary->addAlias(QStringLiteral("m1"), QStringLiteral("keevee"));
        QCOMPARE(client.requests.last().command, QStringLiteral("memory_add_alias"));
        QCOMPARE(client.requests.last().params.value(QStringLiteral("ownerId")).toString(), QStringLiteral("m1"));
        QCOMPARE(client.requests.last().params.value(QStringLiteral("heardForm")).toString(),
                 QStringLiteral("keevee"));
        QTRY_VERIFY(finished.count() >= 3);
        dictionary->removeAlias(QStringLiteral("a1"));
        QCOMPARE(client.requests.last().command, QStringLiteral("memory_delete_alias"));
        QCOMPARE(client.requests.last().params.value(QStringLiteral("itemId")).toString(), QStringLiteral("a1"));

        memory->setLearning(QStringLiteral("m1"), false);
        QCOMPARE(client.requests.last().command, QStringLiteral("memory_set_learning"));
        QCOMPARE(client.requests.last().params.value(QStringLiteral("itemId")).toString(), QStringLiteral("m1"));
        QCOMPARE(client.requests.last().params.value(QStringLiteral("learningEnabled")).toBool(), false);
        memory->restore(QStringLiteral("t1"));
        QCOMPARE(client.requests.last().command, QStringLiteral("memory_restore"));
        QCOMPARE(client.requests.last().params.value(QStringLiteral("itemId")).toString(), QStringLiteral("t1"));
        memory->forget(QStringLiteral("m1"));
        QCOMPARE(client.requests.last().command, QStringLiteral("memory_delete"));
        QCOMPARE(client.requests.last().params.value(QStringLiteral("itemId")).toString(), QStringLiteral("m1"));

        client.handler = [&](const QString &, const QJsonObject &) {
            FakeClient::Answer answer;
            answer.ok = false;
            answer.error = QStringLiteral("Add a word or name first.");
            return answer;
        };
        dictionary->updateTerm(QStringLiteral("m1"), QString(), QString(), QStringLiteral("other"));
        QTRY_COMPARE(dictionary->error(), QStringLiteral("Add a word or name first."));
        QVERIFY(link->error().isEmpty());

        client.emitEvent(QStringLiteral("state"), state(false));
        dictionary->refresh();
        QVERIFY(dictionary->terms().isEmpty());
        QVERIFY(!dictionary->loaded());
        memory->refresh();
        QVERIFY(memory->items().isEmpty());
        QVERIFY(memory->tombstones().isEmpty());
    }

    void stylesModelSnapshotAndRules() {
        FakeClient client;
        kivi::ui::Models models(&client);
        auto *styles = models.stylesModel();
        auto *link = models.serviceLink();

        styles->refresh();
        QVERIFY(client.requests.isEmpty());
        QVERIFY(!styles->loaded());
        client.emitEvent(QStringLiteral("state"), state(true));
        client.emitEvent(QStringLiteral("styles"),
                         QJsonObject{{QStringLiteral("snapshot"), sampleSnapshot()},
                                     {QStringLiteral("loaded"), true},
                                     {QStringLiteral("loading"), false},
                                     {QStringLiteral("error"), QString()},
                                     {QStringLiteral("undoResetBundleId"), QStringLiteral("firefox")},
                                     {QStringLiteral("undoResetAvailable"), true}});
        QVERIFY(styles->loaded());
        QVERIFY(!styles->romanize());
        QCOMPARE(styles->personas().size(), 2);
        QCOMPARE(styles->apps().size(), 2);
        QCOMPARE(styles->everywhereRules().size(), 1);
        QCOMPARE(styles->everywhereRulesRevision(), 2);
        QCOMPARE(styles->undoResetBundleId(), QStringLiteral("firefox"));
        QVERIFY(styles->undoResetAvailable());

        client.requests.clear();
        styles->refresh();
        QCOMPARE(client.requests.last().command, QStringLiteral("styles_get"));
        QVERIFY(styles->loading());

        styles->setRomanize(false);
        QCOMPARE(client.requests.last().command, QStringLiteral("styles_set_romanize"));
        QCOMPARE(client.requests.last().params.value(QStringLiteral("enabled")).toBool(), false);
        styles->setPersonaCard(QStringLiteral("work"), QStringLiteral("formal"));
        QCOMPARE(client.requests.last().command, QStringLiteral("styles_set_persona_card"));
        QCOMPARE(client.requests.last().params.value(QStringLiteral("slug")).toString(), QStringLiteral("work"));
        QCOMPARE(client.requests.last().params.value(QStringLiteral("card")).toString(), QStringLiteral("formal"));
        styles->assignApp(QStringLiteral("slack"), QStringLiteral("work"), QStringLiteral("global"));
        QCOMPARE(client.requests.last().command, QStringLiteral("styles_assign_app"));
        QCOMPARE(client.requests.last().params.value(QStringLiteral("expectedPersonaSlug")).toString(),
                 QStringLiteral("global"));
        styles->setAppTone(QStringLiteral("slack"), QStringLiteral(" Work "), QStringLiteral("FORMAL"));
        QCOMPARE(client.requests.last().command, QStringLiteral("styles_set_app_tone"));
        QCOMPARE(client.requests.last().params.value(QStringLiteral("personaSlug")).toString(),
                 QStringLiteral("Work"));
        QCOMPARE(client.requests.last().params.value(QStringLiteral("card")).toString(), QStringLiteral("formal"));
        styles->resetApp(QStringLiteral("slack"));
        QCOMPARE(client.requests.last().command, QStringLiteral("styles_reset_app"));
        styles->undoAppReset(QStringLiteral("slack"));
        QCOMPARE(client.requests.last().command, QStringLiteral("styles_undo_app_reset"));
        styles->applyAppToStyle(QStringLiteral("slack"));
        QCOMPARE(client.requests.last().command, QStringLiteral("styles_apply_app_to_style"));
        QCOMPARE(client.requests.last().params.value(QStringLiteral("bundleId")).toString(),
                 QStringLiteral("slack"));

        styles->addScopedRule(QStringLiteral("everywhere"), QString(), QStringLiteral("  Be brief  "));
        QCOMPARE(client.requests.last().command, QStringLiteral("styles_save_rules"));
        QJsonObject params = client.requests.last().params;
        QCOMPARE(params.value(QStringLiteral("scope")).toString(), QStringLiteral("everywhere"));
        QCOMPARE(params.value(QStringLiteral("baseRevision")).toInt(), 2);
        QCOMPARE(params.value(QStringLiteral("rules")).toArray().size(), 2);
        QCOMPARE(params.value(QStringLiteral("rules")).toArray().at(0).toObject().value(QStringLiteral("id")).toString(),
                 QStringLiteral("e1"));
        QCOMPARE(params.value(QStringLiteral("rules")).toArray().at(1).toObject().value(QStringLiteral("text")).toString(),
                 QStringLiteral("Be brief"));

        styles->removeScopedRule(QStringLiteral("everywhere"), QString(), QStringLiteral("e1"));
        QCOMPARE(client.requests.last().command, QStringLiteral("styles_save_rules"));
        params = client.requests.last().params;
        QCOMPARE(params.value(QStringLiteral("rules")).toArray().size(), 0);

        styles->addScopedRule(QStringLiteral("persona"), QStringLiteral("work"), QStringLiteral("Rule"));
        QCOMPARE(client.requests.last().command, QStringLiteral("styles_save_rules"));
        params = client.requests.last().params;
        QCOMPARE(params.value(QStringLiteral("scope")).toString(), QStringLiteral("persona"));
        QCOMPARE(params.value(QStringLiteral("scopePersonaSlug")).toString(), QStringLiteral("work"));
        QCOMPARE(params.value(QStringLiteral("baseRevision")).toInt(), 1);

        styles->addScopedRule(QStringLiteral("app"), QStringLiteral("slack"), QStringLiteral("App rule"));
        QCOMPARE(client.requests.last().command, QStringLiteral("styles_save_rules"));
        params = client.requests.last().params;
        QCOMPARE(params.value(QStringLiteral("scope")).toString(), QStringLiteral("app"));
        QCOMPARE(params.value(QStringLiteral("scopeBundleId")).toString(), QStringLiteral("slack"));
        QCOMPARE(params.value(QStringLiteral("baseRevision")).toInt(), 4);
        QCOMPARE(params.value(QStringLiteral("rules")).toArray().size(), 2);

        styles->setInheritedRule(QStringLiteral("slack"), QStringLiteral("s1"), false);
        QCOMPARE(client.requests.last().command, QStringLiteral("styles_save_rules"));
        params = client.requests.last().params;
        QCOMPARE(params.value(QStringLiteral("scope")).toString(), QStringLiteral("app"));
        QJsonArray excluded = params.value(QStringLiteral("excludedRuleIds")).toArray();
        QCOMPARE(excluded.size(), 2);
        QVERIFY(excluded.contains(QStringLiteral("e1")));
        QVERIFY(excluded.contains(QStringLiteral("s1")));

        styles->setInheritedRule(QStringLiteral("slack"), QStringLiteral("e1"), true);
        QCOMPARE(client.requests.last().command, QStringLiteral("styles_save_rules"));
        excluded = client.requests.last().params.value(QStringLiteral("excludedRuleIds")).toArray();
        QCOMPARE(excluded.size(), 0);

        client.handler = [&](const QString &, const QJsonObject &) {
            FakeClient::Answer answer;
            answer.ok = false;
            answer.error = QStringLiteral("Style request failed.");
            return answer;
        };
        styles->resetApp(QStringLiteral("slack"));
        QTRY_COMPARE(styles->error(), QStringLiteral("Style request failed."));
        QVERIFY(link->error().isEmpty());
    }

    void privacyModelStateAndMutations() {
        FakeClient client;
        kivi::ui::Models models(&client);
        auto *privacy = models.privacyModel();
        auto *link = models.serviceLink();
        client.setConnected(false);

        privacy->refresh();
        QCOMPARE(privacy->error(), QStringLiteral("Kivi is not running."));
        client.setConnected(true);
        client.emitEvent(QStringLiteral("state"), state(true));
        privacy->refresh();
        QCOMPARE(client.requests.last().command, QStringLiteral("privacy_get"));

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
            {QStringLiteral("latestCompletedDeletion"), QJsonObject{{QStringLiteral("completedAt"),
                                                                     QStringLiteral("2019-01-01")}}},
        };
        client.emitEvent(QStringLiteral("privacy"),
                         QJsonObject{{QStringLiteral("state"), privacyState},
                                     {QStringLiteral("loaded"), true},
                                     {QStringLiteral("loading"), false},
                                     {QStringLiteral("error"), QString()},
                                     {QStringLiteral("localWarning"), QStringLiteral("warning")}});
        QVERIFY(privacy->loaded());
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

        client.requests.clear();
        privacy->setDataRetention(false);
        QVERIFY(!privacy->dataRetentionEnabled());
        QCOMPARE(client.requests.last().command, QStringLiteral("privacy_set_retention"));
        QCOMPARE(client.requests.last().params.value(QStringLiteral("enabled")).toBool(), false);
        privacy->setOrgTrainingOptOut(true);
        QVERIFY(privacy->orgTrainingOptOut());
        QVERIFY(privacy->zdrActive());
        QCOMPARE(client.requests.last().command, QStringLiteral("privacy_set_org_policy"));
        QCOMPARE(client.requests.last().params.value(QStringLiteral("privacyMode")).toBool(), true);
        privacy->setOrgEnforceZdr(true);
        QVERIFY(privacy->orgEnforceZdr());
        QVERIFY(privacy->zdrActive());
        QVERIFY(!privacy->dataRetentionEnabled());
        QCOMPARE(client.requests.last().params.value(QStringLiteral("enforceZdr")).toBool(), true);
        privacy->scheduleDeletion();
        QCOMPARE(client.requests.last().command, QStringLiteral("privacy_schedule_deletion"));
        privacy->cancelDeletion();
        QCOMPARE(client.requests.last().command, QStringLiteral("privacy_cancel_deletion"));

        client.handler = [&](const QString &, const QJsonObject &) {
            FakeClient::Answer answer;
            answer.ok = false;
            answer.error = QStringLiteral("Privacy request failed.");
            return answer;
        };
        privacy->cancelDeletion();
        QTRY_COMPARE(privacy->error(), QStringLiteral("Privacy request failed."));
        QVERIFY(link->error().isEmpty());

        client.emitEvent(QStringLiteral("state"), state(false));
        privacy->refresh();
        QVERIFY(!privacy->loaded());
        QVERIFY(!privacy->loading());
        QVERIFY(privacy->error().isEmpty());
    }

    void usageModelEventsAndRefresh() {
        FakeClient client;
        kivi::ui::Models models(&client);
        auto *usage = models.usageModel();
        client.setConnected(false);

        usage->refresh();
        QCOMPARE(usage->planUsage().value(QStringLiteral("error")).toString(), QStringLiteral("Kivi is not running."));
        client.setConnected(true);
        usage->refresh();
        QVERIFY(usage->planUsage().isEmpty());

        client.emitEvent(QStringLiteral("state"), state(true));
        client.requests.clear();
        client.handler = [&](const QString &command, const QJsonObject &) {
            FakeClient::Answer answer;
            if (command == QLatin1String("usage_get"))
                answer.result = QJsonObject{{QStringLiteral("loaded"), true},
                                            {QStringLiteral("loading"), false},
                                            {QStringLiteral("plan"), QStringLiteral("pro")}};
            return answer;
        };
        usage->refresh();
        QCOMPARE(client.requests.last().command, QStringLiteral("usage_get"));
        QCOMPARE(client.requests.last().params.value(QStringLiteral("retry")).toBool(), false);
        QTRY_VERIFY(usage->planUsage().value(QStringLiteral("loaded")).toBool());
        QCOMPARE(usage->planUsage().value(QStringLiteral("plan")).toString(), QStringLiteral("pro"));

        client.emitEvent(QStringLiteral("usage"),
                         QJsonObject{{QStringLiteral("event"), QStringLiteral("usage")},
                                     {QStringLiteral("loaded"), true},
                                     {QStringLiteral("usageText"), QStringLiteral("12 words")}});
        QCOMPARE(usage->planUsage().value(QStringLiteral("usageText")).toString(), QStringLiteral("12 words"));
        QVERIFY(!usage->planUsage().contains(QStringLiteral("event")));

        client.handler = [&](const QString &, const QJsonObject &) {
            FakeClient::Answer answer;
            answer.ok = false;
            answer.error = QStringLiteral("Could not load usage.");
            return answer;
        };
        usage->refresh();
        QTRY_VERIFY(!usage->planUsage().value(QStringLiteral("loading")).toBool());
        QCOMPARE(usage->planUsage().value(QStringLiteral("error")).toString(),
                 QStringLiteral("Could not load usage."));
    }

    void clipboardModelEventsAndMutations() {
        FakeClient client;
        kivi::ui::Models models(&client);
        auto *clipboard = models.clipboardModel();

        clipboard->refresh();
        QVERIFY(client.requests.isEmpty());
        QVERIFY(clipboard->rows().isEmpty());
        client.emitEvent(QStringLiteral("state"), state(true));
        client.requests.clear();
        clipboard->refresh();
        QCOMPARE(client.requests.last().command, QStringLiteral("clipboard_get"));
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
        client.handler = [&](const QString &, const QJsonObject &) {
            FakeClient::Answer answer;
            answer.result = rows;
            return answer;
        };
        clipboard->refresh();
        QTRY_COMPARE(clipboard->rows().size(), 1);
        QCOMPARE(clipboard->count(), 1);
        QVERIFY(clipboard->enabled());
        QCOMPARE(clipboard->owner(), QStringLiteral("user-1"));
        QVERIFY(!clipboard->loading());

        clipboard->copyText(QStringLiteral("copy me"));
        QCOMPARE(client.requests.last().command, QStringLiteral("clipboard_copy"));
        QCOMPARE(client.requests.last().params.value(QStringLiteral("text")).toString(), QStringLiteral("copy me"));
        QCOMPARE(client.requests.last().params.value(QStringLiteral("source")).toString(), QStringLiteral("kivi"));
        clipboard->copyClip(QStringLiteral("row text"));
        QCOMPARE(client.requests.last().command, QStringLiteral("clipboard_copy"));
        QCOMPARE(client.requests.last().params.value(QStringLiteral("text")).toString(), QStringLiteral("row text"));
        QVERIFY(!client.requests.last().params.contains(QStringLiteral("source")));

        clipboard->remove(QStringLiteral("hello"));
        QCOMPARE(client.requests.last().command, QStringLiteral("clipboard_remove"));
        QCOMPARE(client.requests.last().params.value(QStringLiteral("text")).toString(), QStringLiteral("hello"));
        clipboard->clear();
        QCOMPARE(client.requests.last().command, QStringLiteral("clipboard_clear"));

        client.emitEvent(QStringLiteral("clipboard"), rows);
        QCOMPARE(clipboard->rows().size(), 1);

        client.setConnected(false);
        clipboard->copyText(QStringLiteral("offline"));
        QCOMPARE(QGuiApplication::clipboard()->text(), QStringLiteral("offline"));
        clipboard->remove(QStringLiteral("x"));
        QCOMPARE(clipboard->error(), QStringLiteral("Kivi is not running."));

        client.setConnected(true);
        client.emitEvent(QStringLiteral("state"), state(false));
        clipboard->refresh();
        QVERIFY(clipboard->rows().isEmpty());
        QVERIFY(clipboard->owner().isEmpty());
        clipboard->remove(QStringLiteral("x"));
        QCOMPARE(clipboard->error(), QStringLiteral("Sign in to manage clipboard history."));
    }
};

QTEST_MAIN(WindowModelTests)
#include "window_model_tests.moc"
