// Main.qml against a running service.

#include <QAccessible>
#include <QDir>
#include <QJsonDocument>
#include <QJsonObject>
#include <QQmlApplicationEngine>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>
#include <algorithm>
#include <memory>

#include "ui/backend.h"
#include "ipc/control.h"
#include "service/daemon.h"
#include "ui/theme.h"
#include "ui/translator.h"

#include "support/fake_servers.h"
#include "support/files.h"
#include "support/harness.h"
#include "support/window.h"

using namespace support;

class WindowTests : public QObject {
    Q_OBJECT

private slots:
    void initTestCase() { QQuickStyle::setStyle("Material"); }

    void dictionaryAddSavesTheWrongFormWithTheWord() {
        QTemporaryDir dir;
        ScopedEnv configEnv("KIVI_CONFIG_DIR", (dir.path() + "/config").toUtf8());
        ScopedEnv dataEnv("KIVI_DATA_DIR", (dir.path() + "/data").toUtf8());
        ScopedEnv runtimeEnv("KIVI_RUNTIME_DIR", (dir.path() + "/run").toUtf8());
        ScopedEnv disableSecrets("KIVI_DISABLE_SECRET_SERVICE", "1");
        QVERIFY(QDir().mkpath(dir.path() + "/data"));
        QVERIFY(write(dir.path() + "/data/session.json",
                      QJsonDocument(QJsonObject{
                                        {QStringLiteral("sessionToken"), QStringLiteral("session-token")},
                                        {QStringLiteral("orgJwt"), QStringLiteral("org-jwt")},
                                        {QStringLiteral("orgJwtExpires"),
                                         QDateTime::currentDateTimeUtc().addSecs(3600).toString(Qt::ISODateWithMs)},
                                        {QStringLiteral("userId"), QStringLiteral("user-1")},
                                    })
                          .toJson()));

        FakeJsonServer server;
        server.respond = [](const FakeJsonServer::Request &request) {
            FakeJsonServer::Response response;
            if (!request.path.startsWith("/v1/memory-forest")) {
                response.status = 500;
                return response;
            }
            response.body = R"({"scope_catalog":[{"id":"scope-1","scope_type":"everywhere"}],"trees":[]})";
            return response;
        };
        KiviDaemon daemon;
        daemon.setApiBaseUrlForTests(server.url());
        QVERIFY(daemon.listen());

        Translator translator(dir.path() + "/language");
        Theme theme(dir.path() + "/theme");
        Backend backend;
        backend.connectToDaemon();
        QTRY_VERIFY_WITH_TIMEOUT(backend.signedIn(), 2000);
        QQmlApplicationEngine engine;
        engine.rootContext()->setContextProperty(QStringLiteral("translator"), &translator);
        engine.rootContext()->setContextProperty(QStringLiteral("theme"), &theme);
        engine.rootContext()->setContextProperty(QStringLiteral("backend"), &backend);
        engine.load(QUrl(QStringLiteral("qrc:/Main.qml")));
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().value(0));
        QVERIFY(window);
        window->setProperty("page", 4);
        QTRY_VERIFY_WITH_TIMEOUT(!backend.memoryLoading()
                                     && std::any_of(server.requests.cbegin(), server.requests.cend(),
                                                    [](const FakeJsonServer::Request &request) {
                                                        return request.path.startsWith("/v1/memory-forest");
                                                    }),
                                 2000);

        auto *word = item(window->contentItem(), QStringLiteral("dictionaryWordField"));
        auto *wrongForm = item(window->contentItem(), QStringLiteral("dictionaryAliasField"));
        auto *submit = item(window->contentItem(), QStringLiteral("dictionarySubmitButton"));
        QVERIFY(word && wrongForm && submit);
        QTRY_VERIFY_WITH_TIMEOUT(wrongForm->isVisible(), 2000);
        word->setProperty("text", QStringLiteral("Quorvyn"));
        wrongForm->setProperty("text", QStringLiteral("Corvin"));
        QVERIFY(QMetaObject::invokeMethod(submit, "clicked"));

        QTRY_VERIFY_WITH_TIMEOUT(std::any_of(server.requests.cbegin(), server.requests.cend(),
                                             [](const FakeJsonServer::Request &request) {
                                                 return request.method == "POST";
                                             }),
                                 3000);
        const QJsonObject created = QJsonDocument::fromJson(server.requests.last().body).object();
        QCOMPARE(created.value(QStringLiteral("canonical_words")).toString(), QStringLiteral("Quorvyn"));
        QCOMPARE(created.value(QStringLiteral("heard_aliases")).toArray().at(0).toObject()
                     .value(QStringLiteral("heard_form")).toString(),
                 QStringLiteral("Corvin"));
        QTRY_COMPARE_WITH_TIMEOUT(wrongForm->property("text").toString(), QString(), 2000);
    }

    void supersededSaveReplyKeepsPendingForm() {
        DaemonHarness app;
        QVERIFY(writeDemoSession(app.dir.path() + "/data"));
        app.sarvam.respond = [](const FakeSarvam::Request &request) {
            FakeSarvam::Response response;
            response.hold = request.method == "PATCH";
            return response;
        };
        QVERIFY(app.start());

        AppWindow ui(app.dir.path());
        QVERIFY(ui.open());
        QTRY_VERIFY_WITH_TIMEOUT(ui.backend.signedIn(), 2000);
        ui.window->setProperty("page", 3);
        QTRY_VERIFY_WITH_TIMEOUT(!ui.backend.shortcutsLoading(), 4000);

        auto *form = item(ui.window->contentItem(), QStringLiteral("shortcutsPage"));
        QVERIFY(form);
        const QVariantMap saved{
            {QStringLiteral("id"), QStringLiteral("item-1")},
            {QStringLiteral("trigger"), QStringLiteral("my sign off")},
            {QStringLiteral("replacement"), QStringLiteral("Regards")},
        };
        QVERIFY(QMetaObject::invokeMethod(form, "beginEdit", Q_ARG(QVariant, saved)));
        QVERIFY(QMetaObject::invokeMethod(form, "submitForm"));
        QTRY_COMPARE_WITH_TIMEOUT(app.sarvam.held.size(), 1, 2000);
        QVERIFY(QMetaObject::invokeMethod(form, "submitForm"));
        QTRY_COMPARE_WITH_TIMEOUT(app.sarvam.held.size(), 2, 2000);

        QSignalSpy finished(&ui.backend, &Backend::requestFinished);
        app.sarvam.held.takeFirst()();
        QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, 4000);
        QCOMPARE(form->property("editingId").toString(), QStringLiteral("item-1"));

        app.sarvam.release();
        QTRY_COMPARE_WITH_TIMEOUT(form->property("editingId").toString(), QString(), 4000);
    }

    void unrelatedRefreshKeepsPendingForm_data() {
        QTest::addColumn<int>("page");
        QTest::addColumn<QString>("pageName");
        QTest::addColumn<QString>("action");
        QTest::addColumn<int>("status");

        for (const int status : {200, 500}) {
            const QByteArray end = status == 200 ? " saved" : " rejected";
            QTest::newRow(("shortcut" + end).constData()) << 3 << "shortcutsPage" << "submitForm" << status;
            QTest::newRow(("word" + end).constData()) << 4 << "dictionaryPage" << "submitForm" << status;
            QTest::newRow(("wrong form" + end).constData()) << 4 << "dictionaryPage" << "addAlias" << status;
        }
    }

    void unrelatedRefreshKeepsPendingForm() {
        QFETCH(int, page);
        QFETCH(QString, pageName);
        QFETCH(QString, action);
        QFETCH(int, status);

        DaemonHarness app;
        QVERIFY(writeDemoSession(app.dir.path() + "/data"));
        QByteArray heldPath;
        app.sarvam.respond = [&](const FakeSarvam::Request &request) {
            FakeSarvam::Response response;
            if (request.method != "GET"
                && (request.path.startsWith("/v1/spoken-shortcuts") || request.path.startsWith("/v1/memory-forest"))) {
                response.status = status;
                response.hold = true;
                heldPath = request.path;
            }
            return response;
        };
        QVERIFY(app.start());

        AppWindow ui(app.dir.path());
        QVERIFY(ui.open());
        Backend &backend = ui.backend;
        QQuickWindow *window = ui.window;
        QTRY_VERIFY_WITH_TIMEOUT(backend.signedIn(), 2000);
        window->setProperty("page", page);
        auto loading = [&] { return page == 3 ? backend.shortcutsLoading() : backend.memoryLoading(); };
        QTRY_VERIFY_WITH_TIMEOUT(!loading(), 4000);

        auto *form = item(window->contentItem(), pageName);
        auto *wrongForm = item(window->contentItem(), QStringLiteral("dictionaryAliasField"));
        QVERIFY(form && wrongForm);
        const QVariantMap saved{
            {QStringLiteral("id"), QStringLiteral("item-1")},
            {QStringLiteral("trigger"), QStringLiteral("my sign off")},
            {QStringLiteral("replacement"), QStringLiteral("Regards")},
            {QStringLiteral("canonicalWords"), QStringLiteral("Quorvyn")},
        };
        QVERIFY(QMetaObject::invokeMethod(form, "beginEdit", Q_ARG(QVariant, saved)));
        if (action == QLatin1String("addAlias"))
            wrongForm->setProperty("text", QStringLiteral("Corvin"));
        QVERIFY(QMetaObject::invokeMethod(form, action.toLatin1().constData()));
        QTRY_COMPARE_WITH_TIMEOUT(app.sarvam.held.size(), 1, 2000);
        QVERIFY(heldPath.contains("/item-1"));

        window->setProperty("page", 0);
        window->setProperty("page", page);
        QTRY_VERIFY_WITH_TIMEOUT(!loading(), 4000);
        QCOMPARE(form->property("editingId").toString(), QStringLiteral("item-1"));
        if (action == QLatin1String("addAlias"))
            QCOMPARE(wrongForm->property("text").toString(), QStringLiteral("Corvin"));

        app.sarvam.release();
        const bool accepted = status == 200;
        auto error = [&] { return page == 3 ? backend.shortcutsError() : backend.memoryError(); };
        QTRY_COMPARE_WITH_TIMEOUT(error().isEmpty(), accepted, 2000);
        QTest::qWait(100); // the reply follows the event that carries the error
        if (action == QLatin1String("addAlias")) {
            QTRY_COMPARE_WITH_TIMEOUT(wrongForm->property("text").toString(),
                                      accepted ? QString() : QStringLiteral("Corvin"), 2000);
        } else {
            QTRY_COMPARE_WITH_TIMEOUT(form->property("editingId").toString(),
                                      accepted ? QString() : QStringLiteral("item-1"), 2000);
        }
    }

    void daemonControlAndWindow() {
        QTemporaryDir dir;
        ScopedEnv configEnv("KIVI_CONFIG_DIR", (dir.path() + "/config").toUtf8());
        ScopedEnv dataEnv("KIVI_DATA_DIR", (dir.path() + "/data").toUtf8());
        ScopedEnv runtimeEnv("KIVI_RUNTIME_DIR", (dir.path() + "/run").toUtf8());
        ScopedEnv socketEnv("KIVI_SOCKET_PATH", (dir.path() + "/run/control.sock").toUtf8());

        KiviDaemon daemon;
        QVERIFY(daemon.listen());

        bool ok = false;
        const QJsonObject settings{
            {QStringLiteral("languageHint"), QStringLiteral("hi-IN")},
            {QStringLiteral("appearance"), QStringLiteral("light")},
            {QStringLiteral("incognito"), true},
            {QStringLiteral("idleTimeoutSecs"), 300},
            {QStringLiteral("pillVisibility"), QStringLiteral("auto")},
            {QStringLiteral("pillPosition"), QStringLiteral("top")},
            {QStringLiteral("pillScale"), 1.5},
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
            {QStringLiteral("audioWhenDictating"), QStringLiteral("keepPlaying")},
        };
        KiviControl::requestSync(QStringLiteral("settings_set"), {{QStringLiteral("settings"), settings}}, &ok, 1500);
        QVERIFY(ok);
        Translator translator(dir.path() + "/language");
        QCoreApplication::installTranslator(&translator);
        Theme theme(dir.path() + "/theme");
        Backend backend;
        backend.connectToDaemon();
        QTRY_VERIFY_WITH_TIMEOUT(backend.connected(), 2000);
        QTRY_COMPARE_WITH_TIMEOUT(backend.languageHint(), QStringLiteral("hi-IN"), 2000);
        QCOMPARE(backend.autoPaste(), false);
        QVERIFY(backend.voiceSendEnabled());
        QCOMPARE(backend.voiceSendTrigger(), QStringLiteral("Send now"));
        QVERIFY(!backend.voiceSendAutoStop());
        QVERIFY(!backend.voiceSendPressEnter());
        QVERIFY(backend.voiceSendAllowTerminals());
        QVERIFY(backend.voiceSendAllowUnverifiedFocus());
        QVERIFY(backend.screenContext());
        QVERIFY(backend.clipboardHistory());
        QVERIFY(!backend.retainFailedTakeAudio());
        QCOMPARE(backend.appearance(), QStringLiteral("light"));
        QVERIFY(backend.incognito());
        QCOMPARE(backend.idleTimeoutSecs(), 300);
        QCOMPARE(backend.pillVisibility(), QStringLiteral("auto"));
        QCOMPARE(backend.pillPosition(), QStringLiteral("top"));
        QVERIFY(qFuzzyCompare(backend.pillScale(), 1.5));
        QCOMPARE(backend.sounds(), false);
        QCOMPARE(backend.audioWhenDictating(), QStringLiteral("keepPlaying"));
        QVERIFY(!backend.signedIn());
        QCOMPARE(backend.planUsage().value(QStringLiteral("loaded")).toBool(), false);

        QQmlApplicationEngine engine;
        QStringList warnings;
        connect(&engine, &QQmlEngine::warnings, this, [&](const QList<QQmlError> &errors) {
            for (const auto &error : errors)
                warnings << error.toString();
        });
        engine.rootContext()->setContextProperty(QStringLiteral("translator"), &translator);
        engine.rootContext()->setContextProperty(QStringLiteral("theme"), &theme);
        engine.rootContext()->setContextProperty(QStringLiteral("backend"), &backend);
        engine.load(QUrl(QStringLiteral("qrc:/Main.qml")));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window);
        QVERIFY(QTest::qWaitForWindowExposed(window));
        window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window));

        auto *title = item(window->contentItem(), QStringLiteral("signInTitle"));
        QVERIFY(title);
        QCOMPARE(title->property("text").toString(), QStringLiteral("Sign in to Kivi"));
        auto *google = item(window->contentItem(), QStringLiteral("googleSignInButton"));
        QVERIFY(google);
        QCOMPARE(google->property("text").toString(), QStringLiteral("Continue with Google"));
        QVERIFY(item(window->contentItem(), QStringLiteral("emailField")));
        QVERIFY(item(window->contentItem(), QStringLiteral("screenContextSwitch")));
        QVERIFY(item(window->contentItem(), QStringLiteral("voiceSendSwitch")));
        QVERIFY(item(window->contentItem(), QStringLiteral("voiceSendTriggerField")));
        QVERIFY(item(window->contentItem(), QStringLiteral("voiceSendAutoStopSwitch")));
        QVERIFY(item(window->contentItem(), QStringLiteral("voiceSendPressEnterSwitch")));
        QVERIFY(item(window->contentItem(), QStringLiteral("voiceSendAllowTerminalsSwitch")));
        QVERIFY(item(window->contentItem(),
                     QStringLiteral("voiceSendAllowUnverifiedFocusSwitch")));
        QVERIFY(item(window->contentItem(), QStringLiteral("clipboardHistorySwitch")));
        QVERIFY(item(window->contentItem(), QStringLiteral("retainFailedTakeAudioSwitch")));
        QVERIFY(item(window->contentItem(), QStringLiteral("microphoneBox")));
        QVERIFY(item(window->contentItem(), QStringLiteral("appearanceBox")));
        QVERIFY(item(window->contentItem(), QStringLiteral("incognitoSwitch")));
        QVERIFY(item(window->contentItem(), QStringLiteral("idleTimeoutSpin")));
        QVERIFY(item(window->contentItem(), QStringLiteral("historySearchField")));
        QVERIFY(item(window->contentItem(), QStringLiteral("incognitoChip")));
        QVERIFY(item(window->contentItem(), QStringLiteral("pillVisibilityBox")));
        QVERIFY(item(window->contentItem(), QStringLiteral("pillPositionBox")));
        QVERIFY(item(window->contentItem(), QStringLiteral("pillSizeSlider")));
        QVERIFY(item(window->contentItem(), QStringLiteral("soundsSwitch")));
        QVERIFY(item(window->contentItem(), QStringLiteral("audioWhenDictatingBox")));
        auto *voiceTriggerField = item(window->contentItem(), QStringLiteral("voiceSendTriggerField"));
        QVERIFY(voiceTriggerField);
        QCOMPARE(voiceTriggerField->property("text").toString(), QStringLiteral("Send now"));
        QAccessibleInterface *triggerInterface = QAccessible::queryAccessibleInterface(voiceTriggerField);
        QVERIFY(triggerInterface);
        QCOMPARE(triggerInterface->text(QAccessible::Name), QStringLiteral("Trigger word"));
        auto *emailField = item(window->contentItem(), QStringLiteral("emailField"));
        QVERIFY(emailField);
        emailField->forceActiveFocus(Qt::MouseFocusReason);
        QTRY_VERIFY_WITH_TIMEOUT(window->property("typing").toBool(), 1000);
        QTest::keyClick(window, 'x');
        QTRY_COMPARE_WITH_TIMEOUT(emailField->property("text").toString(), QStringLiteral("x"), 1000);
        window->setProperty("page", 2);
        QTRY_COMPARE_WITH_TIMEOUT(window->property("page").toInt(), 2, 1000);
        QTRY_VERIFY_WITH_TIMEOUT(!window->property("typing").toBool(), 1000);
        QVERIFY(!emailField->hasActiveFocus());
        QTest::keyClick(window, '1');
        QTRY_COMPARE_WITH_TIMEOUT(window->property("page").toInt(), 0, 1000);
        QCOMPARE(emailField->property("text").toString(), QStringLiteral("x"));
        window->setProperty("page", 1);
        QTRY_COMPARE_WITH_TIMEOUT(window->property("page").toInt(), 1, 1000);
        auto *historySearchField = item(window->contentItem(), QStringLiteral("historySearchField"));
        QVERIFY(historySearchField);
        historySearchField->forceActiveFocus(Qt::MouseFocusReason);
        QTRY_VERIFY_WITH_TIMEOUT(window->property("typing").toBool(), 1000);
        QTest::keyClick(window, '3');
        QTRY_COMPARE_WITH_TIMEOUT(historySearchField->property("text").toString(), QStringLiteral("3"), 1000);
        QCOMPARE(window->property("page").toInt(), 1);
        window->setProperty("page", 3);
        QTRY_COMPARE_WITH_TIMEOUT(window->property("page").toInt(), 3, 1000);
        QTRY_VERIFY_WITH_TIMEOUT(!window->property("typing").toBool(), 1000);
        QVERIFY(!historySearchField->hasActiveFocus());
        QTest::keyClick(window, '2');
        QTRY_COMPARE_WITH_TIMEOUT(window->property("page").toInt(), 1, 1000);
        QCOMPARE(historySearchField->property("text").toString(), QStringLiteral("3"));
        window->setProperty("page", 2);
        QTRY_COMPARE_WITH_TIMEOUT(window->property("page").toInt(), 2, 1000);
        voiceTriggerField->forceActiveFocus();
        QTRY_VERIFY_WITH_TIMEOUT(window->property("typing").toBool(), 1000);
        const int pageBefore = window->property("page").toInt();
        QTest::keyClick(window, '2');
        QCOMPARE(window->property("page").toInt(), pageBefore);
        voiceTriggerField->setProperty("text", QStringLiteral("!!!"));
        QTest::keyClick(window, Qt::Key_Return);
        QTRY_COMPARE_WITH_TIMEOUT(voiceTriggerField->property("text").toString(),
                                  QStringLiteral("Send now"), 1000);
        QCOMPARE(backend.voiceSendTrigger(), QStringLiteral("Send now"));
        backend.setVoiceSendTrigger(QStringLiteral("!!!"));
        QCOMPARE(backend.voiceSendTrigger(), QStringLiteral("Send now"));
        window->setProperty("page", 0);
        voiceTriggerField->setFocus(false);
        window->contentItem()->forceActiveFocus(Qt::OtherFocusReason);
        QTRY_VERIFY_WITH_TIMEOUT(!window->property("typing").toBool(), 1000);
        QVERIFY(item(window->contentItem(), QStringLiteral("planSection")));
        QVERIFY(item(window->contentItem(), QStringLiteral("planRefreshButton")));
        QVERIFY(item(window->contentItem(), QStringLiteral("planUsageBar")));
        QVERIFY(item(window->contentItem(), QStringLiteral("accountSection")));
        QVERIFY(item(window->contentItem(), QStringLiteral("sidebarUsage")));
        QVERIFY(item(window->contentItem(), QStringLiteral("navShortcuts")));
        QVERIFY(item(window->contentItem(), QStringLiteral("shortcutsPage")));
        QVERIFY(item(window->contentItem(), QStringLiteral("shortcutTriggerField")));
        QVERIFY(item(window->contentItem(), QStringLiteral("shortcutReplacementField")));
        QVERIFY(item(window->contentItem(), QStringLiteral("shortcutDescriptionField")));
        QTest::keyClick(window, '4');
        QTRY_COMPARE_WITH_TIMEOUT(window->property("page").toInt(), 3, 1000);
        QVERIFY(item(window->contentItem(), QStringLiteral("navDictionary")));
        QVERIFY(item(window->contentItem(), QStringLiteral("navMemory")));
        QVERIFY(item(window->contentItem(), QStringLiteral("dictionaryPage")));
        QVERIFY(item(window->contentItem(), QStringLiteral("memoryPage")));
        QVERIFY(item(window->contentItem(), QStringLiteral("dictionaryWordField")));
        QVERIFY(item(window->contentItem(), QStringLiteral("dictionaryNoteField")));
        QVERIFY(item(window->contentItem(), QStringLiteral("dictionaryCategoryBox")));
        QVERIFY(item(window->contentItem(), QStringLiteral("dictionaryAliasField")));
        QVERIFY(item(window->contentItem(), QStringLiteral("privacySection")));
        QVERIFY(item(window->contentItem(), QStringLiteral("privacyZdrBanner")));
        QVERIFY(item(window->contentItem(), QStringLiteral("privacyLocalWarningRow")));
        QVERIFY(item(window->contentItem(), QStringLiteral("deviceOnlySwitch")));
        QVERIFY(item(window->contentItem(), QStringLiteral("scheduleDeletionButton")));
        QVERIFY(item(window->contentItem(), QStringLiteral("cancelDeletionButton")));
        QVERIFY(item(window->contentItem(), QStringLiteral("orgTrainingSwitch")));
        QVERIFY(item(window->contentItem(), QStringLiteral("orgZdrSwitch")));
        QVERIFY(item(window->contentItem(), QStringLiteral("privacyPolicyButton")));
        QVERIFY(item(window->contentItem(), QStringLiteral("navStyles")));
        QVERIFY(item(window->contentItem(), QStringLiteral("stylesPage")));
        QVERIFY(item(window->contentItem(), QStringLiteral("stylesPersonasRepeater")));
        QVERIFY(item(window->contentItem(), QStringLiteral("stylesAppsRepeater")));
        QVERIFY(item(window->contentItem(), QStringLiteral("romanizeSwitch")));
        QVERIFY(item(window->contentItem(), QStringLiteral("styleAppSearchField")));
        QVERIFY(item(window->contentItem(), QStringLiteral("styleRuleScopeBox")));
        QVERIFY(item(window->contentItem(), QStringLiteral("styleRulesRepeater")));
        QVERIFY(item(window->contentItem(), QStringLiteral("styleRuleField")));
        QVERIFY(item(window->contentItem(), QStringLiteral("addStyleRuleButton")));
        QVERIFY(item(window->contentItem(), QStringLiteral("styleInheritedRulesSection")));
        QVERIFY(item(window->contentItem(), QStringLiteral("styleInheritedRulesRepeater")));
        QVERIFY(item(window->contentItem(), QStringLiteral("navClipboard")));
        QVERIFY(item(window->contentItem(), QStringLiteral("clipboardPage")));
        QVERIFY(item(window->contentItem(), QStringLiteral("clipboardSearchField")));
        QVERIFY(item(window->contentItem(), QStringLiteral("clipboardFilterAll")));
        QVERIFY(item(window->contentItem(), QStringLiteral("clipboardFilterKivi")));
        QVERIFY(item(window->contentItem(), QStringLiteral("clipboardFilterGeneral")));
        QVERIFY(item(window->contentItem(), QStringLiteral("clipboardRowsRepeater")));
        QVERIFY(item(window->contentItem(), QStringLiteral("clipboardClearButton")));
        QVERIFY(item(window->contentItem(), QStringLiteral("clipboardDisabledState")));
        QTest::keyClick(window, '5');
        QTRY_COMPARE_WITH_TIMEOUT(window->property("page").toInt(), 4, 1000);
        QTest::keyClick(window, '6');
        QTRY_COMPARE_WITH_TIMEOUT(window->property("page").toInt(), 5, 1000);
        QTest::keyClick(window, '7');
        QTRY_COMPARE_WITH_TIMEOUT(window->property("page").toInt(), 6, 1000);
        QTest::keyClick(window, '8');
        QTRY_COMPARE_WITH_TIMEOUT(window->property("page").toInt(), 7, 1000);

        QQmlComponent pillComponent(&engine, QUrl(QStringLiteral("qrc:/Pill.qml")));
        QScopedPointer<QObject> pillObject(pillComponent.create(engine.rootContext()));
        QVERIFY2(pillObject, qPrintable(pillComponent.errorString()));

        auto *help = window->findChild<QObject *>(QStringLiteral("help"));
        QVERIFY(help);
        QTest::keyClick(window, '?');
        QTRY_VERIFY(help->property("opened").toBool());
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!help->property("visible").toBool());

        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join('\n')));
        // Move focus off any text field so its cursor-blink timer is not left
        // pending when the engine is torn down, then let the change settle.
        window->contentItem()->forceActiveFocus(Qt::OtherFocusReason);
        QTest::qWait(100);
        QCoreApplication::removeTranslator(&translator);
    }

    void signOutClearsAccountForms() {
        DaemonHarness app;
        QVERIFY(writeDemoSession(app.dir.path() + "/data"));
        QVERIFY(app.start());
        AppWindow ui(app.dir.path());
        QVERIFY(ui.open());
        QTRY_VERIFY_WITH_TIMEOUT(ui.backend.signedIn(), 2000);
        auto *shortcuts = item(ui.window->contentItem(), "shortcutsPage");
        auto *dictionary = item(ui.window->contentItem(), "dictionaryPage");
        QVERIFY(shortcuts && dictionary);
        QVERIFY(QMetaObject::invokeMethod(shortcuts, "beginEdit",
                                          Q_ARG(QVariant, QVariantMap({{"id", "s1"},
                                                                       {"trigger", "my address"},
                                                                       {"replacement", "12 Private Road"},
                                                                       {"description", "home"}}))));
        QVERIFY(QMetaObject::invokeMethod(dictionary, "beginEdit",
                                          Q_ARG(QVariant, QVariantMap({{"id", "m1"},
                                                                       {"canonicalWords", "Private Name"},
                                                                       {"description", "a friend"}}))));
        const QStringList fields{"shortcutTriggerField", "shortcutReplacementField", "shortcutDescriptionField",
                                 "dictionaryWordField", "dictionaryNoteField"};
        for (const QString &name : fields)
            QVERIFY2(!item(ui.window->contentItem(), name)->property("text").toString().isEmpty(), qPrintable(name));
        ui.backend.signOut();
        QTRY_VERIFY_WITH_TIMEOUT(!ui.backend.signedIn(), 2000);
        for (const QString &name : fields)
            QCOMPARE(item(ui.window->contentItem(), name)->property("text").toString(), QString());
        QCOMPARE(shortcuts->property("editingId").toString(), QString());
        QCOMPARE(dictionary->property("editingId").toString(), QString());
    }

    void primaryButtonUsesThemeColors() {
        QTemporaryDir dir;
        Theme theme(dir.path());
        theme.setAppearance(QStringLiteral("light"));

        QQmlEngine engine;
        engine.rootContext()->setContextProperty(QStringLiteral("theme"), &theme);
        QQmlComponent component(&engine, QUrl(QStringLiteral("qrc:/PrimaryButton.qml")));
        QScopedPointer<QObject> object(component.create());
        QVERIFY2(object, qPrintable(component.errorString()));
        auto *button = qobject_cast<QQuickItem *>(object.data());
        QVERIFY(button);
        auto *background = button->property("background").value<QQuickItem *>();
        auto *label = button->property("contentItem").value<QQuickItem *>();
        QVERIFY(background);
        QVERIFY(label);

        const auto verifyColors = [&] {
            const QColor fill = background->property("color").value<QColor>();
            const QColor text = label->property("color").value<QColor>();
            QCOMPARE(fill, theme.accent());
            QCOMPARE(text, theme.accentForeground());
            button->setProperty("enabled", false);
            const QColor disabledFill = background->property("color").value<QColor>();
            const QColor disabledText = label->property("color").value<QColor>();
            QCOMPARE(disabledFill, theme.colors().value("sideRowSelected").value<QColor>());
            QCOMPARE(disabledText, theme.colors().value("muted").value<QColor>());
            QVERIFY(contrastRatio(disabledFill, disabledText) >= 4.5);
        };

        verifyColors();
        theme.setAppearance(QStringLiteral("dark"));
        button->setProperty("enabled", true);
        verifyColors();
    }

    void windowSaysServiceCannotStart() {
        ServiceProfile profile;
        std::unique_ptr<KiviDaemon> daemon;
        bool startable = false;
        Translator translator(profile.dir.path() + "/language");
        Theme theme(profile.dir.path() + "/theme");
        Backend backend;
        backend.keepServiceRunning(
            [&] {
                if (!startable)
                    return false;
                daemon = std::make_unique<KiviDaemon>();
                return daemon->listen();
            },
            100);
        backend.connectToDaemon();
        QQmlApplicationEngine engine;
        QQuickWindow *window = loadMain(engine, translator, theme, backend);
        QVERIFY(window);
        QQuickItem *status = item(window->contentItem(), QStringLiteral("serviceStatus"));
        QVERIFY(status);

        QTRY_COMPARE_WITH_TIMEOUT(status->property("text").toString(),
                                  QStringLiteral("The Kivi service could not be started. Trying again…"), 2000);
        startable = true;
        QTRY_VERIFY_WITH_TIMEOUT(backend.connected(), 4000);
        QVERIFY(!backend.serviceFailed());
        QVERIFY(!status->isVisible());
    }

    void microphoneListFailureIsShown() {
        ServiceProfile profile;
        const QString mode = profile.dir.path() + "/mode";
        QVERIFY(write(mode, "down"));
        QVERIFY(writeExecutable(profile.dir.path() + "/pactl",
                                "#!/bin/bash\n"
                                "case $(<'" + mode.toUtf8() + "') in\n"
                                "down) echo 'Connection failure: Connection refused' >&2; exit 1 ;;\n"
                                "nomic) [[ $1 == -f ]] && echo '[{\"name\":\"sink.monitor\"}]'; exit 0 ;;\n"
                                "halfway) [[ $1 == -f ]] && echo '[]' && exit 0; exit 1 ;;\n"
                                "mic) [[ $1 == -f ]] && echo '[{\"name\":\"usb\",\"description\":\"USB mic\"}]'; exit 0 ;;\n"
                                "esac\n"));
        ScopedEnv path("PATH", (profile.dir.path() + ":" + qEnvironmentVariable("PATH")).toUtf8());
        Translator translator(profile.dir.path() + "/language");
        Theme theme(profile.dir.path() + "/theme");
        Backend backend;
        QQmlApplicationEngine engine;
        QQuickWindow *window = loadMain(engine, translator, theme, backend);
        QVERIFY(window);
        window->setProperty("page", 2);
        QQuickItem *error = item(window->contentItem(), QStringLiteral("microphoneListError"));
        QVERIFY(error);
        QTRY_VERIFY_WITH_TIMEOUT(error->isVisible(), 2000);
        QCOMPARE(error->property("text").toString(), QStringLiteral("Could not read the microphone list."));

        QVERIFY(write(mode, "mic"));
        backend.refreshAudioDevices();
        QCOMPARE(backend.audioDevices().size(), 2);
        QTRY_VERIFY_WITH_TIMEOUT(!error->isVisible(), 2000);

        QVERIFY(write(mode, "down"));
        backend.refreshAudioDevices();
        QTRY_VERIFY_WITH_TIMEOUT(error->isVisible(), 2000);

        QVERIFY(write(mode, "nomic"));
        backend.refreshAudioDevices();
        QCOMPARE(backend.audioDevices().size(), 1);
        QTRY_VERIFY_WITH_TIMEOUT(!error->isVisible(), 2000);

        QVERIFY(write(mode, "halfway"));
        backend.refreshAudioDevices();
        QVERIFY(!backend.audioDevicesFailed());
    }
};

QTEST_MAIN(WindowTests)
#include "window_tests.moc"
