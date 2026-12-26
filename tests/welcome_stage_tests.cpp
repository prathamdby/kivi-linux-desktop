// Stage Back and Skip: where Windows shows them, and the Role and Styles
// copies those pages draw themselves.

#include "support/qml.h"

#include <QJSValue>
#include <QQmlContext>
#include <QQmlProperty>
#include <QQuickView>
#include <QSignalSpy>
#include <QTemporaryDir>

using kivi::ui::Theme;

namespace {

struct Walkthrough {
    explicit Walkthrough(QVariantMap properties = {}) : theme(themeDir.path(), nullptr) {
        theme.setAppearance(QStringLiteral("light"));
        view.engine()->rootContext()->setContextProperty(QStringLiteral("theme"), &theme);
        QObject::connect(view.engine(), &QQmlEngine::warnings, &view, [this](const QList<QQmlError> &errors) {
            for (const auto &error : errors)
                warnings << error.toString();
        });
        const QVariantMap defaults{{"desktop", "hyprland"}, {"reducedMotion", true}, {"replay", true},
                                   {"userId", "User-1"}, {"orgId", "org-1"}, {"workspaceId", "ws-1"},
                                   {"displayName", "Asha Rao"},
                                   {"styleGroups", QVariantMap{{"Developer", "standard"}}}};
        for (auto it = defaults.begin(); it != defaults.end(); ++it)
            if (!properties.contains(it.key()))
                properties.insert(it.key(), it.value());
        view.setInitialProperties(properties);
        view.resize(1180, 760);
        view.setSource(QUrl(QStringLiteral("qrc:/welcome/WelcomeFlow.qml")));
        view.show();
        view.requestActivate();
        active = QTest::qWaitForWindowActive(&view);
    }

    QObject *flow() const { return view.rootObject(); }
    QObject *practice() const { return flow()->property("practice").value<QObject *>(); }
    QString scene() const { return flow()->property("scene").toString(); }
    QQuickItem *page() const { return flow()->property("page").value<QQuickItem *>(); }
    QVariantMap settings() const { return flow()->property("settings").toMap(); }
    void go(const QString &name) { QMetaObject::invokeMethod(flow(), "go", Q_ARG(QVariant, name)); }

    bool click(QQuickItem *item) {
        if (!item || !item->isVisible() || !item->isEnabled())
            return false;
        QTest::qWait(50);
        const QPointF centre = item->mapToScene(QPointF(item->width() / 2, item->height() / 2));
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, centre.toPoint());
        return true;
    }

    bool active = false;
    QTemporaryDir themeDir;
    Theme theme;
    QStringList warnings;
    QQuickView view;
};

QString accessibleName(QObject *object) {
    return QQmlProperty::read(object, QStringLiteral("Accessible.name"), qmlContext(object)).toString();
}

QQuickItem *findNamed(QQuickItem *from, const QString &name) {
    if (!from)
        return nullptr;
    if (accessibleName(from) == name)
        return from;
    for (auto *child : from->childItems())
        if (auto *found = findNamed(child, name))
            return found;
    return nullptr;
}

bool placed(QQuickItem *item, int x, int y, int width, int height) {
    return item && qAbs(item->x() - x) < 0.1 && qAbs(item->y() - y) < 0.1
           && qAbs(item->width() - width) < 0.1 && qAbs(item->height() - height) < 0.1;
}

} // namespace

class WelcomeStageTests : public QObject {
    Q_OBJECT

private slots:
    void linksHideBackAndSkipWhereTheStageDoes() {
        QQmlEngine engine;
        const QJSValue journey = engine.importModule(QStringLiteral(":/welcome/Journey.mjs"));
        const struct {
            const char *scene;
            bool back;
            bool skip;
        } rows[] = {
            {"SignedIn", false, false}, {"Language", false, true}, {"Permissions", false, false},
            {"Meet", false, true},       {"Helper", true, false},   {"Dictate", true, true},
            {"Hold", true, true},        {"Overview", true, false}, {"Chord", true, true},
            {"HeyKivi", true, true},     {"Pizza", true, false},    {"Role", false, false},
            {"Styles", false, false},    {"Go", true, false},       {"MoreExamples", true, false},
        };
        for (const auto &row : rows) {
            const QJSValue links = journey.property("links").call(
                {engine.toScriptValue(QString::fromLatin1(row.scene))});
            QVERIFY2(!links.isError(), row.scene);
            if (links.property("back").toBool() != row.back || links.property("skip").toBool() != row.skip)
                QFAIL(row.scene);
        }
    }

    void stageLinksKeepTheWindowsPlaceAndHideOnRoleAndStyles() {
        Walkthrough app;
        QVERIFY(app.active);
        auto *flow = qobject_cast<QQuickItem *>(app.flow());
        const auto flowLink = [](QQuickItem *root, const QString &name) -> QQuickItem * {
            for (auto *child : root->childItems()) {
                for (auto *nested : child->childItems()) {
                    if (nested->objectName() == name)
                        return nested;
                }
            }
            return nullptr;
        };
        auto *back = flowLink(flow, QStringLiteral("stageBack"));
        auto *skip = flowLink(flow, QStringLiteral("stageSkip"));
        QVERIFY(back && skip);
        QCOMPARE(accessibleName(back), QStringLiteral("← Back"));
        QCOMPARE(accessibleName(skip), QStringLiteral("Skip for now"));
        QVERIFY(placed(back, 0, 700, 100, 36));
        QVERIFY(placed(skip, 1020, 700, 140, 36));
        QCOMPARE(back->property("text").toString(), QStringLiteral("← Back"));
        QCOMPARE(skip->property("text").toString(), QStringLiteral("Skip for now"));

        const struct {
            const char *scene;
            bool back;
            bool skip;
        } rows[] = {
            {"SignedIn", false, false}, {"Language", false, true}, {"Permissions", false, false},
            {"Meet", false, true},       {"Helper", true, false},   {"Dictate", true, true},
            {"Hold", true, true},        {"Overview", true, false}, {"Chord", true, true},
            {"HeyKivi", true, true},     {"Pizza", true, false},    {"Role", false, false},
            {"Styles", false, false},    {"Go", true, false},       {"MoreExamples", true, false},
        };
        for (const auto &row : rows) {
            app.go(row.scene);
            QCOMPARE(app.scene(), QString::fromLatin1(row.scene));
            QVERIFY2(back->isVisible() == row.back, row.scene);
            QVERIFY2(skip->isVisible() == row.skip, row.scene);
            if (qstrcmp(row.scene, "Role") == 0 || qstrcmp(row.scene, "Styles") == 0) {
                auto *pageBack = support::item(app.page(), QStringLiteral("stageBack"));
                auto *pageSkip = support::item(app.page(), QStringLiteral("stageSkip"));
                QVERIFY2(pageBack && pageSkip, row.scene);
                QVERIFY2(pageBack->isVisible() && pageSkip->isVisible(), row.scene);
                QVERIFY(placed(pageBack, 0, 700, 100, 36));
                QVERIFY(placed(pageSkip, 1020, 700, 140, 36));
                QCOMPARE(pageBack->property("text").toString(), QStringLiteral("← Back"));
                QCOMPARE(pageSkip->property("text").toString(), QStringLiteral("Skip for now"));
                QCOMPARE(accessibleName(pageBack), QStringLiteral("← Back"));
                QCOMPARE(accessibleName(pageSkip), QStringLiteral("Skip for now"));
                QVERIFY(pageBack != back && pageSkip != skip);
            }
        }
        QCOMPARE(app.warnings, QStringList());
    }

    void roleAndStylesLinksNavigateWithoutSaving() {
        Walkthrough app;
        QVERIFY(app.active);
        QSignalSpy saved(app.flow(), SIGNAL(stylesSaveRequested(QVariant)));

        app.go(QStringLiteral("Role"));
        auto *roleBack = support::item(app.page(), QStringLiteral("stageBack"));
        auto *roleSkip = support::item(app.page(), QStringLiteral("stageSkip"));
        QVERIFY(roleBack && roleSkip);
        QVERIFY(app.click(roleBack));
        QCOMPARE(app.scene(), QStringLiteral("HeyKivi"));

        app.go(QStringLiteral("Role"));
        roleSkip = support::item(app.page(), QStringLiteral("stageSkip"));
        QVERIFY(app.click(roleSkip));
        QCOMPARE(app.scene(), QStringLiteral("Styles"));
        QVERIFY(!app.settings().contains(QStringLiteral("onboardingRoles")));

        auto *stylesBack = support::item(app.page(), QStringLiteral("stageBack"));
        QVERIFY(app.click(stylesBack));
        QCOMPARE(app.scene(), QStringLiteral("Role"));

        app.go(QStringLiteral("Styles"));
        QMetaObject::invokeMethod(app.page(), "choose", Q_ARG(QVariant, QStringLiteral("formal")));
        auto *stylesSkip = support::item(app.page(), QStringLiteral("stageSkip"));
        QVERIFY(app.click(stylesSkip));
        QCOMPARE(app.scene(), QStringLiteral("Go"));
        QCOMPARE(saved.count(), 0);
        QVERIFY(!app.settings().contains(QStringLiteral("pendingOnboardingStyles")));

        app.go(QStringLiteral("Role"));
        app.practice()->setProperty("pressed", true);
        QVERIFY(!app.flow()->property("navigable").toBool());
        QVERIFY(!support::item(app.page(), QStringLiteral("stageBack"))->isEnabled());
        QVERIFY(!support::item(app.page(), QStringLiteral("stageSkip"))->isEnabled());
        app.practice()->setProperty("pressed", false);

        app.go(QStringLiteral("Styles"));
        app.page()->setProperty("saving", true);
        QVERIFY(!app.flow()->property("navigable").toBool());
        QVERIFY(!support::item(app.page(), QStringLiteral("stageBack"))->isEnabled());
        QVERIFY(!support::item(app.page(), QStringLiteral("stageSkip"))->isEnabled());
        QCOMPARE(app.warnings, QStringList());
    }

    void roleAndStylesKeepTheWindowsPlaces() {
        Walkthrough app;
        QVERIFY(app.active);
        app.go(QStringLiteral("Role"));
        auto *bird = support::item(app.page(), QStringLiteral("roleBird"));
        QVERIFY(bird);
        QCOMPARE(bird->y(), 563.0);

        app.go(QStringLiteral("Styles"));
        auto *tabs = support::item(app.page(), QStringLiteral("stylesTabs"));
        auto *spoken = support::item(app.page(), QStringLiteral("stylesSpoken"));
        auto *cards = support::item(app.page(), QStringLiteral("stylesCards"));
        QVERIFY(tabs && spoken && cards);
        QCOMPARE(tabs->y(), 160.0);
        QCOMPARE(spoken->y(), 224.0);
        QCOMPARE(cards->y(), 296.0);
        QCOMPARE(app.warnings, QStringList());
    }

    void stylePreviewEscapesThePersonsName() {
        Walkthrough app({{"displayName", "A<b>sha Rao"}});
        QVERIFY(app.active);
        app.go(QStringLiteral("Styles"));
        auto *author = support::item(app.page(), QStringLiteral("styleAuthor"));
        QVERIFY(author);
        const QString text = author->property("text").toString();
        QVERIFY(text.contains(QStringLiteral("<b>A&lt;b&gt;sha</b>")));
        QVERIFY(!text.contains(QStringLiteral("A<b>sha")));
        QCOMPARE(app.warnings, QStringList());
    }

    void stylesRuleExplainsTheInstruction() {
        Walkthrough app;
        QVERIFY(app.active);
        app.go(QStringLiteral("Styles"));
        auto *rule = support::item(app.page(), QStringLiteral("stylesRule"));
        QVERIFY(rule);
        QCOMPARE(QQmlProperty::read(rule, QStringLiteral("ToolTip.text"), qmlContext(rule)).toString(),
                 QStringLiteral("Shows this instruction on the style you picked. Add your own in Styles."));
        QCOMPARE(app.warnings, QStringList());
    }

    void stylesSpeakTheCardAndTheLine() {
        Walkthrough app;
        QVERIFY(app.active);
        app.go(QStringLiteral("Styles"));
        QCOMPARE(app.scene(), QStringLiteral("Styles"));
        auto *card = support::item(app.page(), QStringLiteral("styleCard standard"));
        auto *spoken = support::item(app.page(), QStringLiteral("stylesSpoken"));
        QVERIFY(card && spoken);
        QCOMPARE(accessibleName(card), QStringLiteral("clear style"));
        const QString shown = spoken->property("text").toString();
        QCOMPARE(accessibleName(spoken), QStringLiteral("You say: ") + shown.mid(1, shown.size() - 2));
        const QString description = QQmlProperty::read(card, QStringLiteral("Accessible.description"), qmlContext(card)).toString();
        const QString tip = QQmlProperty::read(card, QStringLiteral("ToolTip.text"), qmlContext(card)).toString();
        QVERIFY(!description.isEmpty());
        QVERIFY(description != tip);
        QCOMPARE(app.warnings, QStringList());
    }
};

QTEST_MAIN(WelcomeStageTests)
#include "welcome_stage_tests.moc"
