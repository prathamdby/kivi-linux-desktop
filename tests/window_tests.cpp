// Main.qml and its pages against the window's view models.

#include "window_fake.h"

#include "support/files.h"

#include <QAccessible>
#include <QDir>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTimer>
#include <QQmlApplicationEngine>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QSignalSpy>
#include <QTcpServer>
#include <QTemporaryDir>
#include <QtTest>
#include <algorithm>
#include <memory>

using namespace support;
using namespace window_test;

namespace {

double contrastRatio(const QColor &a, const QColor &b)
{
    const auto luminance = [](const QColor &color) {
        const auto linear = [](double value) {
            return value <= 0.04045 ? value / 12.92 : std::pow((value + 0.055) / 1.055, 2.4);
        };
        return 0.2126 * linear(color.redF()) + 0.7152 * linear(color.greenF())
               + 0.0722 * linear(color.blueF());
    };
    const double left = luminance(a);
    const double right = luminance(b);
    return (qMax(left, right) + 0.05) / (qMin(left, right) + 0.05);
}

const char *kShortcutListEvent = R"({"shortcuts":[],"activeCount":0,"activeLimit":0,"loading":false,"error":""})";

// Speaks protocol 1 and pushes a listening, signed-in state. The window should
// show that phase while it waits, and must not treat the link as free to command.
class BusyOlder {
public:
    QJsonObject state;

    bool listen(const QString &path) {
        QLocalServer::removeServer(path);
        if (!server.listen(path))
            return false;
        QObject::connect(&server, &QLocalServer::newConnection, &server, [this] { accept(); });
        return true;
    }

private:
    void accept() {
        while (QLocalSocket *socket = server.nextPendingConnection()) {
            kivi::ipc::writeLine(*socket, QJsonObject{{QStringLiteral("event"), QStringLiteral("state")},
                                                      {QStringLiteral("state"), state}});
            QObject::connect(socket, &QLocalSocket::readyRead, socket, [this, socket] { read(socket); });
        }
    }

    void read(QLocalSocket *socket) {
        buffers[socket].append(socket->readAll());
        for (const QJsonObject &request : kivi::ipc::takeLines(buffers[socket])) {
            kivi::ipc::writeLine(*socket,
                                 QJsonObject{{QStringLiteral("id"), request.value(QStringLiteral("id"))},
                                             {QStringLiteral("ok"), true},
                                             {QStringLiteral("result"),
                                              QJsonObject{{QStringLiteral("protocol"), 1},
                                                          {QStringLiteral("version"), QStringLiteral("0.1.0")}}}});
        }
    }

    QLocalServer server;
    QHash<QLocalSocket *, QByteArray> buffers;
};

QJsonObject parse(const char *text)
{
    return QJsonDocument::fromJson(text).object();
}

QQuickItem *findButtonByText(QQuickItem *from, const QString &text)
{
    for (auto *child : from->childItems()) {
        const QVariant value = child->property("text");
        if (value.isValid() && value.toString() == text
            && child->metaObject()->indexOfSignal("clicked()") >= 0)
            return child;
        if (auto *found = findButtonByText(child, text))
            return found;
    }
    return nullptr;
}

QQuickItem *findLabelByText(QQuickItem *from, const QString &text)
{
    for (auto *child : from->childItems()) {
        const QVariant value = child->property("text");
        if (value.isValid() && value.toString() == text
            && child->metaObject()->indexOfSignal("clicked()") < 0)
            return child;
        if (auto *found = findLabelByText(child, text))
            return found;
    }
    return nullptr;
}

QQuickItem *findItemByText(QQuickItem *from, const QString &text)
{
    for (auto *child : from->childItems()) {
        const QVariant value = child->property("text");
        if (value.isValid() && value.toString() == text)
            return child;
        if (auto *found = findItemByText(child, text))
            return found;
    }
    return nullptr;
}

QList<QQuickItem *> visibleItems(QQuickItem *from, const QString &name)
{
    QList<QQuickItem *> found;
    for (auto *child : from->childItems()) {
        if (child->objectName() == name && child->isVisible())
            found.append(child);
        found += visibleItems(child, name);
    }
    return found;
}

void clearFocus(QQuickWindow *window)
{
    // A spin box keeps focus when only its inner text field lets go.
    for (auto *item = window->activeFocusItem(); item && item->parentItem();
         item = item->parentItem())
        item->setFocus(false);
    QTRY_VERIFY_WITH_TIMEOUT(!window->property("typing").toBool(), 1000);
}

QJsonObject memoryEvent(const QJsonObject &forest, bool loading = false, const QString &error = {})
{
    return QJsonObject{{QStringLiteral("forest"), forest},
                       {QStringLiteral("loaded"), true},
                       {QStringLiteral("loading"), loading},
                       {QStringLiteral("error"), error}};
}

QJsonObject emptyForest()
{
    return parse(R"({"scope_catalog":[{"id":"scope-all","scope_type":"everywhere"}],"trees":[],"tombstones":[]})");
}

} // namespace

class WindowTests : public QObject {
    Q_OBJECT

private slots:
    void initTestCase() { QQuickStyle::setStyle("Material"); }

    void dictionaryAddSavesTheWrongFormWithTheWord() {
        QTemporaryDir dir;
        WindowFixture ui(dir.path());
        ui.service.handler = [&](const QString &command, const QJsonObject &, Reply reply) {
            if (command == QLatin1String("memory_get"))
                ui.service.publish(QStringLiteral("memory"), memoryEvent(emptyForest()));
            else if (command == QLatin1String("memory_create")) {
                const QJsonObject forest = parse(R"({
                    "scope_catalog":[{"id":"scope-all","scope_type":"everywhere"}],
                    "trees":[{"node":{"id":"m-new","canonical_words":"Quorvyn","description":"",
                        "state":"active","kind":"term","origin":"manual","learning_enabled":true,
                        "created_at":"2020-05-01T09:00:00Z","scopes":[]},
                        "aliases":[{"id":"a-new","heard_form":"Corvin","state":"active"}],"children":[]}],
                    "dictionary_metadata":{"terms":[{"object_id":"m-new","categories":["other"],"usage_count":0}]},
                    "tombstones":[]})");
                ui.service.publish(QStringLiteral("memory"), memoryEvent(forest));
            }
            return replyOk(reply);
        };
        QVERIFY(ui.open(stateWithSettings({})));
        ui.window->setProperty("page", 4);
        QTRY_VERIFY_WITH_TIMEOUT(!ui.models.dictionaryModel()->loading()
                                     && ui.models.dictionaryModel()->loaded(),
                                 2000);

        auto *word = item(ui.window->contentItem(), QStringLiteral("dictionaryWordField"));
        auto *wrongForm = item(ui.window->contentItem(), QStringLiteral("dictionaryAliasField"));
        auto *submit = item(ui.window->contentItem(), QStringLiteral("dictionarySubmitButton"));
        QVERIFY(word && wrongForm && submit);
        QTRY_VERIFY_WITH_TIMEOUT(wrongForm->isVisible(), 2000);
        word->setProperty("text", QStringLiteral("Quorvyn"));
        wrongForm->setProperty("text", QStringLiteral("Corvin"));
        QVERIFY(QMetaObject::invokeMethod(submit, "clicked"));

        QTRY_VERIFY_WITH_TIMEOUT(ui.service.count(QStringLiteral("memory_create")) == 1, 2000);
        const QJsonObject created = ui.service.lastParams(QStringLiteral("memory_create"));
        QCOMPARE(created.value(QStringLiteral("canonicalWords")).toString(), QStringLiteral("Quorvyn"));
        QCOMPARE(created.value(QStringLiteral("heardForm")).toString(), QStringLiteral("Corvin"));
        QTRY_COMPARE_WITH_TIMEOUT(wrongForm->property("text").toString(), QString(), 2000);
        QTRY_COMPARE_WITH_TIMEOUT(word->property("text").toString(), QString(), 2000);
    }

    void unsavedLearningChangeReturnsTheSwitch_data() {
        QTest::addColumn<QString>("refusal");

        QTest::newRow("the server refuses") << "boom";
        QTest::newRow("the server answers with the old value") << QString();
    }

    void unsavedLearningChangeReturnsTheSwitch() {
        QFETCH(QString, refusal);

        QTemporaryDir dir;
        WindowFixture ui(dir.path());
        const QJsonObject forest = parse(R"({
            "scope_catalog":[{"id":"scope-all","scope_type":"everywhere"}],
            "trees":[{"node":{"id":"m1","canonical_words":"Quorvyn","state":"active","kind":"term",
                "learning_enabled":true,"scopes":[]},"aliases":[],"children":[]}],
            "tombstones":[]})");
        ui.service.handler = [&](const QString &command, const QJsonObject &, Reply reply) {
            if (command == QLatin1String("memory_get")) {
                ui.service.publish(QStringLiteral("memory"), memoryEvent(forest));
            } else if (command == QLatin1String("memory_set_learning")) {
                ui.service.publish(QStringLiteral("memory"), memoryEvent(forest, false, refusal));
                if (!refusal.isEmpty())
                    return replyFail(reply, refusal);
            }
            return replyOk(reply);
        };
        QVERIFY(ui.open(stateWithSettings({})));
        ui.window->setProperty("page", 5);
        QTRY_VERIFY_WITH_TIMEOUT(ui.models.memoryModel()->loaded()
                                     && !ui.models.memoryModel()->loading(),
                                 2000);
        auto *page = item(ui.window->contentItem(), QStringLiteral("memoryPage"));
        QVERIFY(page);
        QQuickItem *learning = nullptr;
        QTRY_VERIFY_WITH_TIMEOUT((learning = item(page, QStringLiteral("memoryLearningSwitch")))
                                     && learning->width() > 0 && learning->isEnabled(),
                                 2000);
        QVERIFY(learning->property("checked").toBool());

        for (int press = 1; press <= 2; ++press) {
            const QPointF middle(learning->width() / 2, learning->height() / 2);
            QTest::mouseClick(ui.window, Qt::LeftButton, Qt::NoModifier,
                              learning->mapToScene(middle).toPoint());
            QTRY_COMPARE_WITH_TIMEOUT(ui.service.count(QStringLiteral("memory_set_learning")), press, 2000);
            QCOMPARE(ui.service.lastParams(QStringLiteral("memory_set_learning"))
                         .value(QStringLiteral("learningEnabled")).toBool(true),
                     false);
            QTRY_VERIFY_WITH_TIMEOUT(!ui.models.memoryModel()->loading(), 2000);
            QTRY_VERIFY_WITH_TIMEOUT(learning->property("checked").toBool(), 2000);
        }
    }

    void removingAWrongFormKeepsTheTypedOne() {
        QTemporaryDir dir;
        WindowFixture ui(dir.path());
        ui.service.handler = [&](const QString &command, const QJsonObject &, Reply reply) {
            if (command == QLatin1String("memory_get") || command == QLatin1String("memory_delete_alias"))
                ui.service.publish(QStringLiteral("memory"), memoryEvent(emptyForest()));
            return replyOk(reply);
        };
        QVERIFY(ui.open(stateWithSettings({})));
        ui.window->setProperty("page", 4);
        QTRY_VERIFY_WITH_TIMEOUT(!ui.models.dictionaryModel()->loading(), 2000);
        auto *form = item(ui.window->contentItem(), QStringLiteral("dictionaryPage"));
        auto *wrongForm = item(ui.window->contentItem(), QStringLiteral("dictionaryAliasField"));
        QVERIFY(form && wrongForm);
        const QVariantMap saved{
            {QStringLiteral("id"), QStringLiteral("m1")},
            {QStringLiteral("canonicalWords"), QStringLiteral("Quorvyn")},
        };
        QVERIFY(QMetaObject::invokeMethod(form, "beginEdit", Q_ARG(QVariant, saved)));
        wrongForm->setProperty("text", QStringLiteral("half typed"));

        QSignalSpy finished(ui.models.dictionaryModel(), &kivi::ui::DictionaryModel::requestFinished);
        QVERIFY(QMetaObject::invokeMethod(form, "removeAlias", Q_ARG(QVariant, QStringLiteral("a1"))));
        QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, 2000);
        QCOMPARE(wrongForm->property("text").toString(), QStringLiteral("half typed"));
    }

    void aSaveReplyKeepsTheWordOpenedMeanwhile_data() {
        QTest::addColumn<QString>("savedId");

        QTest::newRow("an edited word") << "m1";
        QTest::newRow("a new word") << QString();
    }

    void aSaveReplyKeepsTheWordOpenedMeanwhile() {
        QFETCH(QString, savedId);

        QTemporaryDir dir;
        WindowFixture ui(dir.path());
        ui.service.handler = [&](const QString &command, const QJsonObject &, Reply reply) {
            if (command == QLatin1String("memory_update") || command == QLatin1String("memory_create")) {
                ui.service.hold(std::move(reply));
                return true;
            }
            if (command == QLatin1String("memory_get"))
                ui.service.publish(QStringLiteral("memory"), memoryEvent(emptyForest()));
            return replyOk(reply);
        };
        QVERIFY(ui.open(stateWithSettings({})));
        ui.window->setProperty("page", 4);
        QTRY_VERIFY_WITH_TIMEOUT(!ui.models.dictionaryModel()->loading(), 2000);
        auto *form = item(ui.window->contentItem(), QStringLiteral("dictionaryPage"));
        auto *word = item(ui.window->contentItem(), QStringLiteral("dictionaryWordField"));
        QVERIFY(form && word);

        if (savedId.isEmpty())
            word->setProperty("text", QStringLiteral("Quorvyn"));
        else
            QVERIFY(QMetaObject::invokeMethod(
                form, "beginEdit",
                Q_ARG(QVariant, QVariantMap({{"id", savedId}, {"canonicalWords", "Quorvyn"}}))));
        QVERIFY(QMetaObject::invokeMethod(form, "submitForm"));
        QTRY_COMPARE_WITH_TIMEOUT(ui.service.held.size(), 1, 2000);
        QVERIFY(QMetaObject::invokeMethod(
            form, "beginEdit", Q_ARG(QVariant, QVariantMap({{"id", "m2"}, {"canonicalWords", "Nimbu"}}))));

        QSignalSpy finished(ui.models.dictionaryModel(), &kivi::ui::DictionaryModel::requestFinished);
        ui.service.releaseAll();
        QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, 2000);
        QCOMPARE(form->property("editingId").toString(), QStringLiteral("m2"));
        QCOMPARE(word->property("text").toString(), QStringLiteral("Nimbu"));
    }

    void supersededSaveReplyKeepsPendingForm() {
        QTemporaryDir dir;
        WindowFixture ui(dir.path());
        ui.service.handler = [&](const QString &command, const QJsonObject &, Reply reply) {
            if (command == QLatin1String("shortcuts_update")) {
                ui.service.hold(std::move(reply));
                return true;
            }
            if (command == QLatin1String("shortcuts_list"))
                ui.service.publish(QStringLiteral("shortcuts"), parse(kShortcutListEvent));
            return replyOk(reply);
        };
        QVERIFY(ui.open(stateWithSettings({})));
        ui.window->setProperty("page", 3);
        QTRY_VERIFY_WITH_TIMEOUT(!ui.models.shortcutsModel()->loading(), 4000);

        auto *form = item(ui.window->contentItem(), QStringLiteral("shortcutsPage"));
        QVERIFY(form);
        const QVariantMap saved{
            {QStringLiteral("id"), QStringLiteral("item-1")},
            {QStringLiteral("trigger"), QStringLiteral("my sign off")},
            {QStringLiteral("replacement"), QStringLiteral("Regards")},
        };
        QVERIFY(QMetaObject::invokeMethod(form, "beginEdit", Q_ARG(QVariant, saved)));
        QVERIFY(QMetaObject::invokeMethod(form, "submitForm"));
        QTRY_COMPARE_WITH_TIMEOUT(ui.service.held.size(), 1, 2000);
        QVERIFY(QMetaObject::invokeMethod(form, "submitForm"));
        QTRY_COMPARE_WITH_TIMEOUT(ui.service.held.size(), 2, 2000);

        QSignalSpy finished(ui.models.shortcutsModel(), &kivi::ui::ShortcutsModel::requestFinished);
        ui.service.releaseOne(0);
        QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, 4000);
        QCOMPARE(form->property("editingId").toString(), QStringLiteral("item-1"));

        ui.service.releaseAll();
        QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 2, 4000);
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

        QTemporaryDir dir;
        WindowFixture ui(dir.path());
        ui.service.handler = [&](const QString &command, const QJsonObject &, Reply reply) {
            const bool accepted = status == 200;
            if (command == QLatin1String("shortcuts_update") || command == QLatin1String("memory_update")
                || command == QLatin1String("memory_add_alias")) {
                ui.service.hold(std::move(reply), accepted, {}, accepted ? QString() : QStringLiteral("refused"));
                return true;
            }
            if (command == QLatin1String("shortcuts_list")) {
                QJsonObject event = parse(kShortcutListEvent);
                event.insert(QStringLiteral("error"), accepted ? QString() : QStringLiteral("refused"));
                ui.service.publish(QStringLiteral("shortcuts"), event);
            } else if (command == QLatin1String("memory_get")) {
                ui.service.publish(QStringLiteral("memory"),
                                   memoryEvent(emptyForest(), false, accepted ? QString() : QStringLiteral("refused")));
            }
            if (!accepted && (command == QLatin1String("shortcuts_list") || command == QLatin1String("memory_get")))
                return replyFail(reply, QStringLiteral("refused"));
            return replyOk(reply);
        };
        QVERIFY(ui.open(stateWithSettings({})));
        ui.window->setProperty("page", page);
        auto loading = [&] {
            return page == 3 ? ui.models.shortcutsModel()->loading() : ui.models.dictionaryModel()->loading();
        };
        QTRY_VERIFY_WITH_TIMEOUT(!loading(), 4000);

        auto *form = item(ui.window->contentItem(), pageName);
        auto *wrongForm = item(ui.window->contentItem(), QStringLiteral("dictionaryAliasField"));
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
        QTRY_COMPARE_WITH_TIMEOUT(ui.service.held.size(), 1, 2000);

        ui.window->setProperty("page", 0);
        ui.window->setProperty("page", page);
        QTRY_VERIFY_WITH_TIMEOUT(!loading(), 4000);
        QCOMPARE(form->property("editingId").toString(), QStringLiteral("item-1"));
        if (action == QLatin1String("addAlias"))
            QCOMPARE(wrongForm->property("text").toString(), QStringLiteral("Corvin"));

        ui.service.releaseAll();
        const bool accepted = status == 200;
        auto error = [&] {
            return page == 3 ? ui.models.shortcutsModel()->error() : ui.models.dictionaryModel()->error();
        };
        QTRY_COMPARE_WITH_TIMEOUT(error().isEmpty(), accepted, 2000);
        QTest::qWait(100);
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
        WindowFixture ui(dir.path());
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
            {QStringLiteral("voiceSendTrigger"), QStringLiteral("Send now")},
            {QStringLiteral("voiceSendAutoStop"), false},
            {QStringLiteral("voiceSendPressEnter"), false},
            {QStringLiteral("voiceSendAllowTerminals"), true},
            {QStringLiteral("voiceSendAllowUnverifiedFocus"), true},
            {QStringLiteral("screenContext"), true},
            {QStringLiteral("clipboardHistory"), true},
            {QStringLiteral("retainFailedTakeAudio"), false},
            {QStringLiteral("audioWhenDictating"), QStringLiteral("keepPlaying")},
        };
        auto *settingsModel = ui.models.settingsModel();
        auto *accountModel = ui.models.accountModel();
        QVERIFY(ui.open(stateWithSettings(settings, false)));
        QCOMPARE(settingsModel->languageHint(), QStringLiteral("hi-IN"));
        QCOMPARE(settingsModel->autoPaste(), false);
        QVERIFY(settingsModel->voiceSendEnabled());
        QCOMPARE(settingsModel->voiceSendTrigger(), QStringLiteral("Send now"));
        QVERIFY(!settingsModel->voiceSendAutoStop());
        QVERIFY(!settingsModel->voiceSendPressEnter());
        QVERIFY(settingsModel->voiceSendAllowTerminals());
        QVERIFY(settingsModel->voiceSendAllowUnverifiedFocus());
        QVERIFY(settingsModel->screenContext());
        QVERIFY(settingsModel->clipboardHistory());
        QVERIFY(!settingsModel->retainFailedTakeAudio());
        QCOMPARE(settingsModel->appearance(), QStringLiteral("light"));
        QVERIFY(settingsModel->incognito());
        QCOMPARE(settingsModel->idleTimeoutSecs(), 300);
        QCOMPARE(settingsModel->pillVisibility(), QStringLiteral("auto"));
        QCOMPARE(settingsModel->pillPosition(), QStringLiteral("top"));
        QVERIFY(qFuzzyCompare(settingsModel->pillScale(), 1.5));
        QCOMPARE(settingsModel->sounds(), false);
        QCOMPARE(settingsModel->audioWhenDictating(), QStringLiteral("keepPlaying"));
        QVERIFY(!accountModel->signedIn());
        QCOMPARE(ui.models.usageModel()->planUsage().value(QStringLiteral("loaded")).toBool(), false);

        QQuickWindow *window = ui.window;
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
        QCOMPARE(settingsModel->voiceSendTrigger(), QStringLiteral("Send now"));
        settingsModel->setVoiceSendTrigger(QStringLiteral("!!!"));
        QCOMPARE(settingsModel->voiceSendTrigger(), QStringLiteral("Send now"));
        window->setProperty("page", 0);
        voiceTriggerField->setFocus(false);
        clearFocus(window);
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

        QQmlComponent pillComponent(&ui.engine, QUrl(QStringLiteral("qrc:/Pill.qml")));
        QScopedPointer<QObject> pillObject(pillComponent.create(ui.engine.rootContext()));
        QVERIFY2(pillObject, qPrintable(pillComponent.errorString()));

        auto *help = window->findChild<QObject *>(QStringLiteral("help"));
        QVERIFY(help);
        QTest::keyClick(window, '?');
        QTRY_VERIFY_WITH_TIMEOUT(help->property("opened").toBool(), 1000);
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY_WITH_TIMEOUT(!help->property("visible").toBool(), 1000);
    }

    void signOutClearsAccountForms() {
        QTemporaryDir dir;
        WindowFixture ui(dir.path());
        ui.service.handler = [&](const QString &command, const QJsonObject &, Reply reply) {
            if (command == QLatin1String("sign_out"))
                ui.emitState(state(false));
            return replyOk(reply);
        };
        QVERIFY(ui.open(stateWithSettings({})));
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
            QVERIFY2(!item(ui.window->contentItem(), name)->property("text").toString().isEmpty(),
                     qPrintable(name));
        ui.models.accountModel()->signOut();
        QTRY_VERIFY_WITH_TIMEOUT(!ui.models.accountModel()->signedIn(), 2000);
        for (const QString &name : fields)
            QCOMPARE(item(ui.window->contentItem(), name)->property("text").toString(), QString());
        QCOMPARE(shortcuts->property("editingId").toString(), QString());
        QCOMPARE(dictionary->property("editingId").toString(), QString());
    }

    void primaryButtonUsesThemeColors() {
        QTemporaryDir dir;
        kivi::ui::Theme theme(dir.path(), nullptr);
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
        QTemporaryDir dir;
        WindowFixture ui(dir.path(), Service::Mode::Down);
        auto status = [&] { return item(ui.window->contentItem(), QStringLiteral("serviceStatus")); };
        QVERIFY(ui.open(state(false)));
        QVERIFY(status());
        QVERIFY(status()->isVisible());
        QCOMPARE(status()->property("text").toString(), QStringLiteral("Starting the Kivi service…"));
        ui.service.client.keepServiceRunning([] { return false; }, 200);
        ui.service.client.connectToService();
        QTRY_COMPARE_WITH_TIMEOUT(status()->property("text").toString(),
                                  QStringLiteral("The Kivi service could not be started. Trying again…"), 2000);
        QVERIFY(ui.service.listen());
        QTRY_VERIFY_WITH_TIMEOUT(ui.models.serviceLink()->connected(), 2500);
        QTRY_VERIFY_WITH_TIMEOUT(!status()->isVisible(), 2000);
        QVERIFY(!ui.models.serviceLink()->serviceFailed());
    }

    void microphoneListFailureIsShown() {
        QTemporaryDir profileDir;
        const QString dir = profileDir.path();
        const QString mode = dir + "/mode";
        QVERIFY(write(mode, "down"));
        QVERIFY(writeExecutable(dir + "/pactl",
                                "#!/bin/bash\n"
                                "case $(<'" + mode.toUtf8() + "') in\n"
                                "down) echo 'Connection failure: Connection refused' >&2; exit 1 ;;\n"
                                "nomic) [[ $1 == -f ]] && echo '[{\"name\":\"sink.monitor\"}]'; exit 0 ;;\n"
                                "halfway) [[ $1 == -f ]] && echo '[]' && exit 0; exit 1 ;;\n"
                                "mic) [[ $1 == -f ]] && echo '[{\"name\":\"usb\",\"description\":\"USB mic\"}]'; exit 0 ;;\n"
                                "esac\n"));
        ScopedEnv path("PATH", (dir + ":" + qEnvironmentVariable("PATH")).toUtf8());
        WindowFixture ui(dir);
        QVERIFY(ui.open(state(false)));
        ui.window->setProperty("page", 2);
        QQuickItem *error = item(ui.window->contentItem(), QStringLiteral("microphoneListError"));
        QVERIFY(error);
        QTRY_VERIFY_WITH_TIMEOUT(error->isVisible(), 2000);
        QCOMPARE(error->property("text").toString(), QStringLiteral("Could not read the microphone list."));

        auto refreshed = [&] {
            QSignalSpy listed(ui.models.settingsModel(), &kivi::ui::SettingsModel::changed);
            ui.models.settingsModel()->refreshAudioDevices();
            QTRY_VERIFY_WITH_TIMEOUT(!listed.isEmpty(), 2000);
        };
        QVERIFY(write(mode, "mic"));
        refreshed();
        QCOMPARE(ui.models.settingsModel()->audioDevices().size(), 2);
        QTRY_VERIFY_WITH_TIMEOUT(!error->isVisible(), 2000);

        QVERIFY(write(mode, "down"));
        refreshed();
        QTRY_VERIFY_WITH_TIMEOUT(error->isVisible(), 2000);

        QVERIFY(write(mode, "nomic"));
        refreshed();
        QCOMPARE(ui.models.settingsModel()->audioDevices().size(), 1);
        QTRY_VERIFY_WITH_TIMEOUT(!error->isVisible(), 2000);

        QVERIFY(write(mode, "halfway"));
        refreshed();
        QVERIFY(!ui.models.settingsModel()->audioDevicesFailed());
    }

    void focusedControlsKeepKeyboardInput() {
        QTemporaryDir dir;
        WindowFixture ui(dir.path());
        QVERIFY(ui.open(stateWithSettings({})));
        QQuickWindow *window = ui.window;
        window->setProperty("page", 2);

        const QStringList editingControls{
            "languageBox", "styleBox", "appearanceBox", "audioWhenDictatingBox", "microphoneBox",
            "pillVisibilityBox", "pillPositionBox", "pillSizeSlider", "idleTimeoutSpin",
            "voiceSendTriggerField"};
        for (const QString &name : editingControls) {
            window->setProperty("page", 2);
            QTRY_COMPARE_WITH_TIMEOUT(window->property("page").toInt(), 2, 1000);
            auto *control = item(window->contentItem(), name);
            QVERIFY2(control, qPrintable(name));
            control->forceActiveFocus(Qt::TabFocusReason);
            QVERIFY2(control->hasActiveFocus(), qPrintable(name));
            QTRY_VERIFY_WITH_TIMEOUT(window->property("typing").toBool(), 1000);
            QTest::keyClick(window, '1');
            QTest::qWait(80);
            QVERIFY2(window->property("page").toInt() == 2, qPrintable("1 left Settings from " + name));
            clearFocus(window);
        }

        const QStringList spaceOnlyControls{
            "autoPasteSwitch", "voiceSendSwitch", "voiceSendAutoStopSwitch", "voiceSendPressEnterSwitch",
            "voiceSendAllowTerminalsSwitch", "voiceSendAllowUnverifiedFocusSwitch", "screenContextSwitch",
            "incognitoSwitch", "soundsSwitch", "clipboardHistorySwitch", "retainFailedTakeAudioSwitch"};
        for (const QString &name : spaceOnlyControls) {
            window->setProperty("page", 2);
            QTRY_COMPARE_WITH_TIMEOUT(window->property("page").toInt(), 2, 1000);
            auto *control = item(window->contentItem(), name);
            QVERIFY2(control, qPrintable(name));
            control->forceActiveFocus(Qt::TabFocusReason);
            QVERIFY2(control->hasActiveFocus(), qPrintable(name));
            QVERIFY2(!window->property("typing").toBool(), qPrintable(name));

            const bool before = control->property("checked").toBool();
            QTest::keyClick(window, Qt::Key_Space);
            QTRY_VERIFY_WITH_TIMEOUT(control->property("checked").toBool() != before, 1000);
            QTest::qWait(80);
            QVERIFY2(!ui.service.commands().contains(QStringLiteral("start")),
                     qPrintable("Space on " + name + " started the microphone"));
            QCOMPARE(window->property("page").toInt(), 2);

            QTest::keyClick(window, '1');
            QTRY_COMPARE_WITH_TIMEOUT(window->property("page").toInt(), 0, 1000);
            window->setProperty("page", 2);
            QTRY_COMPARE_WITH_TIMEOUT(window->property("page").toInt(), 2, 1000);
            clearFocus(window);
        }

        const int startsBefore = ui.service.count(QStringLiteral("start"));
        window->setProperty("page", 2);
        QTRY_COMPARE_WITH_TIMEOUT(window->property("page").toInt(), 2, 1000);
        auto *button = item(window->contentItem(), QStringLiteral("planRefreshButton"));
        QVERIFY(button);
        ui.service.publish(QStringLiteral("usage"), QJsonObject{{QStringLiteral("loading"), false}});
        QTRY_VERIFY_WITH_TIMEOUT(button->isEnabled(), 1000);
        button->forceActiveFocus(Qt::OtherFocusReason);
        QVERIFY(button->hasActiveFocus());
        QVERIFY(!window->property("typing").toBool());
        QTest::keyClick(window, '1');
        QTRY_COMPARE_WITH_TIMEOUT(window->property("page").toInt(), 0, 1000);
        QCOMPARE(ui.service.count(QStringLiteral("start")), startsBefore);
    }

    void emailCodeAddressCanBeCorrected() {
        QTemporaryDir dir;
        WindowFixture ui(dir.path());
        ui.service.handler = [&](const QString &command, const QJsonObject &params, Reply reply) {
            if (command == QLatin1String("otp_request")) {
                const QString email = params.value(QStringLiteral("email")).toString();
                QTimer::singleShot(0, &ui.service.client, [&ui, email] {
                    QJsonObject pending = state(false);
                    pending.insert(QStringLiteral("pendingEmail"), email);
                    pending.insert(QStringLiteral("busy"), true);
                    ui.emitState(pending);
                    QTimer::singleShot(0, &ui.service.client, [&ui, email] {
                        QJsonObject sent = state(false);
                        sent.insert(QStringLiteral("pendingEmail"), email);
                        sent.insert(QStringLiteral("otpSent"), true);
                        ui.emitState(sent);
                    });
                });
            }
            return replyOk(reply);
        };
        QVERIFY(ui.open(state(false)));
        auto *email = item(ui.window->contentItem(), "emailField");
        auto *code = item(ui.window->contentItem(), "codeField");
        auto *send = item(ui.window->contentItem(), "signInButton");
        QVERIFY(email && code && send);
        auto *page = ancestorWithProperty(email, "usePassword");
        QVERIFY(page);
        page->setProperty("usePassword", false);

        email->setProperty("text", QStringLiteral("typo@example.com"));
        email->forceActiveFocus(Qt::OtherFocusReason);
        QTest::keyClick(ui.window, Qt::Key_Return);
        QTRY_VERIFY_WITH_TIMEOUT(ui.service.count(QStringLiteral("otp_request")) == 1, 2000);
        QTRY_VERIFY_WITH_TIMEOUT(ui.models.accountModel()->otpSent(), 2000);
        QTRY_VERIFY_WITH_TIMEOUT(!send->isVisible(), 1000);
        QVERIFY(code->isVisible());

        email->setProperty("text", QStringLiteral("right@example.com"));
        QTRY_VERIFY_WITH_TIMEOUT(send->isVisible(), 1000);
        QCOMPARE(send->property("text").toString(), QStringLiteral("Send code"));
        email->forceActiveFocus(Qt::OtherFocusReason);
        QTest::keyClick(ui.window, Qt::Key_Return);
        QTRY_VERIFY_WITH_TIMEOUT(ui.service.count(QStringLiteral("otp_request")) == 2, 2000);
        QCOMPARE(ui.service.lastParams(QStringLiteral("otp_request")).value(QStringLiteral("email")).toString(),
                 QStringLiteral("right@example.com"));
        QTRY_VERIFY_WITH_TIMEOUT(ui.models.accountModel()->otpSent(), 2000);
        QTRY_VERIFY_WITH_TIMEOUT(!send->isVisible(), 1000);

        email->forceActiveFocus(Qt::OtherFocusReason);
        QTest::keyClick(ui.window, Qt::Key_Return);
        QTest::qWait(100);
        QCOMPARE(ui.service.count(QStringLiteral("otp_request")), 2);
        QTRY_VERIFY_WITH_TIMEOUT(code->hasActiveFocus(), 1000);
    }

    void tabLeavesShortcutReplacementBox() {
        QTemporaryDir dir;
        WindowFixture ui(dir.path());
        ui.service.handler = [&](const QString &command, const QJsonObject &, Reply reply) {
            if (command == QLatin1String("shortcuts_list"))
                ui.service.publish(QStringLiteral("shortcuts"), parse(kShortcutListEvent));
            return replyOk(reply);
        };
        QVERIFY(ui.open(stateWithSettings({})));
        ui.window->setProperty("page", 3);
        QTRY_VERIFY_WITH_TIMEOUT(!ui.models.shortcutsModel()->loading(), 2000);
        auto *trigger = item(ui.window->contentItem(), "shortcutTriggerField");
        auto *replacement = item(ui.window->contentItem(), "shortcutReplacementField");
        auto *description = item(ui.window->contentItem(), "shortcutDescriptionField");
        QVERIFY(trigger && replacement && description);
        replacement->setProperty("text", QStringLiteral("Regards"));
        replacement->forceActiveFocus(Qt::TabFocusReason);
        QVERIFY(replacement->hasActiveFocus());
        QTest::keyClick(ui.window, Qt::Key_Tab);
        QTRY_VERIFY_WITH_TIMEOUT(!replacement->hasActiveFocus(), 1000);
        QVERIFY(description->hasActiveFocus());
        QCOMPARE(replacement->property("text").toString(), QStringLiteral("Regards"));

        replacement->forceActiveFocus(Qt::TabFocusReason);
        QTest::keyClick(ui.window, Qt::Key_Backtab, Qt::ShiftModifier);
        QTRY_VERIFY_WITH_TIMEOUT(!replacement->hasActiveFocus(), 1000);
        QVERIFY(trigger->hasActiveFocus());
        QCOMPARE(replacement->property("text").toString(), QStringLiteral("Regards"));
    }

    void confirmRequestReplacesDialogFlags() {
        QTemporaryDir dir;
        WindowFixture ui(dir.path());
        QVERIFY(ui.open(stateWithSettings({})));
        ui.service.publish(QStringLiteral("history"),
                           QJsonObject{{QStringLiteral("items"),
                                        QJsonArray{QJsonObject{{QStringLiteral("id"), QStringLiteral("t1")},
                                                               {QStringLiteral("formatted_text"),
                                                                QStringLiteral("Hello")},
                                                               {QStringLiteral("app_name"), QStringLiteral("App")},
                                                               {QStringLiteral("created_at"),
                                                                QStringLiteral("2020-01-01T10:00:00Z")},
                                                               {QStringLiteral("canRead"), true},
                                                               {QStringLiteral("canRetry"), false}}}}});
        ui.window->setProperty("page", 1);
        QTRY_COMPARE_WITH_TIMEOUT(ui.window->property("page").toInt(), 1, 1000);
        QQuickItem *remove = nullptr;
        QTRY_VERIFY_WITH_TIMEOUT(
            (remove = findButtonByText(ui.window->contentItem(), QStringLiteral("Delete"))) != nullptr, 2000);
        QVERIFY(QMetaObject::invokeMethod(remove, "clicked"));
        auto *dialog = ui.window->findChild<QObject *>(QStringLiteral("confirmDialog"));
        QVERIFY(dialog);
        QTRY_VERIFY_WITH_TIMEOUT(dialog->property("visible").toBool(), 1000);
        QCOMPARE(dialog->property("title").toString(), QStringLiteral("Delete this dictation?"));
        auto *content = dialog->property("contentItem").value<QQuickItem *>();
        QVERIFY(content);
        auto *body = findLabelByText(content, QStringLiteral("This removes the dictation from this computer."));
        QVERIFY(body);
        auto *accept = findButtonByText(content, QStringLiteral("Delete dictation"));
        QVERIFY(accept);
        ui.service.publish(QStringLiteral("history"),
                           QJsonObject{{QStringLiteral("items"),
                                        QJsonArray{QJsonObject{{QStringLiteral("id"), QStringLiteral("t2")},
                                                               {QStringLiteral("formatted_text"),
                                                                QStringLiteral("Later")},
                                                               {QStringLiteral("app_name"), QStringLiteral("App")},
                                                               {QStringLiteral("created_at"),
                                                                QStringLiteral("2020-01-02T10:00:00Z")},
                                                               {QStringLiteral("canRead"), true},
                                                               {QStringLiteral("canRetry"), false}}}}});
        QTRY_VERIFY_WITH_TIMEOUT(findItemByText(ui.window->contentItem(), QStringLiteral("Later")) != nullptr, 2000);
        QVERIFY(QMetaObject::invokeMethod(accept, "clicked"));
        QTRY_VERIFY_WITH_TIMEOUT(ui.service.count(QStringLiteral("history_delete")) == 1, 2000);
        QCOMPARE(ui.service.lastParams(QStringLiteral("history_delete")).value(QStringLiteral("takeId")).toString(),
                 QStringLiteral("t1"));
        QTRY_VERIFY_WITH_TIMEOUT(!dialog->property("visible").toBool(), 1000);

        auto *clear = findButtonByText(ui.window->contentItem(), QStringLiteral("Clear history"));
        QVERIFY(clear);
        QVERIFY(QMetaObject::invokeMethod(clear, "clicked"));
        QTRY_VERIFY_WITH_TIMEOUT(dialog->property("visible").toBool(), 1000);
        QCOMPARE(dialog->property("title").toString(), QStringLiteral("Clear all history?"));
        auto *cancel = findButtonByText(dialog->property("contentItem").value<QQuickItem *>(),
                                        QStringLiteral("Cancel"));
        QVERIFY(cancel);
        QVERIFY(QMetaObject::invokeMethod(cancel, "clicked"));
        QTRY_VERIFY_WITH_TIMEOUT(!dialog->property("visible").toBool(), 1000);
        QTest::qWait(50);
        QCOMPARE(ui.service.count(QStringLiteral("history_clear")), 0);
    }

    void acceptedConfirmKeepsItsTextUntilClosed() {
        QTemporaryDir dir;
        WindowFixture ui(dir.path());
        QVERIFY(ui.open(stateWithSettings({})));
        ui.service.publish(QStringLiteral("history"),
                           QJsonObject{{QStringLiteral("items"),
                                        QJsonArray{QJsonObject{{QStringLiteral("id"), QStringLiteral("t1")},
                                                               {QStringLiteral("formatted_text"),
                                                                QStringLiteral("Hello")},
                                                               {QStringLiteral("app_name"), QStringLiteral("App")},
                                                               {QStringLiteral("created_at"),
                                                                QStringLiteral("2020-01-01T10:00:00Z")},
                                                               {QStringLiteral("canRead"), true},
                                                               {QStringLiteral("canRetry"), false}}}}});
        ui.window->setProperty("page", 1);
        QQuickItem *remove = nullptr;
        QTRY_VERIFY_WITH_TIMEOUT(
            (remove = findButtonByText(ui.window->contentItem(), QStringLiteral("Delete"))) != nullptr, 2000);
        QVERIFY(QMetaObject::invokeMethod(remove, "clicked"));
        auto *dialog = ui.window->findChild<QObject *>(QStringLiteral("confirmDialog"));
        QVERIFY(dialog);
        QTRY_VERIFY_WITH_TIMEOUT(dialog->property("visible").toBool(), 1000);
        const QString title = QStringLiteral("Delete this dictation?");
        const QString body = QStringLiteral("This removes the dictation from this computer.");
        QCOMPARE(dialog->property("title").toString(), title);
        auto *content = dialog->property("contentItem").value<QQuickItem *>();
        QVERIFY(findLabelByText(content, body));

        QVERIFY(QMetaObject::invokeMethod(dialog, "accept"));
        QCOMPARE(dialog->property("title").toString(), title);
        QVERIFY(findLabelByText(content, body));
        QVERIFY(QMetaObject::invokeMethod(dialog, "accept"));
        QTRY_VERIFY_WITH_TIMEOUT(!dialog->property("visible").toBool(), 1000);
        QCOMPARE(ui.service.count(QStringLiteral("history_delete")), 1);
    }

    void dictatedAndCopiedTextIsShownAsWritten() {
        QTcpServer web;
        QVERIFY(web.listen(QHostAddress::LocalHost));
        QSignalSpy fetched(&web, &QTcpServer::newConnection);
        const auto markup = [&](const char *name) {
            return QStringLiteral("<b>%1</b><img src=\"http://127.0.0.1:%2/%1.png\">")
                .arg(QLatin1String(name))
                .arg(web.serverPort());
        };
        QTemporaryDir dir;
        WindowFixture ui(dir.path());
        ui.service.handler = [&](const QString &command, const QJsonObject &, Reply reply) {
            if (command == QLatin1String("clipboard_get"))
                ui.service.publish(
                    QStringLiteral("clipboard"),
                    QJsonObject{{QStringLiteral("enabled"), true},
                                {QStringLiteral("error"), markup("refused")},
                                {QStringLiteral("rows"),
                                 QJsonArray{QJsonObject{{QStringLiteral("id"), QStringLiteral("c1")},
                                                        {QStringLiteral("text"), markup("clip")}}}}});
            return replyOk(reply);
        };
        QJsonObject state = stateWithSettings({{QStringLiteral("clipboardHistory"), true}});
        state.insert(QStringLiteral("partial"), markup("partial"));
        state.insert(QStringLiteral("lastText"), markup("last"));
        state.insert(QStringLiteral("outputWarning"), markup("warning"));
        state.insert(QStringLiteral("error"), markup("error"));
        QVERIFY(ui.open(state));
        const auto take = [](const QString &id, const QString &status, const char *key, const QString &value) {
            return QJsonObject{{QStringLiteral("id"), id},
                               {QStringLiteral("status"), status},
                               {QLatin1String(key), value},
                               {QStringLiteral("app_name"), QString()},
                               {QStringLiteral("created_at"), QStringLiteral("2020-01-01T10:00:00Z")}};
        };
        QJsonObject named = take(QStringLiteral("t3"), QStringLiteral("complete"), "formatted_text",
                                 QStringLiteral("plain"));
        named.insert(QStringLiteral("app_name"), markup("app"));
        ui.service.publish(
            QStringLiteral("history"),
            QJsonObject{{QStringLiteral("items"),
                         QJsonArray{take(QStringLiteral("t1"), QStringLiteral("complete"), "formatted_text",
                                         markup("formatted")),
                                    take(QStringLiteral("t2"), QStringLiteral("rawOnly"), "raw_text",
                                         markup("raw")),
                                    named}}});

        const auto isPlain = [&](const QString &text) {
            QQuickItem *label = nullptr;
            const bool found = QTest::qWaitFor(
                [&] { return (label = findLabelByText(ui.window->contentItem(), text)) != nullptr; }, 2000);
            return found && label->property("textFormat").toInt() == Qt::PlainText;
        };
        for (const char *name : {"error", "partial", "last", "warning"})
            QVERIFY2(isPlain(markup(name)), name);
        ui.window->setProperty("page", 1);
        for (const char *name : {"formatted", "raw", "app"})
            QVERIFY2(isPlain(markup(name)), name);
        ui.window->setProperty("page", 7);
        for (const char *name : {"refused", "clip"})
            QVERIFY2(isPlain(markup(name)), name);
        QTest::qWait(300);
        QCOMPARE(fetched.count(), 0);
    }

    void outdatedBannerIsShown() {
        QTemporaryDir dir;
        WindowFixture ui(dir.path(), Service::Mode::Outdated);
        QVERIFY(ui.service.ready);
        QVERIFY(ui.open(stateWithSettings({})));
        auto *banner = item(ui.window->contentItem(), QStringLiteral("outdatedBanner"));
        QVERIFY(banner);
        QTRY_VERIFY_WITH_TIMEOUT(banner->isVisible(), 1000);
        QVERIFY(findLabelByText(banner,
                                QStringLiteral("Kivi was updated. Close this window and open it again.")));
        auto *status = item(ui.window->contentItem(), QStringLiteral("serviceStatus"));
        QVERIFY(status);
        QVERIFY(!status->isVisible());
        auto *starting = findItemByText(ui.window->contentItem(), QStringLiteral("starting service…"));
        QVERIFY(!starting || !starting->isVisible());
        auto *startingLong = findLabelByText(ui.window->contentItem(),
                                              QStringLiteral("Starting the Kivi service…"));
        QVERIFY(!startingLong || !startingLong->isVisible());
        const int before = ui.service.requests.size();
        ui.models.settingsModel()->setSounds(false);
        ui.models.historyModel()->refresh();
        ui.models.accountModel()->signOut();
        QTest::qWait(50);
        QCOMPARE(ui.service.requests.size(), before);
        ui.service.acceptCurrentProtocol();
        QTRY_VERIFY_WITH_TIMEOUT(!ui.service.client.outdated(), 3000);
        QTRY_VERIFY_WITH_TIMEOUT(!banner->isVisible(), 1000);
    }

    void settingsShowsDesktopJobsAndAsksAgain() {
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + QStringLiteral("/language"), "da\n"));
        WindowFixture ui(dir.path());
        QVERIFY(ui.open(stateWithSettings({})));
        ui.window->setProperty("page", 2);
        auto *section = item(ui.window->contentItem(), QStringLiteral("desktopSection"));
        QVERIFY(section);
        QVERIFY(!section->isVisible());

        ui.service.publish(QStringLiteral("desktop"), parse(R"({"jobs":[
            {"job":"pasting","ok":true,"detail":"Kivi can paste into the focused window.",
             "detailSource":"Kivi can paste into the focused window.","detailArgs":[],"bindings":[]},
            {"job":"shortcuts","ok":false,"detail":"Paste these lines into the sway config.",
             "detailSource":"Paste these lines into the sway config.","detailArgs":[],
             "bindings":["bindsym one","bindsym two"]}]})"));
        QTRY_VERIFY_WITH_TIMEOUT(section->isVisible(), 1000);
        QTRY_VERIFY_WITH_TIMEOUT(findLabelByText(section, QStringLiteral("Kivi kan indsætte i det aktive vindue.")),
                                 1000);
        QVERIFY(findLabelByText(section, QStringLiteral("Indsæt disse linjer i sway-konfigurationen.")));
        const QList<QQuickItem *> fields = visibleItems(section, QStringLiteral("desktopBindings"));
        QCOMPARE(fields.size(), 1);
        QQuickItem *lines = fields.first();
        QVERIFY(lines->property("readOnly").toBool());
        QVERIFY(lines->property("selectByMouse").toBool());
        QCOMPARE(lines->property("text").toString(), QStringLiteral("bindsym one\nbindsym two"));

        const QList<QQuickItem *> copies = visibleItems(section, QStringLiteral("desktopCopyButton"));
        QCOMPARE(copies.size(), 1);
        QVERIFY(QMetaObject::invokeMethod(copies.first(), "clicked"));
        QTRY_COMPARE_WITH_TIMEOUT(ui.service.lastParams(QStringLiteral("clipboard_copy"))
                                      .value(QStringLiteral("text")).toString(),
                                  QStringLiteral("bindsym one\nbindsym two"), 1000);

        auto *ask = item(section, QStringLiteral("desktopRequestAccess"));
        QVERIFY(ask);
        QVERIFY(ask->isVisible());
        QVERIFY(QMetaObject::invokeMethod(ask, "clicked"));
        QTRY_COMPARE_WITH_TIMEOUT(ui.service.count(QStringLiteral("desktop_request_access")), 1, 1000);

        ui.service.publish(QStringLiteral("desktop"), parse(R"({"jobs":[
            {"job":"pasting","ok":true,"detail":"Kivi can paste into the focused window.","bindings":[]}]})"));
        QTRY_VERIFY_WITH_TIMEOUT(!item(section, QStringLiteral("desktopRequestAccess"))->isVisible(), 1000);
    }

    void halfTypedTriggerSurvivesStateEvents() {
        QTemporaryDir dir;
        WindowFixture ui(dir.path());
        QVERIFY(ui.open(stateWithSettings({})));
        ui.window->setProperty("page", 2);
        auto *field = item(ui.window->contentItem(), "voiceSendTriggerField");
        QVERIFY(field);
        field->forceActiveFocus();
        field->setProperty("text", QStringLiteral("dispat"));

        QJsonObject dictating = stateWithSettings({});
        dictating.insert(QStringLiteral("phase"), QStringLiteral("listening"));
        ui.service.publish(QStringLiteral("state"), dictating);
        QTRY_COMPARE(ui.models.recordModel()->property("phase").toString(), QStringLiteral("listening"));
        QCOMPARE(field->property("text").toString(), QStringLiteral("dispat"));
    }

    void committedTriggerFieldFollowsTheService() {
        QTemporaryDir dir;
        WindowFixture ui(dir.path());
        QVERIFY(ui.open(stateWithSettings({})));
        ui.window->setProperty("page", 2);
        auto *field = item(ui.window->contentItem(), "voiceSendTriggerField");
        QVERIFY(field);
        field->forceActiveFocus();
        field->setProperty("text", QStringLiteral("dispatch"));
        QTest::keyClick(ui.window, Qt::Key_Return);
        QTRY_COMPARE(ui.service.count(QStringLiteral("settings_set")), 1);

        ui.service.publish(QStringLiteral("state"),
                           stateWithSettings({{QStringLiteral("voiceSendTrigger"), QStringLiteral("over")}}));
        QTRY_COMPARE(field->property("text").toString(), QStringLiteral("over"));
    }

    void refusedRuleStaysTypedWhileStylesReload() {
        QTemporaryDir dir;
        WindowFixture ui(dir.path());
        const auto styles = [](bool loading, const QString &error) {
            return QJsonObject{{QStringLiteral("snapshot"), QJsonObject()},
                               {QStringLiteral("loaded"), true},
                               {QStringLiteral("loading"), loading},
                               {QStringLiteral("error"), error}};
        };
        ui.service.handler = [&](const QString &command, const QJsonObject &, Reply reply) {
            if (command == QLatin1String("styles_get"))
                ui.service.publish(QStringLiteral("styles"), styles(false, QString()));
            if (command != QLatin1String("styles_save_rules"))
                return replyOk(reply);
            ui.service.publish(QStringLiteral("styles"), styles(true, QStringLiteral("rules changed")));
            return replyFail(reply, QStringLiteral("rules changed"));
        };
        QVERIFY(ui.open(stateWithSettings({})));
        ui.window->setProperty("page", 6);
        QTRY_VERIFY_WITH_TIMEOUT(ui.models.stylesModel()->loaded(), 2000);
        auto *field = item(ui.window->contentItem(), QStringLiteral("styleRuleField"));
        auto *add = item(ui.window->contentItem(), QStringLiteral("addStyleRuleButton"));
        QVERIFY(field && add);
        field->setProperty("text", QStringLiteral("Be brief"));
        QVERIFY(QMetaObject::invokeMethod(add, "clicked"));
        QTRY_COMPARE_WITH_TIMEOUT(ui.service.count(QStringLiteral("styles_save_rules")), 1, 2000);
        QTest::qWait(100);
        QVERIFY(!add->isEnabled());

        ui.service.publish(QStringLiteral("styles"), styles(false, QString()));
        QTRY_VERIFY_WITH_TIMEOUT(add->isEnabled(), 2000);
        QCOMPARE(field->property("text").toString(), QStringLiteral("Be brief"));
    }

    void refusedToneReturnsToTheSavedChoice() {
        QTemporaryDir dir;
        WindowFixture ui(dir.path());
        const QJsonObject snapshot = parse(R"({"personas":[{"slug":"global","active_card":"standard"}],
            "apps":[{"bundle_id":"firefox","name":"Firefox","persona_slug":"global","placement":"assigned"}]})");
        const auto styles = [&](bool loading, const QString &error) {
            return QJsonObject{{QStringLiteral("snapshot"), snapshot},
                               {QStringLiteral("loaded"), true},
                               {QStringLiteral("loading"), loading},
                               {QStringLiteral("error"), error}};
        };
        ui.service.handler = [&](const QString &command, const QJsonObject &, Reply reply) {
            if (command == QLatin1String("styles_get"))
                ui.service.publish(QStringLiteral("styles"), styles(false, QString()));
            if (command != QLatin1String("styles_set_app_tone"))
                return replyOk(reply);
            ui.service.publish(QStringLiteral("styles"), styles(true, QString()));
            ui.service.hold(std::move(reply), false, {}, QStringLiteral("refused"));
            return true;
        };
        QVERIFY(ui.open(stateWithSettings({})));
        ui.window->setProperty("page", 6);
        QQuickItem *box = nullptr;
        QTRY_VERIFY_WITH_TIMEOUT(
            (box = item(ui.window->contentItem(), QStringLiteral("styleAppToneBox"))) != nullptr, 2000);
        QTRY_VERIFY_WITH_TIMEOUT(box->isEnabled(), 2000);
        box->forceActiveFocus();
        QTest::keyClick(ui.window, Qt::Key_Down);
        QTRY_COMPARE_WITH_TIMEOUT(ui.service.held.size(), 1, 2000);
        QCOMPARE(box->property("currentIndex").toInt(), 1);

        ui.service.publish(QStringLiteral("styles"), styles(false, QStringLiteral("refused")));
        ui.service.releaseAll();
        QTRY_COMPARE_WITH_TIMEOUT(box->property("currentIndex").toInt(), 0, 2000);
    }

    void pageChangesRefreshModels() {
        QTemporaryDir dir;
        WindowFixture ui(dir.path());
        ui.service.handler = [&](const QString &command, const QJsonObject &, Reply reply) {
            if (command == QLatin1String("shortcuts_list"))
                ui.service.publish(QStringLiteral("shortcuts"), parse(kShortcutListEvent));
            else if (command == QLatin1String("memory_get"))
                ui.service.publish(QStringLiteral("memory"), memoryEvent(emptyForest()));
            else if (command == QLatin1String("privacy_get"))
                ui.service.publish(QStringLiteral("privacy"),
                                   QJsonObject{{QStringLiteral("state"), QJsonObject()},
                                               {QStringLiteral("loaded"), true},
                                               {QStringLiteral("loading"), false},
                                               {QStringLiteral("error"), QString()}});
            else if (command == QLatin1String("styles_get"))
                ui.service.publish(QStringLiteral("styles"),
                                   QJsonObject{{QStringLiteral("snapshot"), QJsonObject()},
                                               {QStringLiteral("loaded"), true},
                                               {QStringLiteral("loading"), false},
                                               {QStringLiteral("error"), QString()}});
            else if (command == QLatin1String("usage_get"))
                ui.service.publish(QStringLiteral("usage"),
                                   QJsonObject{{QStringLiteral("loaded"), true}, {QStringLiteral("loading"), false}});
            else if (command == QLatin1String("clipboard_get"))
                ui.service.publish(QStringLiteral("clipboard"),
                                   QJsonObject{{QStringLiteral("rows"), QJsonArray()},
                                               {QStringLiteral("count"), 0},
                                               {QStringLiteral("enabled"), true},
                                               {QStringLiteral("loading"), false},
                                               {QStringLiteral("error"), QString()}});
            return replyOk(reply);
        };
        QVERIFY(ui.open(stateWithSettings({})));
        ui.window->setProperty("page", 2);
        QTRY_VERIFY_WITH_TIMEOUT(ui.service.count(QStringLiteral("privacy_get")) == 1, 2000);
        QTRY_VERIFY_WITH_TIMEOUT(ui.service.count(QStringLiteral("usage_get")) == 1, 2000);
        ui.window->setProperty("page", 3);
        QTRY_VERIFY_WITH_TIMEOUT(ui.service.count(QStringLiteral("shortcuts_list")) == 1, 2000);
        ui.window->setProperty("page", 4);
        QTRY_VERIFY_WITH_TIMEOUT(ui.service.count(QStringLiteral("memory_get")) == 1, 2000);
        ui.window->setProperty("page", 5);
        QTRY_VERIFY_WITH_TIMEOUT(ui.service.count(QStringLiteral("memory_get")) == 2, 2000);
        ui.window->setProperty("page", 6);
        QTRY_VERIFY_WITH_TIMEOUT(ui.service.count(QStringLiteral("styles_get")) == 1, 2000);
        ui.window->setProperty("page", 7);
        QTRY_VERIFY_WITH_TIMEOUT(ui.service.count(QStringLiteral("clipboard_get")) == 1, 2000);
    }

    void busyOlderServiceShowsItsPhase() {
        QTemporaryDir dir;
        WindowFixture ui(dir.path(), Service::Mode::Down);
        BusyOlder older;
        QJsonObject body = state(true);
        body.insert(QStringLiteral("phase"), QStringLiteral("listening"));
        older.state = body;
        QVERIFY(older.listen(ui.service.path));
        ui.service.client.keepServiceRunning([] { return false; }, 40, 40);
        ui.service.client.connectToService();
        QTRY_COMPARE_WITH_TIMEOUT(ui.models.recordModel()->phase(), QStringLiteral("listening"), 2000);
        QVERIFY(ui.models.accountModel()->signedIn());
        QVERIFY(ui.open(state(true)));

        QQuickItem *status = item(ui.window->contentItem(), QStringLiteral("serviceStatus"));
        QQuickItem *phase = item(ui.window->contentItem(), QStringLiteral("phaseLabel"));
        QVERIFY(status);
        QVERIFY(phase);
        QVERIFY2(phase->isVisible() && !status->isVisible(),
                 qPrintable(QStringLiteral("record page shows \"%1\" instead of Listening…")
                                .arg(status->property("text").toString())));

        QQuickItem *stop = findItemByText(ui.window->contentItem(), QStringLiteral("Stop"));
        QVERIFY(stop);
        QVERIFY(!stop->isEnabled());
        QTest::keyClick(ui.window, Qt::Key_Space);
        QTest::keyClick(ui.window, Qt::Key_Escape);
        QCOMPARE(ui.models.serviceLink()->error(), QString());
    }

    void aNewWordStartsAsOther() {
        QTemporaryDir dir;
        WindowFixture ui(dir.path());
        QVERIFY(ui.open(stateWithSettings({})));
        ui.window->setProperty("page", 4);
        QQuickItem *category = item(ui.window->contentItem(), QStringLiteral("dictionaryCategoryBox"));
        QVERIFY(category);
        QCOMPARE(category->property("currentValue").toString(), QStringLiteral("other"));
    }

    void namesAndServerTextAreShownAsWritten() {
        const QString marked = QStringLiteral("<b>x</b>");
        const auto mark = [&](const char *json) { return parse(json); };
        QTemporaryDir dir;
        WindowFixture ui(dir.path());
        ui.service.handler = [&](const QString &command, const QJsonObject &, Reply reply) {
            if (command == QLatin1String("memory_get"))
                ui.service.publish(QStringLiteral("memory"), memoryEvent(mark(R"({
                    "scope_catalog":[{"id":"scope-all","scope_type":"everywhere"}],
                    "trees":[{"node":{"id":"m1","canonical_words":"<b>word</b>","description":"<b>note</b>",
                        "state":"active","kind":"term","origin":"manual","learning_enabled":true,
                        "scopes":[{"scope_node_id":"scope-all","display_name":"<b>scope</b>"}]},
                        "aliases":[{"id":"a1","heard_form":"<b>heard</b>","state":"active"}],"children":[]}],
                    "tombstones":[{"id":"t1","canonical_words":"<b>gone</b>","description":"<b>why</b>",
                        "scopes":[]}]})"), false, marked));
            else if (command == QLatin1String("shortcuts_list"))
                ui.service.publish(QStringLiteral("shortcuts"), mark(R"({"activeCount":1,"activeLimit":20,
                    "loading":false,"error":"<b>refused</b>","shortcuts":[{"id":"s1","trigger":"<b>say</b>",
                    "replacement":"<b>type</b>","description":"<b>about</b>","is_active":true}]})"));
            else if (command == QLatin1String("styles_get"))
                ui.service.publish(QStringLiteral("styles"), mark(R"({"loaded":true,"loading":false,
                    "error":"<b>refused</b>","snapshot":{
                    "everywhere":{"rules_revision":1,"rules":[{"id":"e1","text":"<b>rule</b>","applied":true}]},
                    "personas":[{"slug":"global","display_name":"<b>persona</b>","active_card":"standard"}],
                    "apps":[{"bundle_id":"<b>id</b>","name":"<b>app</b>","persona_slug":"global",
                             "placement":"assigned"}]}})"));
            return replyOk(reply);
        };
        QJsonObject signedIn = stateWithSettings({});
        signedIn.insert(QStringLiteral("name"), marked);
        signedIn.insert(QStringLiteral("email"), QStringLiteral("<b>mail</b>"));
        QVERIFY(ui.open(signedIn));
        ui.service.publish(QStringLiteral("usage"), mark(R"({"loaded":true,"loading":false,"capped":true,
            "plan":"<b>plan</b>","usageText":"<b>used</b>","remainingText":"<b>left</b>",
            "resetLine":"<b>reset</b>","limitText":"<b>limit</b>","wordsBenefit":"<b>words</b>",
            "licenceText":"<b>licence</b>","licenceNote":"<b>seat</b>","error":"<b>refused</b>"})"));
        ui.service.publish(QStringLiteral("privacy"), mark(R"({"state":{},"loaded":true,"loading":false,
            "error":"<b>refused</b>","localWarning":"<b>warning</b>"})"));
        ui.service.publish(QStringLiteral("desktop"), mark(R"({"jobs":[
            {"job":"pasting","ok":false,"detail":"<b>job</b>","bindings":[]}]})"));

        for (int page = 0; page < 8; ++page) {
            ui.window->setProperty("page", page);
            QTest::qWait(200);
        }
        QStringList rendered;
        int shown = 0;
        const std::function<void(QQuickItem *)> look = [&](QQuickItem *from) {
            const QVariant format = from->property("textFormat");
            const QString text = from->property("text").toString();
            if (format.isValid() && text.contains(QStringLiteral("<b>"))) {
                ++shown;
                if (format.toInt() != Qt::PlainText && !rendered.contains(text))
                    rendered.append(text);
            }
            for (QQuickItem *child : from->childItems())
                look(child);
        };
        look(ui.window->contentItem());
        auto *styles = item(ui.window->contentItem(), QStringLiteral("stylesPage"));
        QVERIFY(styles);
        ui.window->setProperty("page", 6);
        QVERIFY(QMetaObject::invokeMethod(styles, "confirmUseAcross",
                                          Q_ARG(QVariant, QVariantMap({{"name", marked}, {"bundleId", "id"},
                                                                       {"personaSlug", "global"}}))));
        QTest::qWait(300);
        look(ui.window->contentItem());
        QVERIFY2(rendered.isEmpty(), qPrintable(rendered.join(QStringLiteral(" | "))));
        QVERIFY2(shown > 30, qPrintable(QString::number(shown)));
    }

    void busyOlderServiceShowsItsGoogleSignIn() {
        QTemporaryDir dir;
        WindowFixture ui(dir.path(), Service::Mode::Down);
        BusyOlder older;
        older.state = state(false);
        older.state.insert(QStringLiteral("oauthPending"), true);
        QVERIFY(older.listen(ui.service.path));
        ui.service.client.keepServiceRunning([] { return false; }, 40, 40);
        ui.service.client.connectToService();
        QTRY_VERIFY_WITH_TIMEOUT(ui.models.accountModel()->oauthPending(), 2000);
        QVERIFY(ui.open(state(true)));

        QQuickItem *cancel = item(ui.window->contentItem(), QStringLiteral("googleCancelButton"));
        QVERIFY(cancel);
        QVERIFY(cancel->isVisible());
        QVERIFY(!cancel->isEnabled());
    }

    void restartedServiceIsAskedForTheOpenPageAgain() {
        QTemporaryDir dir;
        WindowFixture ui(dir.path());
        QVERIFY(ui.open(stateWithSettings({})));
        ui.window->setProperty("page", 4);
        QTRY_COMPARE_WITH_TIMEOUT(ui.service.count(QStringLiteral("memory_get")), 1, 2000);
        ui.service.closeServer();
        QTRY_VERIFY_WITH_TIMEOUT(!ui.service.client.connected(), 2000);
        QVERIFY(ui.service.listen());
        QTRY_COMPARE_WITH_TIMEOUT(ui.service.count(QStringLiteral("memory_get")), 2, 3000);
    }

    void signingInAgainAsksForTheOpenPageAgain() {
        QTemporaryDir dir;
        WindowFixture ui(dir.path());
        QVERIFY(ui.open(stateWithSettings({})));
        ui.window->setProperty("page", 3);
        QTRY_COMPARE_WITH_TIMEOUT(ui.service.count(QStringLiteral("shortcuts_list")), 1, 2000);
        ui.emitState(state(false));
        QTRY_VERIFY_WITH_TIMEOUT(!ui.models.accountModel()->signedIn(), 2000);
        ui.emitState(state(true));
        QTRY_COMPARE_WITH_TIMEOUT(ui.service.count(QStringLiteral("shortcuts_list")), 2, 2000);
    }

    void danishWindowShowsPrivacyWarningInDanish() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        QFile language(dir.path() + QStringLiteral("/language"));
        QVERIFY(language.open(QIODevice::WriteOnly));
        QVERIFY(language.write("da\n") > 0);
        language.close();

        const QString english =
            QStringLiteral("A deletion receipt didn't match this account, so local data was kept.");
        const QString danish =
            QStringLiteral("En slettekvittering matchede ikke denne konto, så lokale data blev beholdt.");
        WindowFixture ui(dir.path());
        QVERIFY(ui.open(stateWithSettings({})));
        ui.window->setProperty("page", 2);
        ui.service.publish(QStringLiteral("privacy"),
                           QJsonObject{{QStringLiteral("state"), QJsonObject()},
                                       {QStringLiteral("loaded"), true},
                                       {QStringLiteral("loading"), false},
                                       {QStringLiteral("error"), QString()},
                                       {QStringLiteral("localWarning"), english}});

        auto *row = item(ui.window->contentItem(), QStringLiteral("privacyLocalWarningRow"));
        QTRY_VERIFY_WITH_TIMEOUT(row && row->isVisible(), 2000);
        auto *label = findLabelByText(row, english);
        if (!label)
            label = findLabelByText(row, danish);
        QVERIFY(label);
        QCOMPARE(label->property("text").toString(), danish);
    }
};

QTEST_MAIN(WindowTests)
#include "window_tests.moc"
