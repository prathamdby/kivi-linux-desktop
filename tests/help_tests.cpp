// Help menu, how-to guide, shortcut sheet and help keys.

#include <QAccessible>
#include <QDir>
#include <QFile>
#include <QFontDatabase>
#include <QJSEngine>
#include <QJSValue>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQmlError>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QRegularExpression>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>
#include <memory>

#include "ui/theme.h"

using kivi::ui::Theme;

namespace {

QJSValue loadScript(QJSEngine &engine, const QString &resource) {
    QFile file(resource);
    if (!file.open(QIODevice::ReadOnly))
        return QJSValue();
    QString source = QString::fromUtf8(file.readAll());
    source.remove(QRegularExpression(QStringLiteral("^\\.pragma\\s+library\\s*\\n")));
    const QJSValue result = engine.evaluate(source, resource);
    if (result.isError())
        return result;
    return engine.globalObject();
}

QJSValue jsValue(QJSEngine &engine, const QJsonObject &object) {
    return engine.evaluate(QStringLiteral("(")
                           + QString::fromUtf8(QJsonDocument(object).toJson(QJsonDocument::Compact))
                           + QStringLiteral(")"));
}

QJSValue call(QJSValue module, const char *name, const QJSValueList &args = {}) {
    return module.property(QString::fromLatin1(name)).call(args);
}

QVariant jsVariant(QJSValue module, const char *name, const QJSValueList &args = {}) {
    return call(module, name, args).toVariant();
}

QStringList toStringList(const QVariant &value) {
    return value.toStringList();
}

QQuickItem *findItemByObjectName(QQuickItem *from, const QString &name) {
    if (!from)
        return nullptr;
    if (from->objectName() == name)
        return from;
    for (auto *child : from->childItems()) {
        if (auto *found = findItemByObjectName(child, name))
            return found;
    }
    return nullptr;
}

QQuickItem *findVisual(QObject *root, const QString &name) {
    if (!root)
        return nullptr;
    if (auto *item = qobject_cast<QQuickItem *>(root)) {
        if (item->objectName() == name)
            return item;
    }
    for (auto *child : root->children()) {
        if (auto *found = findVisual(child, name))
            return found;
    }
    return nullptr;
}

QString accessibleName(QQuickItem *item) {
    if (!item)
        return {};
    QAccessibleInterface *iface = QAccessible::queryAccessibleInterface(item);
    return iface ? iface->text(QAccessible::Name) : QString();
}

// A live QML window with the four help surfaces loaded, driven by fake data.
class HelpUi {
public:
    explicit HelpUi(bool light = false) : theme(dir.path() + "/theme", nullptr) {
        theme.setAppearance(light ? QStringLiteral("light") : QStringLiteral("dark"));
        QObject::connect(&engine, &QQmlEngine::warnings, &engine, [this](const QList<QQmlError> &warnings) {
            for (const QQmlError &warning : warnings)
                error += warning.toString() + QLatin1Char('\n');
        });
        engine.rootContext()->setContextProperty(QStringLiteral("theme"), &theme);
        QQmlComponent wrapper(&engine);
        wrapper.setData(R"QML(
import QtQuick
import QtQuick.Controls
import "qrc:/help" as Help

ApplicationWindow {
    id: win
    width: 1000
    height: 780
    visible: true
    color: theme.background

    Item {
        anchors.fill: parent
        Help.HelpButton { id: helpButton }
        Help.HelpMenu { id: helpMenu }
        Help.HowToDialog { id: howTo }
        Help.ShortcutsSheet { id: sheet }
    }
}
)QML", QUrl(QStringLiteral("qrc:/help/test_harness.qml")));
        if (wrapper.isError())
            error = wrapper.errorString();
        object.reset(wrapper.create());
        if (!object && error.isEmpty())
            error = wrapper.errorString();
        window = qobject_cast<QQuickWindow *>(object.get());
    }

    QString error;

    bool ready() const {
        if (!window)
            return false;
        if (!QTest::qWaitForWindowExposed(window))
            return false;
        window->requestActivate();
        return QTest::qWaitForWindowActive(window);
    }

    QObject *find(const QString &name) const {
        return window ? window->findChild<QObject *>(name) : nullptr;
    }

    QQuickItem *item(const QString &name) const {
        if (!window)
            return nullptr;
        if (auto *found = findItemByObjectName(window->contentItem(), name))
            return found;
        const auto windows = QGuiApplication::allWindows();
        for (QWindow *candidate : windows) {
            auto *quick = qobject_cast<QQuickWindow *>(candidate);
            if (!quick || quick == window)
                continue;
            if (auto *found = findItemByObjectName(quick->contentItem(), name))
                return found;
        }
        return findVisual(window, name);
    }

    void clickKey(QObject *popup, Qt::Key key) const {
        QWindow *target = window;
        if (popup) {
            if (auto *content = popup->property("contentItem").value<QQuickItem *>()) {
                if (content->window())
                    target = content->window();
            }
        }
        QTest::keyClick(target, key);
    }

    bool openPopup(const QString &name) {
        QObject *popup = find(name);
        if (!popup) {
            error = QStringLiteral("missing ") + name;
            return false;
        }
        if (!QMetaObject::invokeMethod(popup, "open")) {
            error = QStringLiteral("open() failed");
            qWarning("%s", qPrintable(error));
            return false;
        }
        QTest::qWait(50);
        if (!popup->property("opened").toBool()) {
            error = QStringLiteral("opened stayed false, visible=%1 parent=%2")
                        .arg(popup->property("visible").toString(),
                             popup->parent() ? popup->parent()->objectName() : QStringLiteral("none"));
            qWarning("%s", qPrintable(error));
            return false;
        }
        return true;
    }

    QTemporaryDir dir;
    Theme theme;
    QQmlApplicationEngine engine;
    std::unique_ptr<QObject> object;
    QQuickWindow *window = nullptr;
};

} // namespace

class HelpTests : public QObject {
    Q_OBJECT

private slots:
    void initTestCase() {
        QQuickStyle::setStyle(QStringLiteral("Material"));
        for (const char *path : {":/fonts/kivireading-500.ttf", ":/fonts/kivireading-600.ttf",
                                 ":/fonts/kivireading-700.ttf", ":/fonts/petrona-semibold.ttf",
                                 ":/fonts/spacegrotesk-medium.ttf", ":/fonts/spacegrotesk-semibold.ttf"})
            QFontDatabase::addApplicationFont(QString::fromLatin1(path));
    }

    void helpStateComputesProblemsAndDot() {
        QJSEngine engine;
        const QJSValue state = loadScript(engine, QStringLiteral(":/help/HelpState.js"));
        QVERIFY(state.isObject());

        QCOMPARE(toStringList(jsVariant(state, "problems", {engine.toScriptValue(true), engine.toScriptValue(false)})),
                 QStringList{QStringLiteral("microphone")});
        QCOMPARE(toStringList(jsVariant(state, "problems", {engine.toScriptValue(false), engine.toScriptValue(true)})),
                 QStringList{QStringLiteral("offline")});
        QCOMPARE(toStringList(jsVariant(state, "problems", {engine.toScriptValue(true), engine.toScriptValue(true)})),
                 (QStringList{QStringLiteral("microphone"), QStringLiteral("offline")}));
        QCOMPARE(toStringList(jsVariant(state, "problems", {engine.toScriptValue(false), engine.toScriptValue(false)})),
                 QStringList());

        QCOMPARE(call(state, "title", {engine.toScriptValue(QStringLiteral("microphone"))}).toString(),
                 QStringLiteral("Kivi can't hear you"));
        QCOMPARE(call(state, "title", {engine.toScriptValue(QStringLiteral("offline"))}).toString(),
                 QStringLiteral("You're offline"));
        QCOMPARE(call(state, "line", {engine.toScriptValue(QStringLiteral("microphone")), engine.toScriptValue(true)}).toString(),
                 QStringLiteral("Microphone access is off for Kivi."));
        QCOMPARE(call(state, "line", {engine.toScriptValue(QStringLiteral("offline")), engine.toScriptValue(true)}).toString(),
                 QStringLiteral("Kivi keeps your takes. Retry them when you're back online."));
        QCOMPARE(call(state, "line", {engine.toScriptValue(QStringLiteral("offline")), engine.toScriptValue(false)}).toString(),
                 QStringLiteral("Reconnect before you dictate."));
        QCOMPARE(call(state, "accessibleText", {engine.toScriptValue(QStringLiteral("offline")), engine.toScriptValue(false)}).toString(),
                 QStringLiteral("You're offline. Reconnect before you dictate."));

        QJSValue empty = engine.evaluate(QStringLiteral("[]"));
        QJSValue both = engine.evaluate(QStringLiteral("[\"microphone\", \"offline\"]"));
        QCOMPARE(call(state, "dot", {both, engine.toScriptValue(false)}).toString(), QStringLiteral("attention"));
        QCOMPARE(call(state, "dot", {both, engine.toScriptValue(true)}).toString(), QStringLiteral("attention"));
        QCOMPARE(call(state, "dot", {empty, engine.toScriptValue(true)}).toString(), QStringLiteral("news"));
        QCOMPARE(call(state, "dot", {empty, engine.toScriptValue(false)}).toString(), QStringLiteral("none"));
        QCOMPARE(call(state, "buttonName", {engine.toScriptValue(QStringLiteral("attention"))}).toString(),
                 QStringLiteral("Help, something needs a look"));
        QCOMPARE(call(state, "buttonName", {engine.toScriptValue(QStringLiteral("news"))}).toString(),
                 QStringLiteral("Help, something new"));
        QCOMPARE(call(state, "buttonName", {engine.toScriptValue(QStringLiteral("none"))}).toString(),
                 QStringLiteral("Help"));

        QCOMPARE(call(state, "nextHighlight", {engine.toScriptValue(-1), engine.toScriptValue(true), engine.toScriptValue(4)}).toInt(), 0);
        QCOMPARE(call(state, "nextHighlight", {engine.toScriptValue(-1), engine.toScriptValue(false), engine.toScriptValue(4)}).toInt(), 3);
        QCOMPARE(call(state, "nextHighlight", {engine.toScriptValue(3), engine.toScriptValue(true), engine.toScriptValue(4)}).toInt(), 0);
        QCOMPARE(call(state, "nextHighlight", {engine.toScriptValue(0), engine.toScriptValue(false), engine.toScriptValue(4)}).toInt(), 3);
    }

    void helpKeysMatchWindowsRules() {
        QJSEngine engine;
        const QJSValue keys = loadScript(engine, QStringLiteral(":/help/HelpKeys.js"));
        QVERIFY(keys.isObject());

        const auto target = [&](const QJSValue &key, const QJSValue &modifiers, bool capturing = false) {
            return call(keys, "target", {key, modifiers, engine.toScriptValue(capturing)}).toString();
        };
        const QJSValue ctrl = jsValue(engine, QJsonObject{{QStringLiteral("ctrl"), true}});
        const QJSValue ctrlShift = jsValue(engine, QJsonObject{{QStringLiteral("ctrl"), true}, {QStringLiteral("shift"), true}});

        QCOMPARE(target(engine.toScriptValue(QStringLiteral("/")), ctrl), QStringLiteral("shortcuts"));
        QCOMPARE(target(engine.toScriptValue(QStringLiteral("/")), ctrlShift), QStringLiteral("menu"));
        QCOMPARE(target(engine.toScriptValue(QStringLiteral(",")), ctrl), QStringLiteral("settings"));

        // Qt key codes and modifier flags from a key event.
        QCOMPARE(target(engine.toScriptValue(0x2f), engine.toScriptValue(0x04000000)), QStringLiteral("shortcuts"));
        QCOMPARE(target(engine.toScriptValue(0x3f), engine.toScriptValue(0x04000000 | 0x02000000)), QStringLiteral("menu"));
        QCOMPARE(target(engine.toScriptValue(0x2c), engine.toScriptValue(0x04000000)), QStringLiteral("settings"));
        QCOMPARE(target(engine.toScriptValue(QStringLiteral("/")), engine.toScriptValue(QStringLiteral("Ctrl"))),
                 QStringLiteral("shortcuts"));
        QCOMPARE(target(engine.toScriptValue(QStringLiteral("/")), engine.toScriptValue(QStringLiteral("Ctrl+Shift"))),
                 QStringLiteral("menu"));

        // Capturing hotkey fields suppress help keys entirely.
        QCOMPARE(target(engine.toScriptValue(QStringLiteral("/")), ctrl, true), QString());
        QCOMPARE(target(engine.toScriptValue(QStringLiteral("/")), ctrlShift, true), QString());
        QCOMPARE(target(engine.toScriptValue(QStringLiteral(",")), ctrl, true), QString());

        // Bare "?" is never a help key and other modifier combinations do nothing.
        QCOMPARE(target(engine.toScriptValue(QStringLiteral("?")), engine.evaluate(QStringLiteral("({})"))), QString());
        QCOMPARE(target(engine.toScriptValue(QStringLiteral("/")), engine.evaluate(QStringLiteral("({})"))), QString());
        QCOMPARE(target(engine.toScriptValue(QStringLiteral("/")), jsValue(engine, QJsonObject{{QStringLiteral("ctrl"), true}, {QStringLiteral("alt"), true}})), QString());
        QCOMPARE(target(engine.toScriptValue(QStringLiteral("/")), jsValue(engine, QJsonObject{{QStringLiteral("alt"), true}})), QString());
        QCOMPARE(target(engine.toScriptValue(QStringLiteral("/")), jsValue(engine, QJsonObject{{QStringLiteral("ctrl"), true}, {QStringLiteral("meta"), true}})), QString());
        QCOMPARE(target(engine.toScriptValue(QStringLiteral(",")), ctrlShift), QString());
        QCOMPARE(target(engine.toScriptValue(QStringLiteral(",")), jsValue(engine, QJsonObject{{QStringLiteral("shift"), true}})), QString());
        QCOMPARE(target(engine.toScriptValue(QStringLiteral("a")), ctrlShift), QString());

        const QJSValue none = engine.evaluate(QStringLiteral("({})"));
        QVERIFY(call(keys, "closesDialog", {engine.toScriptValue(QStringLiteral("Escape")), none}).toBool());
        QVERIFY(call(keys, "closesDialog", {engine.toScriptValue(0x01000000), engine.toScriptValue(0)}).toBool());
        QVERIFY(!call(keys, "closesDialog", {engine.toScriptValue(QStringLiteral("Escape")), ctrl}).toBool());
        QVERIFY(!call(keys, "closesDialog", {engine.toScriptValue(QStringLiteral("Escape")), jsValue(engine, QJsonObject{{QStringLiteral("shift"), true}})}).toBool());
        QVERIFY(!call(keys, "closesDialog", {engine.toScriptValue(QStringLiteral("a")), none}).toBool());

        QCOMPARE(keys.property("ShortcutsSequence").toString(), QStringLiteral("Ctrl+/"));
        QCOMPARE(keys.property("MenuSequence").toString(), QStringLiteral("Ctrl+Shift+/"));
        QCOMPARE(keys.property("SettingsSequence").toString(), QStringLiteral("Ctrl+,"));
    }

    void howToScriptMatchesSourceCopy() {
        QJSEngine engine;
        const QJSValue script = loadScript(engine, QStringLiteral(":/help/HowToScript.js"));
        QVERIFY(script.isObject());

        const QJsonObject standard{
            {QStringLiteral("kivi"), QJsonArray{QStringLiteral("Right Alt")}},
            {QStringLiteral("heyKivi"), QJsonArray{QStringLiteral("Super"), QStringLiteral("Alt"), QStringLiteral("E")}},
            {QStringLiteral("holdable"), true},
            {QStringLiteral("escCancels"), true},
        };
        QJSValue keys = call(script, "resolveKeys", {engine.evaluate(QStringLiteral("undefined")),
                                                      engine.evaluate(QStringLiteral("undefined")),
                                                      engine.evaluate(QStringLiteral("undefined")),
                                                      engine.evaluate(QStringLiteral("undefined"))});
        QCOMPARE(keys.toVariant().toMap().value(QStringLiteral("kivi")).toStringList(), QStringList());
        QCOMPARE(keys.toVariant().toMap().value(QStringLiteral("heyKivi")).toStringList(), QStringList());
        QJSValue mapped = call(script, "resolveKeys",
                               {engine.evaluate(QStringLiteral("[\"⊞ Win\"]"))});
        QCOMPARE(mapped.toVariant().toMap().value(QStringLiteral("kivi")).toStringList(),
                 (QStringList{QStringLiteral("Super")}));
        QCOMPARE(keys.toVariant().toMap().value(QStringLiteral("holdable")).toBool(), true);
        QCOMPARE(keys.toVariant().toMap().value(QStringLiteral("escCancels")).toBool(), true);
        keys = jsValue(engine, standard);

        // Dictate, holdable.
        QJSValue dictate = call(script, "script", {engine.toScriptValue(QStringLiteral("dictate")), keys});
        QVariantMap dictateMap = dictate.toVariant().toMap();
        QCOMPARE(dictateMap.value(QStringLiteral("app")).toString(), QStringLiteral("Slack"));
        QCOMPARE(dictateMap.value(QStringLiteral("icon")).toString(), QStringLiteral("slack"));
        QCOMPARE(dictateMap.value(QStringLiteral("before")).toString(), QString());
        QCOMPARE(dictateMap.value(QStringLiteral("say")).toString(),
                 QStringLiteral("Hey team, the build is on QA. I'll share the link by five."));
        QCOMPARE(dictateMap.value(QStringLiteral("after")).toString(),
                 QStringLiteral("Hey team, the build is on QA. I'll share the link by 5."));
        QVariantList dictateSteps = dictateMap.value(QStringLiteral("steps")).toList();
        QCOMPARE(dictateSteps.size(), 2);
        QCOMPARE(call(script, "stepText", {dictate.property("steps").property(0)}).toString(),
                 QStringLiteral("Hold Right Alt and talk."));
        QCOMPARE(call(script, "stepText", {dictate.property("steps").property(1)}).toString(),
                 QStringLiteral("Let go and Kivi types it where your cursor is."));
        QCOMPARE(call(script, "stepAccessibleName", {engine.toScriptValue(0), dictate.property("steps").property(0)}).toString(),
                 QStringLiteral("1. Hold Right Alt and talk."));
        QCOMPARE(call(script, "tipText", {engine.toScriptValue(QStringLiteral("dictate")), keys}).toString(),
                 QStringLiteral("Or tap Right Alt to start, then tap it again to stop. To throw a take away, press esc."));

        // Tap-only and Esc cancel off.
        QJsonObject tapEscOff = standard;
        tapEscOff.insert(QStringLiteral("holdable"), false);
        tapEscOff.insert(QStringLiteral("escCancels"), false);
        QJSValue tapKeys = jsValue(engine, tapEscOff);
        QJSValue tapScript = call(script, "script", {engine.toScriptValue(QStringLiteral("dictate")), tapKeys});
        QCOMPARE(call(script, "stepText", {tapScript.property("steps").property(0)}).toString(),
                 QStringLiteral("Tap Right Alt and talk."));
        QCOMPARE(call(script, "stepText", {tapScript.property("steps").property(1)}).toString(),
                 QStringLiteral("Tap Right Alt again, and Kivi types it where your cursor is."));
        QCOMPARE(call(script, "tipText", {engine.toScriptValue(QStringLiteral("dictate")), tapKeys}).toString(), QString());
        QJsonObject tapEscOn = tapEscOff;
        tapEscOn.insert(QStringLiteral("escCancels"), true);
        QCOMPARE(call(script, "tipText", {engine.toScriptValue(QStringLiteral("dictate")), jsValue(engine, tapEscOn)}).toString(),
                 QStringLiteral("To throw a take away, press esc."));
        QVERIFY(call(script, "tip", {engine.toScriptValue(QStringLiteral("dictate")), jsValue(engine, tapEscOn)}).toVariant().toList().size() == 3);

        // Voice edit, bound to a multi-key Hey Kivi chord.
        QJsonObject multi = standard;
        multi.insert(QStringLiteral("kivi"), QJsonArray{QStringLiteral("Ctrl"), QStringLiteral("Alt"), QStringLiteral("Space")});
        multi.insert(QStringLiteral("heyKivi"), QJsonArray{QStringLiteral("Ctrl"), QStringLiteral("Alt"), QStringLiteral("H")});
        QJSValue multiKeys = jsValue(engine, multi);
        QJSValue edit = call(script, "script", {engine.toScriptValue(QStringLiteral("edit")), multiKeys});
        QVariantMap editMap = edit.toVariant().toMap();
        QCOMPARE(editMap.value(QStringLiteral("app")).toString(), QStringLiteral("Outlook"));
        QCOMPARE(editMap.value(QStringLiteral("icon")).toString(), QStringLiteral("outlook"));
        QCOMPARE(editMap.value(QStringLiteral("before")).toString(), QStringLiteral("hey can u send me the deck by tmrw? thx"));
        QCOMPARE(editMap.value(QStringLiteral("say")).toString(), QStringLiteral("Make that sound a little warmer"));
        QCOMPARE(editMap.value(QStringLiteral("after")).toString(),
                 QStringLiteral("Hi Ananya, could you send me the deck by tomorrow? Thanks so much!"));
        QCOMPARE(edit.property("steps").property("length").toInt(), 4);
        QCOMPARE(call(script, "stepText", {edit.property("steps").property(0)}).toString(),
                 QStringLiteral("Select the words to change."));
        QCOMPARE(call(script, "stepText", {edit.property("steps").property(1)}).toString(),
                 QStringLiteral("Press Ctrl + Alt + H together."));
        QCOMPARE(call(script, "stepText", {edit.property("steps").property(2)}).toString(),
                 QStringLiteral("Say the change."));
        QCOMPARE(call(script, "stepText", {edit.property("steps").property(3)}).toString(),
                 QStringLiteral("Tap Ctrl + Alt + H to finish."));
        QCOMPARE(call(script, "tipText", {engine.toScriptValue(QStringLiteral("edit")), multiKeys}).toString(),
                 QStringLiteral("With nothing selected, it changes the last thing Kivi typed for you in the past 15 minutes."));
        QCOMPARE(call(script, "demoKeys", {engine.toScriptValue(QStringLiteral("edit")), multiKeys, edit, engine.toScriptValue(-1)}).toVariant().toStringList(),
                 (QStringList{QStringLiteral("Ctrl"), QStringLiteral("Alt"), QStringLiteral("H")}));
        QCOMPARE(call(script, "demoKeys", {engine.toScriptValue(QStringLiteral("edit")), multiKeys, edit, engine.toScriptValue(1)}).toVariant().toStringList(),
                 (QStringList{QStringLiteral("Ctrl"), QStringLiteral("Alt"), QStringLiteral("H")}));

        // Hey Kivi, bound.
        QJSValue hey = call(script, "script", {engine.toScriptValue(QStringLiteral("hey")), multiKeys});
        QVariantMap heyMap = hey.toVariant().toMap();
        QCOMPARE(heyMap.value(QStringLiteral("app")).toString(), QStringLiteral("Outlook"));
        QCOMPARE(heyMap.value(QStringLiteral("say")).toString(),
                 QStringLiteral("Email Maya for design feedback by Thursday. We start building on Monday."));
        QCOMPARE(heyMap.value(QStringLiteral("after")).toString(),
                 QStringLiteral("Hi Maya,\n\nCould you share your feedback on the designs by Thursday? We start building on Monday.\n\nThanks,\nPranav"));
        QCOMPARE(call(script, "stepText", {hey.property("steps").property(0)}).toString(),
                 QStringLiteral("Click where the words should go."));
        QCOMPARE(call(script, "stepText", {hey.property("steps").property(1)}).toString(),
                 QStringLiteral("Press Ctrl + Alt + H with nothing selected."));
        QCOMPARE(call(script, "stepText", {hey.property("steps").property(2)}).toString(),
                 QStringLiteral("Say what you want."));
        QCOMPARE(call(script, "stepText", {hey.property("steps").property(3)}).toString(),
                 QStringLiteral("Tap Ctrl + Alt + H to finish."));
        QCOMPARE(call(script, "tipText", {engine.toScriptValue(QStringLiteral("hey")), multiKeys}).toString(),
                 QStringLiteral("Ask it anything. If Kivi typed here in the last 15 minutes, it edits that instead."));

        // Hey Kivi unbound.
        QJsonObject unbound = multi;
        unbound.insert(QStringLiteral("heyKivi"), QJsonArray{});
        QJSValue unboundKeys = jsValue(engine, unbound);
        QJSValue editUnbound = call(script, "script", {engine.toScriptValue(QStringLiteral("edit")), unboundKeys});
        QCOMPARE(call(script, "stepText", {editUnbound.property("steps").property(1)}).toString(),
                 QStringLiteral("Turn on the Hey Kivi key in Settings first."));
        QCOMPARE(call(script, "stepText", {editUnbound.property("steps").property(3)}).toString(),
                 QStringLiteral("Tap Ctrl + Alt + Space to finish."));
        QJSValue heyUnbound = call(script, "script", {engine.toScriptValue(QStringLiteral("hey")), unboundKeys});
        QCOMPARE(call(script, "stepText", {heyUnbound.property("steps").property(1)}).toString(),
                 QStringLiteral("Turn on the Hey Kivi key in Settings first."));
        QCOMPARE(call(script, "stepText", {heyUnbound.property("steps").property(3)}).toString(),
                 QStringLiteral("Tap Ctrl + Alt + Space to finish."));
        QCOMPARE(call(script, "demoKeys", {engine.toScriptValue(QStringLiteral("edit")), unboundKeys, editUnbound, engine.toScriptValue(-1)}).toVariant().toStringList(),
                 (QStringList{QStringLiteral("Ctrl"), QStringLiteral("Alt"), QStringLiteral("Space")}));
        QCOMPARE(call(script, "demoKeys", {engine.toScriptValue(QStringLiteral("dictate")), keys, dictate, engine.toScriptValue(1)}).toVariant().toStringList(),
                 (QStringList{QStringLiteral("Right Alt")}));

        // Tokens rebuild the same text for layout.
        for (int i = 0; i < dictate.property("steps").property("length").toInt(); ++i) {
            const QJSValue step = dictate.property("steps").property(i);
            const QJSValue tokens = call(script, "stepTokens", {step});
            QCOMPARE(call(script, "tokensText", {tokens}).toString(), call(script, "stepText", {step}).toString());
        }
        for (const char *tab : {"dictate", "edit", "hey"}) {
            const QJSValue tokens = call(script, "tipTokens", {engine.toScriptValue(QString::fromLatin1(tab)), multiKeys});
            QCOMPARE(call(script, "tokensText", {tokens}).toString(),
                     call(script, "tipText", {engine.toScriptValue(QString::fromLatin1(tab)), multiKeys}).toString());
        }
        QCOMPARE(call(script, "spoken", {engine.toScriptValue(QStringLiteral("⊞ Win + L Alt"))}).toString(),
                 QStringLiteral("Super + L Alt"));
    }

    void howToTimelineExactBeats() {
        QJSEngine engine;
        const QJSValue timeline = loadScript(engine, QStringLiteral(":/help/HowToTimeline.js"));
        QVERIFY(timeline.isObject());

        QCOMPARE(timeline.property("Tabs").toVariant().toStringList(),
                 (QStringList{QStringLiteral("dictate"), QStringLiteral("edit"), QStringLiteral("hey")}));

        const auto frameAt = [&](const char *tab, int ms) {
            return call(timeline, "at", {engine.toScriptValue(QString::fromLatin1(tab)), engine.toScriptValue(ms)}).toVariant().toMap();
        };
        const auto check = [&](const char *tab, int ms, const QString &phase, int step, bool keysDown) {
            const QVariantMap frame = frameAt(tab, ms);
            QCOMPARE(frame.value(QStringLiteral("phase")).toString(), phase);
            QCOMPARE(frame.value(QStringLiteral("step")).toInt(), step);
            QCOMPARE(frame.value(QStringLiteral("keysDown")).toBool(), keysDown);
        };

        check("dictate", 0, "start", -1, false);
        check("dictate", 499, "start", -1, false);
        check("dictate", 500, "listen", 0, true);
        check("dictate", 2599, "listen", 0, true);
        check("dictate", 2600, "type", 1, false);
        check("dictate", 3399, "type", 1, false);
        check("dictate", 3400, "done", 2, false);

        check("edit", 0, "start", -1, false);
        check("edit", 499, "start", -1, false);
        check("edit", 500, "select", 0, false);
        check("edit", 1499, "select", 0, false);
        check("edit", 1500, "listenSelection", 1, true);
        check("edit", 1799, "listenSelection", 1, true);
        check("edit", 1800, "listenSelection", 1, false);
        check("edit", 1899, "listenSelection", 1, false);
        check("edit", 1900, "listenSelection", 2, false);
        check("edit", 3699, "listenSelection", 2, false);
        check("edit", 3700, "morph", 3, true);
        check("edit", 3899, "morph", 3, true);
        check("edit", 3900, "morph", 3, false);
        check("edit", 4699, "morph", 3, false);
        check("edit", 4700, "done", 4, false);

        check("hey", 0, "start", -1, false);
        check("hey", 499, "start", -1, false);
        check("hey", 500, "caret", 0, false);
        check("hey", 1499, "caret", 0, false);
        check("hey", 1500, "listen", 1, true);
        check("hey", 1799, "listen", 1, true);
        check("hey", 1800, "listen", 1, false);
        check("hey", 1900, "listen", 2, false);
        check("hey", 4099, "listen", 2, false);
        check("hey", 4100, "type", 3, true);
        check("hey", 4300, "type", 3, false);
        check("hey", 5199, "type", 3, false);
        check("hey", 5200, "done", 4, false);

        QCOMPARE(call(timeline, "beats", {engine.toScriptValue(QStringLiteral("dictate"))}).property("length").toInt(), 3);
        QCOMPARE(call(timeline, "beats", {engine.toScriptValue(QStringLiteral("edit"))}).property("length").toInt(), 7);
        QCOMPARE(call(timeline, "beats", {engine.toScriptValue(QStringLiteral("hey"))}).property("length").toInt(), 7);
        const QVariantMap finished = call(timeline, "finishedFrame").toVariant().toMap();
        QCOMPARE(finished.value(QStringLiteral("phase")).toString(), QStringLiteral("done"));
        QCOMPARE(finished.value(QStringLiteral("step")).toInt(), 99);

        const QJSValue listen = call(timeline, "at", {engine.toScriptValue(QStringLiteral("dictate")), engine.toScriptValue(600)});
        QVERIFY(call(timeline, "caretShown", {listen}).toBool());
        QVERIFY(call(timeline, "listening", {listen}).toBool());
        QVERIFY(!call(timeline, "selected", {listen}).toBool());
        QVERIFY(!call(timeline, "newShown", {listen}).toBool());
        QVERIFY(!call(timeline, "washed", {listen}).toBool());
        const QJSValue select = call(timeline, "at", {engine.toScriptValue(QStringLiteral("edit")), engine.toScriptValue(700)});
        QVERIFY(call(timeline, "selected", {select}).toBool());
        QVERIFY(!call(timeline, "caretShown", {select}).toBool());
        const QJSValue morph = call(timeline, "at", {engine.toScriptValue(QStringLiteral("edit")), engine.toScriptValue(3800)});
        QVERIFY(call(timeline, "newShown", {morph}).toBool());
        QVERIFY(call(timeline, "washed", {morph}).toBool());
        QVERIFY(!call(timeline, "caretShown", {morph}).toBool());
        const QJSValue done = call(timeline, "at", {engine.toScriptValue(QStringLiteral("edit")), engine.toScriptValue(4800)});
        QVERIFY(call(timeline, "newShown", {done}).toBool());
        QVERIFY(!call(timeline, "washed", {done}).toBool());
    }

    void shortcutCatalogBuildsRowsFromLiveBindings() {
        QJSEngine engine;
        const QJSValue catalog = loadScript(engine, QStringLiteral(":/help/ShortcutCatalog.js"));
        QVERIFY(catalog.isObject());

        QJsonObject allCaps;
        for (const char *key : {"goToPage", "settings", "toggleSidebar", "help", "thisList",
                                "historySearch", "historyMove", "historyOpenClose", "historyCopy",
                                "historyOriginalFinal", "historyDelete", "historyUndoDelete",
                                "shortcutsNew", "shortcutsSave", "shortcutsDelete"})
            allCaps.insert(QString::fromLatin1(key), true);

        // KDE/GNOME binding + multi-key Hey Kivi + paste-last + five sidebar sections.
        QJsonObject kde{
            {QStringLiteral("dictate"), QJsonArray{QStringLiteral("Ctrl"), QStringLiteral("Alt"), QStringLiteral("Space")}},
            {QStringLiteral("holdable"), true},
            {QStringLiteral("heyKivi"), QJsonArray{QStringLiteral("Ctrl"), QStringLiteral("Alt"), QStringLiteral("H")}},
            {QStringLiteral("escCancels"), true},
            {QStringLiteral("pasteLast"), QJsonArray{QStringLiteral("Ctrl"), QStringLiteral("Shift"), QStringLiteral("V")}},
            {QStringLiteral("sidebarSectionCount"), 5},
        };
        QJSValue columns = call(catalog, "groups", {jsValue(engine, kde), jsValue(engine, allCaps)});
        QVariantList columnList = columns.toVariant().toList();
        QCOMPARE(columnList.size(), 2);

        const auto groupAt = [](const QVariant &column, int index) {
            return column.toList().at(index).toMap();
        };
        const auto rowAt = [](const QVariantMap &group, int index) {
            return group.value(QStringLiteral("rows")).toList().at(index).toMap();
        };

        QVariantMap talking = groupAt(columnList.at(0), 0);
        QCOMPARE(talking.value(QStringLiteral("title")).toString(), QStringLiteral("Talking, in any app"));
        QVariantList talkingRows = talking.value(QStringLiteral("rows")).toList();
        QCOMPARE(talkingRows.size(), 4);
        QCOMPARE(rowAt(talking, 0).value(QStringLiteral("title")).toString(), QStringLiteral("Dictate"));
        QCOMPARE(rowAt(talking, 0).value(QStringLiteral("keys")).toStringList(),
                 (QStringList{QStringLiteral("Ctrl"), QStringLiteral("Alt"), QStringLiteral("Space")}));
        QCOMPARE(rowAt(talking, 0).value(QStringLiteral("note")).toString(),
                 QStringLiteral("hold, or tap to start and stop"));
        QCOMPARE(rowAt(talking, 1).value(QStringLiteral("title")).toString(), QStringLiteral("Hey Kivi and voice edit"));
        QCOMPARE(rowAt(talking, 1).value(QStringLiteral("note")).toString(), QStringLiteral("together"));
        QCOMPARE(rowAt(talking, 2).value(QStringLiteral("title")).toString(), QStringLiteral("Cancel a take"));
        QCOMPARE(rowAt(talking, 2).value(QStringLiteral("keys")).toStringList(), QStringList{QStringLiteral("Esc")});
        QCOMPARE(rowAt(talking, 3).value(QStringLiteral("title")).toString(), QStringLiteral("Paste your last take"));
        QCOMPARE(rowAt(talking, 3).value(QStringLiteral("keys")).toStringList(),
                 (QStringList{QStringLiteral("Ctrl"), QStringLiteral("Shift"), QStringLiteral("V")}));

        QVariantMap kivi = groupAt(columnList.at(0), 1);
        QCOMPARE(kivi.value(QStringLiteral("title")).toString(), QStringLiteral("In Kivi"));
        QVariantList kiviRows = kivi.value(QStringLiteral("rows")).toList();
        QCOMPARE(kiviRows.size(), 5);
        QCOMPARE(rowAt(kivi, 0).value(QStringLiteral("title")).toString(), QStringLiteral("Go to a page"));
        QCOMPARE(rowAt(kivi, 0).value(QStringLiteral("keys")).toStringList(),
                 (QStringList{QStringLiteral("Ctrl"), QStringLiteral("1–5")}));
        QCOMPARE(rowAt(kivi, 0).value(QStringLiteral("note")).toString(), QStringLiteral("in sidebar order"));
        QCOMPARE(rowAt(kivi, 1).value(QStringLiteral("title")).toString(), QStringLiteral("Settings"));
        QCOMPARE(rowAt(kivi, 1).value(QStringLiteral("keys")).toStringList(), (QStringList{QStringLiteral("Ctrl"), QStringLiteral(",")}));
        QCOMPARE(rowAt(kivi, 2).value(QStringLiteral("title")).toString(), QStringLiteral("Show or hide the sidebar"));
        QCOMPARE(rowAt(kivi, 2).value(QStringLiteral("keys")).toStringList(), (QStringList{QStringLiteral("Ctrl"), QStringLiteral("\\")}));
        QCOMPARE(rowAt(kivi, 3).value(QStringLiteral("title")).toString(), QStringLiteral("Help"));
        QCOMPARE(rowAt(kivi, 3).value(QStringLiteral("keys")).toStringList(), (QStringList{QStringLiteral("Ctrl"), QStringLiteral("?")}));
        QCOMPARE(rowAt(kivi, 4).value(QStringLiteral("title")).toString(), QStringLiteral("This list"));
        QCOMPARE(rowAt(kivi, 4).value(QStringLiteral("keys")).toStringList(), (QStringList{QStringLiteral("Ctrl"), QStringLiteral("/")}));

        QVariantMap history = groupAt(columnList.at(1), 0);
        QCOMPARE(history.value(QStringLiteral("title")).toString(), QStringLiteral("In History"));
        QCOMPARE(history.value(QStringLiteral("rows")).toList().size(), 7);
        QCOMPARE(rowAt(history, 0).value(QStringLiteral("title")).toString(), QStringLiteral("Search"));
        QCOMPARE(rowAt(history, 0).value(QStringLiteral("keys")).toStringList(), (QStringList{QStringLiteral("Ctrl"), QStringLiteral("F")}));
        QCOMPARE(rowAt(history, 1).value(QStringLiteral("title")).toString(), QStringLiteral("Move between takes"));
        QCOMPARE(rowAt(history, 1).value(QStringLiteral("keys")).toStringList(), (QStringList{QStringLiteral("↑"), QStringLiteral("↓")}));
        QCOMPARE(rowAt(history, 2).value(QStringLiteral("title")).toString(), QStringLiteral("Open or close a take"));
        QCOMPARE(rowAt(history, 2).value(QStringLiteral("keys")).toStringList(), QStringList{QStringLiteral("Space")});
        QCOMPARE(rowAt(history, 3).value(QStringLiteral("title")).toString(), QStringLiteral("Copy the take"));
        QCOMPARE(rowAt(history, 3).value(QStringLiteral("note")).toString(), QStringLiteral("or Ctrl+C"));
        QCOMPARE(rowAt(history, 4).value(QStringLiteral("title")).toString(), QStringLiteral("Original or final text"));
        QCOMPARE(rowAt(history, 4).value(QStringLiteral("keys")).toStringList(), (QStringList{QStringLiteral("←"), QStringLiteral("→")}));
        QCOMPARE(rowAt(history, 4).value(QStringLiteral("note")).toString(), QStringLiteral("in an open take"));
        QCOMPARE(rowAt(history, 5).value(QStringLiteral("title")).toString(), QStringLiteral("Delete the take"));
        QCOMPARE(rowAt(history, 5).value(QStringLiteral("keys")).toStringList(), (QStringList{QStringLiteral("Ctrl"), QStringLiteral("Backspace")}));
        QCOMPARE(rowAt(history, 6).value(QStringLiteral("title")).toString(), QStringLiteral("Undo a delete"));
        QCOMPARE(rowAt(history, 6).value(QStringLiteral("keys")).toStringList(), (QStringList{QStringLiteral("Ctrl"), QStringLiteral("Z")}));

        QVariantMap shortcuts = groupAt(columnList.at(1), 1);
        QCOMPARE(shortcuts.value(QStringLiteral("title")).toString(), QStringLiteral("In Shortcuts"));
        QCOMPARE(shortcuts.value(QStringLiteral("rows")).toList().size(), 3);
        QCOMPARE(rowAt(shortcuts, 0).value(QStringLiteral("title")).toString(), QStringLiteral("New shortcut"));
        QCOMPARE(rowAt(shortcuts, 0).value(QStringLiteral("keys")).toStringList(), (QStringList{QStringLiteral("Ctrl"), QStringLiteral("N")}));
        QCOMPARE(rowAt(shortcuts, 1).value(QStringLiteral("title")).toString(), QStringLiteral("Save"));
        QCOMPARE(rowAt(shortcuts, 1).value(QStringLiteral("keys")).toStringList(), (QStringList{QStringLiteral("Ctrl"), QStringLiteral("Enter")}));
        QCOMPARE(rowAt(shortcuts, 2).value(QStringLiteral("title")).toString(), QStringLiteral("Delete the shortcut"));
        QCOMPARE(rowAt(shortcuts, 2).value(QStringLiteral("note")).toString(), QStringLiteral("Ctrl+Z undoes it"));

        // Spoken row names.
        QVariantMap dictateRow = rowAt(talking, 0);
        QVariantMap cancelRow = rowAt(talking, 2);
        QVariantMap copyRow = rowAt(history, 3);
        const QJSValue dictateJs = jsValue(engine, QJsonObject{{QStringLiteral("title"), QStringLiteral("Dictate")},
                                                               {QStringLiteral("keys"), QJsonArray{QStringLiteral("Ctrl"), QStringLiteral("Alt"), QStringLiteral("Space")}},
                                                               {QStringLiteral("note"), QStringLiteral("hold, or tap to start and stop")}});
        QCOMPARE(call(catalog, "spokenName", {dictateJs}).toString(),
                 QStringLiteral("Dictate, Ctrl Alt Space, hold, or tap to start and stop"));
        const QJSValue cancelJs = jsValue(engine, QJsonObject{{QStringLiteral("title"), QStringLiteral("Cancel a take")},
                                                              {QStringLiteral("keys"), QJsonArray{QStringLiteral("Esc")}},
                                                              {QStringLiteral("note"), QJsonValue::Null}});
        QCOMPARE(call(catalog, "spokenName", {cancelJs}).toString(), QStringLiteral("Cancel a take, Esc"));
        const QJSValue copyJs = jsValue(engine, QJsonObject{{QStringLiteral("title"), QStringLiteral("Copy the take")},
                                                            {QStringLiteral("keys"), QJsonArray{QStringLiteral("Enter")}},
                                                            {QStringLiteral("note"), QStringLiteral("or Ctrl+C")}});
        QCOMPARE(call(catalog, "spokenName", {copyJs}).toString(), QStringLiteral("Copy the take, Enter, or Ctrl+C"));
        QCOMPARE(call(catalog, "spokenName", {jsValue(engine, QJsonObject::fromVariantMap(copyRow))}).toString(),
                 call(catalog, "spokenName", {copyJs}).toString());
        QCOMPARE(call(catalog, "spokenName", {jsValue(engine, QJsonObject::fromVariantMap(cancelRow))}).toString(),
                 call(catalog, "spokenName", {cancelJs}).toString());
        QCOMPARE(call(catalog, "spokenName", {jsValue(engine, QJsonObject::fromVariantMap(dictateRow))}).toString(),
                 call(catalog, "spokenName", {dictateJs}).toString());

        // Hyprland/sway/X11: single Right Alt hold key, unbound Hey Kivi, no paste-last.
        QJsonObject hypr{
            {QStringLiteral("dictate"), QJsonArray{QStringLiteral("Right Alt")}},
            {QStringLiteral("holdable"), false},
            {QStringLiteral("heyKivi"), QJsonArray{}},
            {QStringLiteral("escCancels"), true},
            {QStringLiteral("pasteLast"), QJsonValue::Null},
            {QStringLiteral("sidebarSectionCount"), 12},
        };
        QJSValue hyprColumns = call(catalog, "groups", {jsValue(engine, hypr), jsValue(engine, allCaps)});
        QVariantMap hyprTalking = groupAt(hyprColumns.toVariant().toList().at(0), 0);
        QVariantList hyprRows = hyprTalking.value(QStringLiteral("rows")).toList();
        QCOMPARE(hyprRows.size(), 2);
        QCOMPARE(hyprRows.at(0).toMap().value(QStringLiteral("title")).toString(), QStringLiteral("Dictate"));
        QCOMPARE(hyprRows.at(0).toMap().value(QStringLiteral("keys")).toStringList(), QStringList{QStringLiteral("Right Alt")});
        QCOMPARE(hyprRows.at(0).toMap().value(QStringLiteral("note")).toString(), QStringLiteral("tap to start and stop"));
        QCOMPARE(hyprRows.at(1).toMap().value(QStringLiteral("title")).toString(), QStringLiteral("Cancel a take"));
        QVariantMap hyprKivi = groupAt(hyprColumns.toVariant().toList().at(0), 1);
        QCOMPARE(hyprKivi.value(QStringLiteral("rows")).toList().at(0).toMap().value(QStringLiteral("keys")).toStringList(),
                 (QStringList{QStringLiteral("Ctrl"), QStringLiteral("1–9")}));

        // Single-key Hey Kivi has no "together" note.
        QJsonObject single = kde;
        single.insert(QStringLiteral("heyKivi"), QJsonArray{QStringLiteral("Right Alt")});
        QVariantMap singleTalking = groupAt(call(catalog, "groups", {jsValue(engine, single), jsValue(engine, allCaps)}).toVariant().toList().at(0), 0);
        QVERIFY(singleTalking.value(QStringLiteral("rows")).toList().at(1).toMap().value(QStringLiteral("note")).isNull());

        // Capability flags hide rows and empty groups or columns.
        QJsonObject partialCaps{
            {QStringLiteral("settings"), true},
            {QStringLiteral("thisList"), true},
        };
        QJSValue partial = call(catalog, "groups", {jsValue(engine, kde), jsValue(engine, partialCaps)});
        QVariantList partialColumns = partial.toVariant().toList();
        QCOMPARE(partialColumns.size(), 1);
        QCOMPARE(partialColumns.at(0).toList().size(), 2);
        QVariantList partialKiviRows = partialColumns.at(0).toList().at(1).toMap().value(QStringLiteral("rows")).toList();
        QCOMPARE(partialKiviRows.size(), 2);
        QCOMPARE(partialKiviRows.at(0).toMap().value(QStringLiteral("title")).toString(), QStringLiteral("Settings"));
        QCOMPARE(partialKiviRows.at(1).toMap().value(QStringLiteral("title")).toString(), QStringLiteral("This list"));

        QJsonObject none = kde;
        none.insert(QStringLiteral("escCancels"), false);
        QJsonObject emptyCaps;
        QVariantList onlyTalking = call(catalog, "groups", {jsValue(engine, none), jsValue(engine, emptyCaps)}).toVariant().toList();
        QCOMPARE(onlyTalking.size(), 1);
        QCOMPARE(onlyTalking.at(0).toList().size(), 1);
        QCOMPARE(onlyTalking.at(0).toList().at(0).toMap().value(QStringLiteral("title")).toString(),
                 QStringLiteral("Talking, in any app"));

        // Go to a page hides with no sidebar sections.
        QJsonObject noSections = kde;
        noSections.insert(QStringLiteral("sidebarSectionCount"), 0);
        QVariantMap noSectionsKivi = groupAt(call(catalog, "groups", {jsValue(engine, noSections), jsValue(engine, allCaps)}).toVariant().toList().at(0), 1);
        QCOMPARE(noSectionsKivi.value(QStringLiteral("rows")).toList().at(0).toMap().value(QStringLiteral("title")).toString(),
                 QStringLiteral("Settings"));

        // Paste-last only appears with a valid modifier + single key chord.
        for (const QJsonValue &bad : {QJsonValue(QStringLiteral("Ctrl")), QJsonValue(QJsonArray{QStringLiteral("Ctrl")}),
                                      QJsonValue(QJsonArray{QStringLiteral("Ctrl"), QStringLiteral("Alt")}),
                                      QJsonValue(QJsonArray{QStringLiteral("Ctrl"), QStringLiteral("V"), QStringLiteral("B")}),
                                      QJsonValue(QJsonArray{QStringLiteral("Ctrl"), QStringLiteral("Alt"), QStringLiteral("Space")}),
                                      QJsonValue(QJsonArray{QStringLiteral("Ctrl"), QStringLiteral("F12")}),
                                      QJsonValue(QStringLiteral("Ctrl+F12")),
                                      QJsonValue(QStringLiteral("NotAChord"))}) {
            QJsonObject broken = kde;
            broken.insert(QStringLiteral("pasteLast"), bad);
            QVariantMap talkingBroken = groupAt(call(catalog, "groups", {jsValue(engine, broken), jsValue(engine, allCaps)}).toVariant().toList().at(0), 0);
            for (const QVariant &row : talkingBroken.value(QStringLiteral("rows")).toList())
                QVERIFY(row.toMap().value(QStringLiteral("title")).toString() != QStringLiteral("Paste your last take"));
        }
        QJsonObject stringChord = kde;
        stringChord.insert(QStringLiteral("pasteLast"), QStringLiteral("Ctrl+Shift+V"));
        QVariantMap talkingString = groupAt(call(catalog, "groups", {jsValue(engine, stringChord), jsValue(engine, allCaps)}).toVariant().toList().at(0), 0);
        QCOMPARE(talkingString.value(QStringLiteral("rows")).toList().size(), 4);
        QCOMPARE(talkingString.value(QStringLiteral("rows")).toList().at(3).toMap().value(QStringLiteral("keys")).toStringList(),
                 (QStringList{QStringLiteral("Ctrl"), QStringLiteral("Shift"), QStringLiteral("V")}));
    }

    void helpComponentsLoadAndOpen() {
        HelpUi ui;
        QVERIFY2(ui.window != nullptr, qPrintable(ui.error));
        if (!ui.ready())
            QSKIP("window could not be activated offscreen");
        QVERIFY(ui.find(QStringLiteral("Sidebar.HelpButton")));
        QVERIFY(ui.find(QStringLiteral("helpMenu")));
        QVERIFY(ui.find(QStringLiteral("howToDialog")));
        QVERIFY(ui.find(QStringLiteral("shortcutsSheet")));
        QVERIFY(ui.openPopup(QStringLiteral("helpMenu")));
        QVERIFY(ui.item(QStringLiteral("HelpMenu.HowTo")));
        QVERIFY(ui.item(QStringLiteral("HelpMenu.Shortcuts")));
        QVERIFY(ui.item(QStringLiteral("HelpMenu.Report")));
        QVERIFY(ui.item(QStringLiteral("HelpMenu.Settings")));
        QObject *menu = ui.find(QStringLiteral("helpMenu"));
        menu->setProperty("opened", false);
        QVERIFY2(ui.openPopup(QStringLiteral("howToDialog")), qPrintable(ui.error));
        QVERIFY2(ui.item(QStringLiteral("HowTo.Step1")), qPrintable(ui.error));
        QVERIFY(ui.item(QStringLiteral("HowTo.Tip")));
        QVERIFY(ui.item(QStringLiteral("HowTo.GotIt")));
        QObject *howTo = ui.find(QStringLiteral("howToDialog"));
        howTo->setProperty("opened", false);
        QVERIFY(ui.openPopup(QStringLiteral("shortcutsSheet")));
        QVERIFY(ui.item(QStringLiteral("Dialog.Close")));
    }

    void menuReportsIssuesUrlAndKeyboard() {
        HelpUi ui;
        if (!ui.ready())
            QSKIP("window could not be activated offscreen");
        QObject *menu = ui.find(QStringLiteral("helpMenu"));
        QVERIFY(menu);
        QCOMPARE(menu->property("issuesUrl").toString(),
                 QStringLiteral("https://github.com/prathamdby/kivi-linux-desktop/issues"));
        QVERIFY(ui.find(QStringLiteral("HelpMenu.WhatsNew")) == nullptr);
        QVERIFY(ui.find(QStringLiteral("HelpMenu.EmailUs")) == nullptr);

        QVERIFY(ui.openPopup(QStringLiteral("helpMenu")));
        menu->setProperty("microphoneOff", true);
        menu->setProperty("offline", true);
        QTest::qWait(20);
        QVERIFY(ui.item(QStringLiteral("HelpMenu.Problem.Microphone")));
        QVERIFY(ui.item(QStringLiteral("HelpMenu.Problem.Offline")));
        QVERIFY(ui.item(QStringLiteral("HelpMenu.Fix.Microphone")));
        QCOMPARE(accessibleName(ui.item(QStringLiteral("HelpMenu.Fix.Microphone"))),
                 QStringLiteral("Fix: Kivi can't hear you"));

        QSignalSpy reported(menu, SIGNAL(reportProblemRequested(QString)));
        QSignalSpy howTo(menu, SIGNAL(howToRequested()));
        QSignalSpy fixed(menu, SIGNAL(fixRequested(QString)));
        QVERIFY(reported.isValid());
        QVERIFY(howTo.isValid());
        QVERIFY(fixed.isValid());

        ui.clickKey(menu, Qt::Key_Down);
        QCOMPARE(menu->property("highlightIndex").toInt(), 0);
        ui.clickKey(menu, Qt::Key_Down);
        QCOMPARE(menu->property("highlightIndex").toInt(), 1);
        ui.clickKey(menu, Qt::Key_Up);
        QCOMPARE(menu->property("highlightIndex").toInt(), 0);
        ui.clickKey(menu, Qt::Key_Return);
        QCOMPARE(howTo.count(), 1);
        QVERIFY(!menu->property("opened").toBool());

        const QString custom = QStringLiteral("https://example.invalid/kivi/issues");
        menu->setProperty("issuesUrl", custom);
        QVERIFY(ui.openPopup(QStringLiteral("helpMenu")));
        menu->setProperty("highlightIndex", 2);
        ui.clickKey(menu, Qt::Key_Space);
        QCOMPARE(reported.count(), 1);
        QCOMPARE(reported.at(0).at(0).toString(), custom);

        QVERIFY(ui.openPopup(QStringLiteral("helpMenu")));
        QObject *fix = ui.item(QStringLiteral("HelpMenu.Fix.Offline"));
        QVERIFY(fix);
        QVERIFY(QMetaObject::invokeMethod(fix, "clicked"));
        QCOMPARE(fixed.count(), 1);
        QCOMPARE(fixed.at(0).at(0).toString(), QStringLiteral("offline"));
        QVERIFY(!menu->property("opened").toBool());

        QVERIFY(ui.openPopup(QStringLiteral("helpMenu")));
        ui.clickKey(menu, Qt::Key_Escape);
        QVERIFY(!menu->property("opened").toBool());
    }

    void dialogKeysFollowWindowsLayer() {
        HelpUi ui;
        if (!ui.ready())
            QSKIP("window could not be activated offscreen");

        QObject *howTo = ui.find(QStringLiteral("howToDialog"));
        QVERIFY(howTo);
        const QVariantMap howToKeys = howTo->property("keys").toMap();
        QCOMPARE(howToKeys.value(QStringLiteral("kivi")).toStringList(),
                 (QStringList{QStringLiteral("Right Alt")}));
        QCOMPARE(howToKeys.value(QStringLiteral("heyKivi")).toStringList(),
                 (QStringList{QStringLiteral("Super"), QStringLiteral("Alt"), QStringLiteral("E")}));
        QVERIFY(ui.openPopup(QStringLiteral("howToDialog")));
        QQuickItem *playAgain = ui.item(QStringLiteral("HowTo.PlayAgain"));
        QVERIFY(playAgain);
        QVERIFY(QMetaObject::invokeMethod(howTo, "applyElapsed", Q_ARG(QVariant, QVariant(600))));
        QCOMPARE(howTo->property("elapsedMs").toInt(), 600);
        playAgain->forceActiveFocus();
        QVERIFY(QTest::qWaitFor([&] { return playAgain->hasActiveFocus(); }));
        ui.clickKey(howTo, Qt::Key_Return);
        QVERIFY(howTo->property("opened").toBool());
        QVERIFY(QTest::qWaitFor([&] { return howTo->property("elapsedMs").toInt() == 0; }));

        QQuickItem *gotIt = ui.item(QStringLiteral("HowTo.GotIt"));
        QVERIFY(gotIt);
        gotIt->forceActiveFocus();
        QVERIFY(QTest::qWaitFor([&] { return gotIt->hasActiveFocus(); }));
        ui.clickKey(howTo, Qt::Key_Return);
        QVERIFY(QTest::qWaitFor([&] { return !howTo->property("opened").toBool(); }));

        QVERIFY(ui.openPopup(QStringLiteral("howToDialog")));
        QQuickItem *content = howTo->property("contentItem").value<QQuickItem *>();
        if (content)
            content->forceActiveFocus();
        ui.clickKey(howTo, Qt::Key_Escape);
        QVERIFY(QTest::qWaitFor([&] { return !howTo->property("opened").toBool(); }));

        QObject *sheet = ui.find(QStringLiteral("shortcutsSheet"));
        QVERIFY(sheet);
        QVERIFY(ui.openPopup(QStringLiteral("shortcutsSheet")));
        QCOMPARE(accessibleName(ui.item(QStringLiteral("ShortcutRow.dictate"))),
                 QStringLiteral("Dictate, Right Alt, hold, or tap to start and stop"));
        QCOMPARE(accessibleName(ui.item(QStringLiteral("ShortcutRow.heyKivi"))),
                 QStringLiteral("Hey Kivi and voice edit, Super Alt E, together"));
        ui.clickKey(sheet, Qt::Key_Escape);
        QVERIFY(QTest::qWaitFor([&] { return !sheet->property("opened").toBool(); }));
        sheet->setProperty("heyKiviKeycaps", QStringList{});
        sheet->setProperty("dictateKeycaps", QStringList{QStringLiteral("Right Alt")});
        sheet->setProperty("holdable", false);
        sheet->setProperty("escCancels", true);
        sheet->setProperty("sidebarSectionCount", 5);
        QVariantMap caps;
        caps.insert(QStringLiteral("goToPage"), true);
        caps.insert(QStringLiteral("thisList"), true);
        sheet->setProperty("capabilities", caps);
        QVERIFY(ui.openPopup(QStringLiteral("shortcutsSheet")));
        QVERIFY(ui.item(QStringLiteral("ShortcutRow.dictate")));
        QVERIFY(ui.item(QStringLiteral("ShortcutRow.heyKivi")) == nullptr);
        ui.clickKey(sheet, Qt::Key_Return);
        QVERIFY(sheet->property("opened").toBool());
        ui.clickKey(sheet, Qt::Key_Escape);
        QVERIFY(QTest::qWaitFor([&] { return !sheet->property("opened").toBool(); }));
    }

    void newTextFadesAfterTheOldText() {
        HelpUi ui;
        QVERIFY2(ui.ready(), qPrintable(ui.error));
        QObject *howTo = ui.find(QStringLiteral("howToDialog"));
        QVERIFY(howTo);
        QVERIFY2(ui.openPopup(QStringLiteral("howToDialog")), qPrintable(ui.error));
        howTo->setProperty("tabIndex", 1);
        QVERIFY(QMetaObject::invokeMethod(howTo, "applyElapsed", Q_ARG(QVariant, QVariant(3800))));
        QObject *pause = howTo->findChild<QObject *>(QStringLiteral("howToNewFadeDelay"));
        QObject *motion = howTo->findChild<QObject *>(QStringLiteral("howToNewFadeMotion"));
        QVERIFY(pause && motion);
        QCOMPARE(pause->property("duration").toInt(), 130);
        QCOMPARE(motion->property("duration").toInt(), 200);

        QVERIFY(QMetaObject::invokeMethod(howTo, "applyElapsed", Q_ARG(QVariant, QVariant(4800))));
        QCOMPARE(pause->property("duration").toInt(), 0);
        howTo->setProperty("tabIndex", 0);
        QVERIFY(QMetaObject::invokeMethod(howTo, "applyElapsed", Q_ARG(QVariant, QVariant(600))));
        QCOMPARE(pause->property("duration").toInt(), 0);
    }
};

QTEST_MAIN(HelpTests)
#include "help_tests.moc"
