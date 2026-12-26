// The window, its view models and pages, against the real service.

#include "support/fake_kivi.h"
#include "support/harness.h"

#include "ui/models/models.h"
#include "ui/theme.h"
#include "ui/translator.h"

#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QSqlDatabase>
#include <QSqlQuery>

using namespace Qt::StringLiterals;
using namespace support;
namespace ui = kivi::ui;

namespace {

QQuickItem *findItem(QQuickItem *from, const std::function<bool(QQuickItem *)> &matches) {
    for (QQuickItem *child : from->childItems()) {
        if (matches(child))
            return child;
        if (QQuickItem *found = findItem(child, matches))
            return found;
    }
    return nullptr;
}

// One run of the window, set up as app/ does it. A second one is a restarted window.
class Window {
public:
    explicit Window(const QString &dir)
        : m_translator(dir + u"/language"_s), m_theme(dir + u"/theme"_s, nullptr) {
        m_client.keepServiceRunning([] { return true; }, 50);
        m_engine.rootContext()->setContextProperty(u"translator"_s, &m_translator);
        m_engine.rootContext()->setContextProperty(u"theme"_s, &m_theme);
        ui::addViewModels(m_client, *m_engine.rootContext());
        m_client.connectToService();
        m_engine.load(QUrl(u"qrc:/Main.qml"_s));
    }

    bool ready() const {
        return view() && QTest::qWaitForWindowExposed(view()) && QTest::qWaitFor([this] {
            return m_client.connected();
        });
    }

    ui::ServiceLink *link() const { return model<ui::ServiceLink>("serviceLink"); }
    ui::AccountModel *account() const { return model<ui::AccountModel>("accountModel"); }
    ui::RecordModel *record() const { return model<ui::RecordModel>("recordModel"); }
    ui::SettingsModel *settings() const { return model<ui::SettingsModel>("settingsModel"); }
    ui::HistoryModel *history() const { return model<ui::HistoryModel>("historyModel"); }
    ui::ShortcutsModel *shortcuts() const { return model<ui::ShortcutsModel>("shortcutsModel"); }

    void showPage(int page) { view()->setProperty("page", page); }

    QQuickItem *item(const QString &name) const {
        return findItem(view()->contentItem(), [&](QQuickItem *item) { return item->objectName() == name; });
    }
    QString textOf(const QString &name) const { return item(name)->property("text").toString(); }
    void type(const QString &name, const QString &text) { item(name)->setProperty("text", text); }
    void click(const QString &name) {
        QQuickItem *target = item(name);
        const QPointF centre(target->width() / 2, target->height() / 2);
        QTest::mouseClick(view(), Qt::LeftButton, Qt::NoModifier, target->mapToScene(centre).toPoint());
    }
    bool shows(const QString &text) const {
        return findItem(view()->contentItem(), [&](QQuickItem *item) {
            return item->isVisible() && item->property("text").toString() == text;
        });
    }

private:
    QQuickWindow *view() const {
        return m_engine.rootObjects().isEmpty() ? nullptr
                                                : qobject_cast<QQuickWindow *>(m_engine.rootObjects().constFirst());
    }
    template <class Model>
    Model *model(const char *name) const {
        const QVariant value = m_engine.rootContext()->contextProperty(QString::fromLatin1(name));
        return qobject_cast<Model *>(value.value<QObject *>());
    }

    kivi::ipc::Client m_client;
    Translator m_translator;
    ui::Theme m_theme;
    QQmlApplicationEngine m_engine;
};

QJsonObject storedSettings(const DaemonHarness &harness) {
    QFile file(harness.dir.path() + u"/config/settings.json"_s);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    return QJsonDocument::fromJson(file.readAll()).object();
}

// What the window's settings show for each of `keys`.
QJsonObject shownSettings(const ui::SettingsModel &settings, const QStringList &keys) {
    QJsonObject shown;
    for (const QString &key : keys)
        shown.insert(key, QJsonValue::fromVariant(settings.property(key.toLatin1().constData())));
    return shown;
}

int storedTakes(const DaemonHarness &harness) {
    int count = -1;
    {
        QSqlDatabase db = QSqlDatabase::addDatabase(u"QSQLITE"_s, u"probe"_s);
        db.setDatabaseName(harness.dir.path() + u"/data/history.sqlite"_s);
        if (db.open()) {
            QSqlQuery query(db);
            if (query.exec(u"SELECT COUNT(*) FROM takes"_s) && query.next())
                count = query.value(0).toInt();
        }
    }
    QSqlDatabase::removeDatabase(u"probe"_s);
    return count;
}

bool startSignedIn(DaemonHarness &harness) {
    harness.sarvam.respond = fakeKivi;
    return writeDemoSession(harness.dir.path() + u"/data"_s) && harness.start();
}

// Sarvam's shortcut list, which starts empty and keeps what is posted to it
// unless `refusal` is set.
struct ShortcutServer {
    FakeSarvam::Response operator()(const FakeSarvam::Request &request) {
        if (!request.path.startsWith("/v1/spoken-shortcuts"))
            return fakeKivi(request);
        if (request.method == "POST") {
            posted.append(request);
            if (!refusal.isEmpty())
                return {409, compactJson({{"error", refusal}})};
            QJsonObject made = QJsonDocument::fromJson(request.body).object();
            made.insert(u"id"_s, u"s-new"_s);
            made.insert(u"is_active"_s, true);
            kept.append(made);
            return {200, compactJson(made)};
        }
        return {200, compactJson({{"shortcuts", kept}, {"active_count", kept.size()}, {"active_limit", 20}})};
    }

    QString refusal;
    QList<FakeSarvam::Request> posted;
    QJsonArray kept;
};

} // namespace

class WindowServiceTests : public QObject {
    Q_OBJECT

private slots:
    void initTestCase() { QQuickStyle::setStyle(u"Material"_s); }

    void signingInShowsTheAccount() {
        DaemonHarness harness;
        harness.sarvam.respond = fakeKivi;
        QVERIFY(harness.start());
        Window window(harness.dir.path());
        QVERIFY(window.ready());
        QVERIFY(!window.account()->signedIn());

        window.type(u"emailField"_s, u"demo@example.com"_s);
        window.type(u"passwordField"_s, u"made-up-password"_s);
        window.click(u"signInButton"_s);

        QTRY_VERIFY(window.account()->signedIn());
        QTRY_VERIFY(window.shows(u"Demo User"_s));
        QVERIFY(window.shows(u"demo@example.com"_s));
        QCOMPARE(window.link()->error(), QString());

        Window restarted(harness.dir.path());
        QVERIFY(restarted.ready());
        QTRY_VERIFY(restarted.shows(u"Demo User"_s));
    }

    void refusedPasswordShowsTheServersSentenceAndKeepsTheTypedText() {
        DaemonHarness harness;
        harness.sarvam.respond = fakeKivi;
        QVERIFY(harness.start());
        Window window(harness.dir.path());
        QVERIFY(window.ready());

        window.type(u"emailField"_s, u"demo@example.com"_s);
        window.type(u"passwordField"_s, u"wrong"_s);
        window.click(u"signInButton"_s);

        QTRY_VERIFY(window.shows(u"The provided credentials are invalid."_s));
        QTRY_VERIFY(!window.account()->busy());
        QVERIFY(!window.account()->signedIn());
        QCOMPARE(window.textOf(u"emailField"_s), u"demo@example.com"_s);
        QCOMPARE(window.textOf(u"passwordField"_s), u"wrong"_s);
    }

    void changedSettingsAreStoredAndShownByARestartedWindow() {
        DaemonHarness harness;
        QVERIFY(startSignedIn(harness));
        Window window(harness.dir.path());
        QVERIFY(window.ready());
        QTRY_VERIFY(window.account()->signedIn());
        ui::SettingsModel *settings = window.settings();

        settings->setLanguageHint(u"hi-IN"_s);
        settings->setStylePreset(u"casual"_s);
        settings->setAppearance(u"dark"_s);
        settings->setAutoPaste(false);
        settings->setVoiceSendEnabled(true);
        settings->setVoiceSendTrigger(u"go now"_s);
        settings->setVoiceSendAutoStop(false);
        settings->setVoiceSendPressEnter(false);
        settings->setVoiceSendAllowTerminals(true);
        settings->setVoiceSendAllowUnverifiedFocus(true);
        settings->setScreenContext(true);
        settings->setClipboardHistory(true);
        settings->setIncognito(true);
        settings->setRetainFailedTakeAudio(false);
        settings->setIdleTimeoutSecs(600);
        settings->setPillVisibility(u"auto"_s);
        settings->setPillPosition(u"top"_s);
        settings->setPillScale(1.45);
        settings->setSounds(false);
        settings->setAudioWhenDictating(u"lower"_s);
        settings->setInputDevice(u"demo-microphone"_s);

        // Every setting the service has, each away from its default.
        const QJsonObject chosen{
            {"languageHint", "hi-IN"},        {"stylePreset", "casual"},
            {"appearance", "dark"},           {"autoPaste", false},
            {"voiceSendEnabled", true},       {"voiceSendTrigger", "go now"},
            {"voiceSendAutoStop", false},     {"voiceSendPressEnter", false},
            {"voiceSendAllowTerminals", true}, {"voiceSendAllowUnverifiedFocus", true},
            {"screenContext", true},          {"clipboardHistory", true},
            {"incognito", true},              {"retainFailedTakeAudio", false},
            {"idleTimeoutSecs", 600},         {"pillVisibility", "auto"},
            {"pillPosition", "top"},          {"pillScale", 1.45},
            {"sounds", false},                {"audioWhenDictating", "lower"},
            {"inputDevice", "demo-microphone"},
        };
        QTRY_COMPARE(storedSettings(harness), chosen);
        QTRY_COMPARE(shownSettings(*settings, chosen.keys()), chosen);
        QCOMPARE(window.link()->error(), QString());

        Window restarted(harness.dir.path());
        QVERIFY(restarted.ready());
        QTRY_COMPARE(shownSettings(*restarted.settings(), chosen.keys()), chosen);
        restarted.showPage(2);
        QCOMPARE(restarted.item(u"autoPasteSwitch"_s)->property("checked").toBool(), false);
    }

    void savedShortcutIsSentAndTheListAndFormFollowTheAnswer() {
        ShortcutServer server;
        DaemonHarness harness;
        QVERIFY(startSignedIn(harness));
        harness.sarvam.respond = std::ref(server);
        Window window(harness.dir.path());
        QVERIFY(window.ready());
        QTRY_VERIFY(window.account()->signedIn());
        window.showPage(3);
        QTRY_COMPARE(window.shortcuts()->activeLimit(), 20);

        window.type(u"shortcutTriggerField"_s, u"  my desk  "_s);
        window.type(u"shortcutReplacementField"_s, u"42 Demo Street\nFloor 2"_s);
        window.type(u"shortcutDescriptionField"_s, u"Office"_s);
        QTRY_VERIFY(window.item(u"shortcutSubmitButton"_s)->property("enabled").toBool());
        window.click(u"shortcutSubmitButton"_s);

        QTRY_COMPARE(window.textOf(u"shortcutTriggerField"_s), QString());
        QCOMPARE(window.textOf(u"shortcutReplacementField"_s), QString());
        QCOMPARE(window.textOf(u"shortcutDescriptionField"_s), QString());
        QCOMPARE(server.posted.size(), 1);
        QCOMPARE(server.posted.at(0).path, QByteArray("/v1/spoken-shortcuts"));
        const QJsonObject sent = QJsonDocument::fromJson(server.posted.at(0).body).object();
        QCOMPARE(sent.value(u"trigger"_s).toString(), u"my desk"_s);
        QCOMPARE(sent.value(u"replacement"_s).toString(), u"42 Demo Street\nFloor 2"_s);
        QCOMPARE(sent.value(u"description"_s).toString(), u"Office"_s);
        QVERIFY(!sent.value(u"creation_id"_s).toString().isEmpty());
        QTRY_VERIFY(window.shows(u"my desk"_s));
        QVERIFY(window.shows(u"1 of 20 shortcuts used"_s));
        QCOMPARE(window.shortcuts()->error(), QString());
    }

    void refusedShortcutShowsTheServersSentenceAndKeepsTheTypedText() {
        ShortcutServer server;
        server.refusal = u"A shortcut with that trigger already exists."_s;
        DaemonHarness harness;
        QVERIFY(startSignedIn(harness));
        harness.sarvam.respond = std::ref(server);
        Window window(harness.dir.path());
        QVERIFY(window.ready());
        QTRY_VERIFY(window.account()->signedIn());
        window.showPage(3);
        QTRY_COMPARE(window.shortcuts()->activeLimit(), 20);

        window.type(u"shortcutTriggerField"_s, u"my desk"_s);
        window.type(u"shortcutReplacementField"_s, u"42 Demo Street"_s);
        QTRY_VERIFY(window.item(u"shortcutSubmitButton"_s)->property("enabled").toBool());
        window.click(u"shortcutSubmitButton"_s);

        QTRY_VERIFY(window.shows(u"Shortcut request failed: "_s + server.refusal));
        QVERIFY(!window.shortcuts()->loading());
        QCOMPARE(window.textOf(u"shortcutTriggerField"_s), u"my desk"_s);
        QCOMPARE(window.textOf(u"shortcutReplacementField"_s), u"42 Demo Street"_s);
        QCOMPARE(server.posted.size(), 1);
    }

    void dictationAppearsInHistoryAndDeletingItRemovesIt() {
        const QString words = u"Made-up words for the demo."_s;
        DaemonHarness harness;
        harness.service.finalFor = [&](const QJsonObject &) { return finalMessage(words); };
        QVERIFY(startSignedIn(harness));
        QVERIFY(harness.quietSettings(false));
        Window window(harness.dir.path());
        QVERIFY(window.ready());
        QTRY_VERIFY(window.account()->signedIn());

        window.record()->startDictation();
        QTRY_VERIFY(harness.service.client && harness.service.sawContext);
        harness.capture.feed(QByteArray(kivi::take::kFrameBytes, 'a'));
        window.record()->stopDictation();

        QTRY_COMPARE(window.record()->lastText(), words);
        QTRY_COMPARE(window.history()->items().size(), 1);
        QCOMPARE(storedTakes(harness), 1);
        window.showPage(1);
        QTRY_VERIFY(window.shows(words));

        const QString takeId = window.history()->items().at(0).toMap().value(u"id"_s).toString();
        window.history()->deleteTake(takeId);

        QTRY_COMPARE(window.history()->items().size(), 0);
        QTRY_VERIFY(!window.shows(words));
        QCOMPARE(storedTakes(harness), 0);
        QCOMPARE(window.link()->error(), QString());
    }

    void openWindowPicksUpARestartedService() {
        DaemonHarness harness;
        QVERIFY(startSignedIn(harness));
        Window window(harness.dir.path());
        QVERIFY(window.ready());
        QTRY_VERIFY(window.account()->signedIn());
        window.settings()->setAutoPaste(false);
        QTRY_COMPARE(storedSettings(harness).value(u"autoPaste"_s), QJsonValue(false));

        harness.daemon.reset();
        QTRY_VERIFY(!window.link()->connected());
        QJsonObject changed = storedSettings(harness);
        changed.insert(u"idleTimeoutSecs"_s, 600);
        QVERIFY(write(harness.dir.path() + u"/config/settings.json"_s, compactJson(changed)));
        QVERIFY(harness.restart());

        QTRY_VERIFY(window.link()->connected());
        QTRY_COMPARE(window.settings()->idleTimeoutSecs(), 600);
        QVERIFY(!window.settings()->autoPaste());
        QVERIFY(window.account()->signedIn());
        window.settings()->setSounds(false);
        QTRY_COMPARE(storedSettings(harness).value(u"sounds"_s), QJsonValue(false));
    }
};

QTEST_MAIN(WindowServiceTests)
#include "window_service_tests.moc"
