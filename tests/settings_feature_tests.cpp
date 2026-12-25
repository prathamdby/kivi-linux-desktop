// Settings parts: chords, the Shortcuts view model, autostart, the mic test,
// the screen-context default and every Settings QML component.

#include "audio/mic_test.h"
#include "core/hotkey_chords.h"
#include "core/settings_panes.h"
#include "desktop/autostart.h"
#include "store/screen_context_default.h"
#include "ui/hotkey_settings.h"
#include "ui/theme.h"

#include <QAccessible>
#include <QDir>
#include <QFile>
#include <QFontDatabase>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeyEvent>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

#include <memory>

using namespace Kivi;

namespace {

HotkeyChord chord(const QString &storage) {
    return parseHotkeyChord(storage).value_or(HotkeyChord{});
}

bool writeFile(const QString &path, const QByteArray &data) {
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(data) == data.size();
}

QByteArray readFile(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

QQuickItem *findItem(QQuickItem *root, const QString &name) {
    if (!root)
        return nullptr;
    if (root->objectName() == name)
        return root;
    for (QQuickItem *child : root->childItems()) {
        if (QQuickItem *found = findItem(child, name))
            return found;
    }
    return nullptr;
}

QString textOf(QQuickItem *item) {
    return item ? item->property("text").toString() : QString();
}

QString accessibleName(QQuickItem *item) {
    QAccessibleInterface *iface = item ? QAccessible::queryAccessibleInterface(item) : nullptr;
    return iface ? iface->text(QAccessible::Name) : QString();
}

// A themed window holding one Settings component, set up as Main.qml is.
struct Scene {
    QTemporaryDir themeDir;
    Theme theme{themeDir.path()};
    QQmlEngine engine;
    QQuickWindow window;
    QQuickItem *host = nullptr;

    explicit Scene(const QString &appearance = QStringLiteral("light"), const QSize &size = {860, 680}) {
        theme.setAppearance(appearance);
        engine.rootContext()->setContextProperty(QStringLiteral("theme"), &theme);
        window.resize(size);
        window.setColor(theme.background());
        QQmlComponent component(&engine);
        component.setData("import QtQuick\nimport QtQuick.Controls.Material\n"
                          "Item { Material.theme: theme.light ? Material.Light : Material.Dark; "
                          "Material.accent: theme.accent }",
                          QUrl());
        host = qobject_cast<QQuickItem *>(component.create(engine.rootContext()));
        host->setParent(window.contentItem());
        host->setParentItem(window.contentItem());
        host->setSize(size);
    }

    QQuickItem *add(const QString &name, const QVariantMap &properties = {}, QQuickItem *parent = nullptr,
                    const QSizeF &size = {}) {
        QQmlComponent component(&engine, QUrl(QStringLiteral("qrc:/settings/%1.qml").arg(name)));
        QObject *object = component.createWithInitialProperties(properties, engine.rootContext());
        auto *item = qobject_cast<QQuickItem *>(object);
        if (!item) {
            qWarning() << component.errorString();
            return nullptr;
        }
        QQuickItem *into = parent ? parent : host;
        item->setParent(into);
        item->setParentItem(into);
        item->setSize(size.isValid() ? size : into->size());
        return item;
    }

    bool show() {
        window.show();
        const bool exposed = QTest::qWaitForWindowExposed(&window);
        window.requestActivate();
        QTest::qWait(30);
        return exposed;
    }

    void click(QQuickItem *item) {
        const QPoint centre = item->mapToScene(QPointF(item->width() / 2, item->height() / 2)).toPoint();
        QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier, centre);
    }

    void key(QEvent::Type type, int code, quint32 scanCode) {
        QKeyEvent event(type, code, Qt::NoModifier, scanCode, 0, 0);
        QCoreApplication::sendEvent(&window, &event);
    }
};

// HotkeySettings with its requests recorded.
struct Shortcuts {
    HotkeySettings model;
    QVariantMap stored;
    QStringList talkBound;
    QStringList heyBound;
    QStringList pasteBound;
    bool registrationWorks = true;
    QString registrationError;

    Shortcuts() {
        QObject::connect(&model, &HotkeySettings::storeRequested, &model,
                         [this](const QString &key, const QVariant &value) {
                             if (value.isValid())
                                 stored.insert(key, value);
                             else
                                 stored.remove(key);
                         });
        QObject::connect(&model, &HotkeySettings::talkBindingRequested, &model,
                         [this](const QString &value) { talkBound << value; });
        QObject::connect(&model, &HotkeySettings::heyKiviBindingRequested, &model,
                         [this](const QString &value) { heyBound << value; });
        model.setPasteLastRegistrar([this](const QString &value, QString *error) {
            pasteBound << value;
            *error = registrationError;
            return registrationWorks;
        });
    }
};

struct FakeMic {
    qint64 clock = 0;
    bool live = false;
    bool throwOnStart = false;
    QString failure;
    QString active = QStringLiteral("usb");
    double level = 0;
    qint64 lastFrame = 0;
    int starts = 0;
    int stops = 0;
    QString preferred;
    QList<MicTest::Device> devices{{QStringLiteral("usb"), QStringLiteral("USB Microphone"), true}};

    std::unique_ptr<MicTest> make() {
        MicTest::Options options;
        options.selfTick = false;
        options.nowMs = [this] { return clock; };
        return std::make_unique<MicTest>(
            [this] {
                MicTest::Source source;
                source.start = [this] {
                    ++starts;
                    if (throwOnStart)
                        throw std::runtime_error("no device");
                };
                source.stop = [this] { ++stops; };
                source.isLive = [this] { return live; };
                source.failure = [this] { return failure; };
                source.activeDeviceId = [this] { return active; };
                source.level = [this] { return level; };
                source.lastFrameMs = [this] { return lastFrame; };
                source.devices = [this] { return devices; };
                return source;
            },
            [this] { return preferred; }, options);
    }
};

const QString kReady = QStringLiteral("Microphone ready. Speak to test; nothing is sent or saved.");

QVariantList fakeDevices() {
    const auto device = [](const char *name, const char *label, bool isDefault) {
        return QVariant(QVariantMap{{QStringLiteral("name"), QString::fromLatin1(name)},
                                    {QStringLiteral("label"), QString::fromLatin1(label)},
                                    {QStringLiteral("isDefault"), isDefault}});
    };
    return {device("web", "Webcam", false), device("usb", "USB Microphone", true), device("bt", "Headset", false)};
}

} // namespace

class SettingsFeatureTests : public QObject {
    Q_OBJECT

private slots:
    void initTestCase() {
        QQuickStyle::setStyle(QStringLiteral("Material"));
        for (const char *path : {":/fonts/kivireading-500.ttf", ":/fonts/kivireading-600.ttf",
                                 ":/fonts/kivireading-700.ttf", ":/fonts/petrona-semibold.ttf",
                                 ":/fonts/spacegrotesk-medium.ttf", ":/fonts/spacegrotesk-semibold.ttf"})
            QFontDatabase::addApplicationFont(QString::fromLatin1(path));
        QFont font;
        font.setFamilies({QStringLiteral("Kivi Reading"), QStringLiteral("Noto Sans"), QStringLiteral("DejaVu Sans")});
        QGuiApplication::setFont(font);
    }

    void init() { QTest::failOnWarning(QRegularExpression(QStringLiteral("qrc:/settings/"))); }

    void chordsParseFormatAndLabel() {
        QCOMPARE(chord("space+alt+CTRL").storage(), QStringLiteral("Ctrl+Alt+Space"));
        QCOMPARE(chord("Ctrl+Alt+Space").describe(), QStringLiteral("Ctrl + Alt + Space"));
        QCOMPARE(chord("Alt_R").describe(), QStringLiteral("R Alt"));
        QCOMPARE(chord("e+super+alt").describe(), QStringLiteral("Super + Alt + E"));
        QVERIFY(!parseHotkeyChord(QString()));
        QVERIFY(!parseHotkeyChord(QStringLiteral("Ctrl+Nope")));
        QCOMPARE(defaultTalkChord().storage(), QStringLiteral("Ctrl+Alt+Space"));
        QCOMPARE(defaultHeyKiviChord().storage(), QStringLiteral("Super+Alt+E"));
        QCOMPARE(hotkeyTokenForKey(Qt::Key_Control, 37), QStringLiteral("Ctrl_L"));
        QCOMPARE(hotkeyTokenForKey(Qt::Key_Control, 105), QStringLiteral("Ctrl_R"));
        QCOMPARE(hotkeyTokenForKey(Qt::Key_AltGr, 108), QStringLiteral("Alt_R"));
        QCOMPARE(hotkeyTokenForKey(Qt::Key_Exclam, 10), QStringLiteral("1"));
        QCOMPARE(hotkeyTokenForKey(Qt::Key_unknown, 0), QString());
    }

    void chordRefusals_data() {
        QTest::addColumn<QString>("talk");
        QTest::addColumn<QString>("hey");
        QTest::addColumn<bool>("editingHey");
        QTest::addColumn<QString>("expected");
        QTest::newRow("equal, editing hey") << "Ctrl+Space" << "Ctrl+Space" << true
            << "That's your talk hotkey (Ctrl + Space). Pick a different key.";
        QTest::newRow("equal, editing talk") << "Ctrl+Space" << "Ctrl+Space" << false
            << "That's your Hey Kivi key (Ctrl + Space). Pick a different key.";
        QTest::newRow("hey inside talk, editing hey") << "Ctrl+Alt+Space" << "Ctrl+Alt" << true
            << "Hey Kivi would fire every time you press your Kivi key (Ctrl + Alt + Space). Pick a different key.";
        QTest::newRow("hey inside talk, editing talk") << "Ctrl+Alt+Space" << "Ctrl+Alt" << false
            << "Every press would also fire Hey Kivi (Ctrl + Alt), so it could never dictate. Pick a different key.";
        QTest::newRow("unsided covers sided") << "Ctrl_L+Space" << "Ctrl" << true
            << "Hey Kivi would fire every time you press your Kivi key (L Ctrl + Space). Pick a different key.";
        QTest::newRow("different") << "Ctrl+Alt+Space" << "Super+Alt+E" << true << "";
        QTest::newRow("talk inside hey is allowed") << "Alt_R" << "Alt_R+Space" << true << "";
    }

    void chordRefusals() {
        QFETCH(QString, talk);
        QFETCH(QString, hey);
        QFETCH(bool, editingHey);
        QFETCH(QString, expected);
        QCOMPARE(hotkeySettingsRefusal(chord(talk), chord(hey), editingHey), expected);
    }

    void chordWarningsAndReservedKeys() {
        QCOMPARE(hotkeyOverlapWarning(chord("Alt_R"), chord("Alt_R+Space")),
                 QStringLiteral("Heads up: Hey Kivi starts with your Kivi key. Press Space within half a second "
                                "to switch to Hey Kivi; later, Kivi keeps dictating."));
        for (const char *reserved : {"Super+L", "Ctrl+Alt+Delete", "Ctrl+Alt+Backspace"})
            QCOMPARE(assessHotkeyChord(chord(reserved)).risk, HotkeyRisk::Blocked);
        QCOMPARE(assessHotkeyChord(chord("A")).message,
                 QStringLiteral("a lone key stops typing in other apps. Add a modifier."));
        QCOMPARE(assessHotkeyChord(chord("Alt+Tab")).message,
                 QStringLiteral("may clash with the app switcher (Alt + Tab)"));
        QCOMPARE(assessHotkeyChord(chord("Ctrl+Shift")).message,
                 QStringLiteral("may clash with Redo in some apps (Ctrl + Shift + Z)"));
        QCOMPARE(assessHotkeyChord(chord("Alt_R")).risk, HotkeyRisk::Ok);
        QCOMPARE(assessHotkeyChord(defaultTalkChord()).risk, HotkeyRisk::Ok);
    }

    void pasteLastRules() {
        const HotkeyChord talk = defaultTalkChord();
        const HotkeyChord hey = defaultHeyKiviChord();
        QVERIFY(isValidPasteLastChord(chord("Ctrl+Shift+V"), talk, hey));
        QVERIFY(!isValidPasteLastChord(chord("V"), talk, hey));
        QVERIFY(!isValidPasteLastChord(chord("Ctrl+Shift"), talk, hey));
        QVERIFY(!isValidPasteLastChord(chord("Ctrl+F12"), talk, hey));
        QVERIFY(!isValidPasteLastChord(chord("Ctrl+Alt+Space"), talk, hey));
        QVERIFY(!isValidPasteLastChord(chord("Super+Alt+E"), talk, hey));
        QCOMPARE(pasteLastHeadsUp(QStringLiteral("Ctrl+V")), QStringLiteral("Heads up: may clash with Paste (Ctrl + V)"));
        QCOMPARE(pasteLastHeadsUp(QStringLiteral("Ctrl+Shift+V")), QString());
    }

    void startupRepairsAHeyKiviKeyThatClashes() {
        const HotkeyChord talk = chord("Ctrl+Alt+Space");
        const HeyKiviBinding repaired = loadHeyKiviBinding(QStringLiteral("Ctrl+Alt"), talk);
        QVERIFY(repaired.repaired);
        QCOMPARE(repaired.chord->storage(), QStringLiteral("Super+Alt+E"));
        QVERIFY(!repaired.stored);
        QVERIFY(!loadHeyKiviBinding(QStringLiteral(""), talk).chord);
        QVERIFY(!loadHeyKiviBinding(std::nullopt, talk).repaired);
        // The default itself clashes: the fallback is the Kivi key plus a modifier.
        const HeyKiviBinding fallback = loadHeyKiviBinding(std::nullopt, chord("Super+Alt+E"));
        QCOMPARE(fallback.chord->storage(), QStringLiteral("Ctrl+Super+Alt+E"));
        QCOMPARE(heyKiviMovedNotice(*fallback.chord),
                 QStringLiteral("Your Hey Kivi key clashed with your Kivi key, so Kivi changed it to "
                                "Ctrl + Super + Alt + E."));
    }

    void shortcutsModelStoresBindsAndRefuses() {
        Shortcuts shortcuts;
        HotkeySettings &model = shortcuts.model;
        model.load({});
        QCOMPARE(model.talkChord(), QStringLiteral("Ctrl+Alt+Space"));
        QCOMPARE(model.heyKiviChord(), QStringLiteral("Super+Alt+E"));
        QCOMPARE(model.pasteLastChord(), QString());
        QVERIFY(model.escapeCancelsTake());
        QCOMPARE(model.resetTooltip(), QStringLiteral("Reset to Ctrl + Alt + Space"));
        QCOMPARE(model.doubleTapKeycap(), QStringLiteral("double-tap ctrl + alt + space"));

        model.commitTalk(QStringLiteral("Super+Alt+E"));
        QCOMPARE(model.talkChord(), QStringLiteral("Ctrl+Alt+Space"));
        QVERIFY(shortcuts.talkBound.isEmpty() && shortcuts.stored.isEmpty());
        QCOMPARE(model.kiviNote(), QStringLiteral("That's your Hey Kivi key (Super + Alt + E). Pick a different key."));

        model.commitTalk(QStringLiteral("Alt_R"));
        QCOMPARE(shortcuts.talkBound, QStringList{QStringLiteral("Alt_R")});
        QCOMPARE(shortcuts.stored.value(QStringLiteral("hotkeyChord")).toString(), QStringLiteral("Alt_R"));
        QCOMPARE(model.kiviNote(), QString());

        model.commitHeyKivi(QStringLiteral("Alt_R"));
        QCOMPARE(model.heyKiviNote(), QStringLiteral("That's your talk hotkey (R Alt). Pick a different key."));
        QVERIFY(shortcuts.heyBound.isEmpty());

        model.clearHeyKivi();
        QCOMPARE(model.heyKiviChord(), QString());
        QCOMPARE(shortcuts.heyBound, QStringList{QString()});
        QVERIFY(shortcuts.stored.contains(QStringLiteral("heyKiviChord")));

        model.resetTalk();
        QCOMPARE(model.talkChord(), QStringLiteral("Ctrl+Alt+Space"));
        QVERIFY(!shortcuts.stored.contains(QStringLiteral("hotkeyChord")));
        QCOMPARE(model.heyKiviChord(), QString());

        model.setEscapeCancelsTake(false);
        QCOMPARE(shortcuts.stored.value(QStringLiteral("escapeCancelsTake")).toBool(), false);
        QCOMPARE(model.escapeCaption(),
                 QStringLiteral("Esc goes to the app you're in, as usual. Double-tap your Kivi key to cancel."));

        model.resetPane();
        QCOMPARE(model.heyKiviChord(), QStringLiteral("Super+Alt+E"));
        QVERIFY(model.escapeCancelsTake());
        QVERIFY(!shortcuts.stored.contains(QStringLiteral("heyKiviChord")));
    }

    void shortcutsModelRepairsOnLoadAndOwesOneNotice() {
        Shortcuts shortcuts;
        shortcuts.model.load({{QStringLiteral("heyKiviChord"), QStringLiteral("Ctrl+Alt")}});
        QCOMPARE(shortcuts.model.heyKiviChord(), QStringLiteral("Super+Alt+E"));
        QCOMPARE(shortcuts.stored.value(QStringLiteral("heyKiviMovedNotice")).toString(),
                 QStringLiteral("Super+Alt+E"));
        QCOMPARE(shortcuts.model.takeMovedNotice(),
                 QStringLiteral("Your Hey Kivi key clashed with your Kivi key, so Kivi changed it to Super + Alt + E."));
        QCOMPARE(shortcuts.model.takeMovedNotice(), QString());
        QVERIFY(!shortcuts.stored.contains(QStringLiteral("heyKiviMovedNotice")));
    }

    void shortcutsModelRegistersPasteLast() {
        Shortcuts shortcuts;
        HotkeySettings &model = shortcuts.model;
        const QString invalid = QStringLiteral("Choose a modifier plus one key, different from your talk shortcuts.");
        model.commitPasteLast(QStringLiteral("V"));
        QCOMPARE(model.pasteLastMessage(), invalid);
        QVERIFY(shortcuts.pasteBound.isEmpty());

        shortcuts.registrationWorks = false;
        model.commitPasteLast(QStringLiteral("Ctrl+Shift+V"));
        QCOMPARE(model.pasteLastMessage(), QStringLiteral("Shortcut registration is unavailable."));
        QCOMPARE(model.pasteLastChord(), QString());
        shortcuts.registrationError = QStringLiteral("That shortcut is already in use. Choose another.");
        model.commitPasteLast(QStringLiteral("Ctrl+Shift+V"));
        QCOMPARE(model.pasteLastMessage(), shortcuts.registrationError);

        shortcuts.registrationWorks = true;
        shortcuts.registrationError.clear();
        model.commitPasteLast(QStringLiteral("Ctrl+V"));
        QCOMPARE(model.pasteLastChord(), QStringLiteral("Ctrl+V"));
        QCOMPARE(model.pasteLastMessage(), QStringLiteral("Heads up: may clash with Paste (Ctrl + V)"));
        model.clearPasteLast();
        QCOMPARE(shortcuts.pasteBound.last(), QString());
        QCOMPARE(model.pasteLastChord(), QString());
        QCOMPARE(model.pasteLastMessage(), QString());
        QVERIFY(!shortcuts.stored.contains(QStringLiteral("pasteLastChord")));
    }

    void settingsPanesFollowTheWindowsRail() {
        QCOMPARE(settingsPaneIds(),
                 (QStringList{"general", "shortcuts", "orb", "microphone", "permissions", "privacy", "plan",
                              "account", "about"}));
        QCOMPARE(settingsPaneTitle(QStringLiteral("dataPrivacy")), QStringLiteral("Privacy & data"));
        QCOMPARE(normalizeSettingsPaneId(QStringLiteral("system")), QStringLiteral("microphone"));
        QCOMPARE(normalizeSettingsPaneId(QStringLiteral("advanced")), QStringLiteral("about"));
        QCOMPARE(normalizeSettingsPaneId(QStringLiteral("org")), QStringLiteral("plan"));
    }

    void autostartWritesAndRemovesTheEntry() {
        qputenv("XDG_CURRENT_DESKTOP", "KDE");
        QTemporaryDir dir;
        const Autostart::Paths paths{dir.path() + "/config", dir.path() + "/kivi"};
        QCOMPARE(Autostart::readRegistered(paths).registered, std::optional<bool>(false));
        QCOMPARE(Autostart::setRegistered(paths, true, QStringLiteral("/opt/My Apps/kivi")), QString());
        const QByteArray entry = readFile(Autostart::autostartFile(paths));
        QVERIFY(entry.contains("Exec=\"/opt/My Apps/kivi\" --launched-at-login\n"));
        QCOMPARE(Autostart::recordedChoice(paths), Autostart::Choice::On);
        QCOMPARE(Autostart::setRegistered(paths, false, QStringLiteral("/usr/bin/kivi")), QString());
        QVERIFY(!QFileInfo::exists(Autostart::autostartFile(paths)));
        QCOMPARE(Autostart::recordedChoice(paths), Autostart::Choice::Off);
        QVERIFY(Autostart::isLaunchedAtLogin({"kivi", "--launched-at-login"}));
        QVERIFY(!Autostart::isLaunchedAtLogin({"kivi"}));
    }

    void autostartHonoursEntriesTurnedOffElsewhere() {
        qputenv("XDG_CURRENT_DESKTOP", "KDE");
        QTemporaryDir dir;
        const Autostart::Paths paths{dir.path() + "/config", dir.path() + "/kivi"};
        for (const char *line : {"Hidden=true", "X-GNOME-Autostart-enabled=false", "NotShowIn=KDE;",
                                 "OnlyShowIn=GNOME;"}) {
            QVERIFY(writeFile(Autostart::autostartFile(paths),
                              QByteArray("[Desktop Entry]\nExec=kivi\n") + line + "\n"));
            QCOMPARE(Autostart::readRegistered(paths).registered, std::optional<bool>(false));
        }
        QVERIFY(Autostart::registerOnceByDefault(paths, QStringLiteral("/usr/bin/kivi"), false));
        QCOMPARE(Autostart::recordedChoice(paths), Autostart::Choice::Off);
    }

    void autostartDefaultsOnOnlyForNewUsers() {
        QTemporaryDir dir;
        const Autostart::Paths fresh{dir.path() + "/new", dir.path() + "/new-kivi"};
        QVERIFY(Autostart::registerOnceByDefault(fresh, QStringLiteral("/usr/bin/kivi"), false));
        QCOMPARE(Autostart::readRegistered(fresh).registered, std::optional<bool>(true));
        const Autostart::Paths existing{dir.path() + "/old", dir.path() + "/old-kivi"};
        QVERIFY(Autostart::registerOnceByDefault(existing, QStringLiteral("/usr/bin/kivi"), true));
        QCOMPARE(Autostart::readRegistered(existing).registered, std::optional<bool>(false));
        QCOMPARE(Autostart::recordedChoice(existing), Autostart::Choice::Off);
    }

    void autostartReportsFailures() {
        QTemporaryDir dir;
        QVERIFY(writeFile(dir.path() + "/blocked", "not a directory"));
        const Autostart::Paths paths{dir.path() + "/blocked", dir.path() + "/kivi"};
        QCOMPARE(Autostart::setRegistered(paths, true, QStringLiteral("/usr/bin/kivi")),
                 QStringLiteral("Couldn't change open at restart. Try again or check your startup apps."));
    }

    void screenContextDefault() {
        using namespace ScreenContextDefault;
        QTemporaryDir dir;
        const QString settings = dir.path() + "/settings.json";
        const QString credentials = dir.path() + "/session.json";
        const QString history = dir.path() + "/history.sqlite";
        InstallKind kind = InstallKind::ExistingUser;
        QVERIFY(resolveForFiles(settings, credentials, history, false, &kind));
        QCOMPARE(kind, InstallKind::NewInstall);
        QVERIFY(!resolveForFiles(settings, credentials, history, true));
        QVERIFY(writeFile(history, "db"));
        QVERIFY(!resolveForFiles(settings, credentials, history));
        QVERIFY(writeFile(settings, "{\"screenContext\":true}"));
        QVERIFY(resolveForFiles(settings, credentials, history));
        QVERIFY(writeFile(settings, "{}"));
        QVERIFY(!resolveForFiles(settings, credentials, history));
        QVERIFY(!resolveScreenContext({{"screenContext", false}}, InstallKind::NewInstall));
    }

    void micTestBecomesReadyAndMeters() {
        FakeMic fake;
        auto test = fake.make();
        test->start();
        QVERIFY(test->testing());
        QCOMPARE(test->notice(), QStringLiteral("Getting your microphone ready… nothing is sent or saved."));
        QVERIFY(!test->meterVisible());
        fake.live = true;
        test->tick();
        QCOMPARE(test->notice(), kReady);
        QVERIFY(test->meterVisible());
        fake.level = 0.001;
        test->tick();
        QCOMPARE(test->meterFraction(), 0.03);
        fake.level = 0;
        test->tick();
        QCOMPARE(test->meterFraction(), 0.0);
        test->toggle();
        QVERIFY(!test->testing() && !test->meterVisible());
        QCOMPARE(fake.stops, 1);
    }

    void micTestRetriesOnceThenGivesUp() {
        FakeMic fake;
        auto test = fake.make();
        test->start();
        fake.clock = 8000;
        test->tick();
        QCOMPARE(test->notice(), QStringLiteral("The microphone is taking longer to respond. Trying once more…"));
        fake.clock = 8300;
        test->tick();
        QCOMPARE(fake.starts, 2);
        fake.clock = 16300;
        test->tick();
        QVERIFY(!test->testing() && test->noticeFailed());
        QCOMPARE(test->notice(), QStringLiteral("The microphone didn't send audio. Check its connection or "
                                                "choose another microphone, then try again."));
    }

    void micTestReportsStoppedAudioAndStartFailure() {
        FakeMic fake;
        fake.live = true;
        auto test = fake.make();
        test->start();
        fake.clock = 8000;
        test->tick();
        QCOMPARE(test->notice(), QStringLiteral("The microphone stopped sending audio. Reconnect it or choose "
                                                "another microphone, then try again."));
        fake.throwOnStart = true;
        test->start();
        QVERIFY(!test->testing() && test->noticeFailed());
        QCOMPARE(test->notice(), QStringLiteral("Couldn't start microphone capture. Check your sound settings or "
                                                "choose another microphone, then try again."));
    }

    void micTestNamesTheDefaultWhenTheSavedMicIsGone() {
        FakeMic fake;
        fake.live = true;
        fake.preferred = QStringLiteral("gone");
        auto test = fake.make();
        test->start();
        QCOMPARE(test->notice(), QStringLiteral("Testing the system default (USB Microphone)"));
        test->restartForSelection();
        QCOMPARE(fake.starts, 2);
        QVERIFY(test->testing());
        test->setSessionLocked(true);
        QVERIFY(!test->testing());
        test->start();
        QVERIFY(!test->testing());
        test->setSessionLocked(false);
        test->start();
        test->setVisible(false);
        QVERIFY(!test->testing());
    }

    void everyComponentLoadsInBothThemes() {
        for (const QString &appearance : {QStringLiteral("light"), QStringLiteral("dark")}) {
            Scene scene(appearance);
            for (const char *name : {"HotkeyCaptureField", "SettingsAboutPane", "SettingsAccountPane",
                                     "SettingsAvatar", "SettingsButton", "SettingsConfirmButton",
                                     "SettingsGeneralPane", "SettingsMicrophonePane", "SettingsMicrophoneStatus",
                                     "SettingsMicrophoneTest", "SettingsOrbPane", "SettingsPane",
                                     "SettingsPaneLayout", "SettingsPermissionsPane", "SettingsPlanPane",
                                     "SettingsPrivacyPane", "SettingsRow", "SettingsSection",
                                     "SettingsShortcutsPane", "SettingsSwitch"}) {
                std::unique_ptr<QQuickItem> item(scene.add(QString::fromLatin1(name)));
                QVERIFY2(item, name);
            }
        }
    }

    void railSelectsPanesAndShowsAccountAndVersion() {
        Scene scene;
        QQuickItem *layout = scene.add("SettingsPaneLayout", {{"groups", settingsPaneGroups()},
                                                              {"version", "0.1.0+abc123"},
                                                              {"signedIn", true},
                                                              {"accountName", "Asha Rao"},
                                                              {"planName", "pro"}});
        QVERIFY(scene.show());
        QCOMPARE(textOf(findItem(layout, "versionFooter")), QStringLiteral("Kivi 0.1.0"));
        QCOMPARE(textOf(findItem(layout, "chipName")), QStringLiteral("Asha Rao"));
        QCOMPARE(textOf(findItem(layout, "chipPlanBadge")), QStringLiteral("Pro"));
        layout->setProperty("planName", QStringLiteral("PRO"));
        QCOMPARE(textOf(findItem(layout, "chipPlanBadge")), QStringLiteral("Pro"));
        layout->setProperty("planName", QStringLiteral("free"));
        QVERIFY(!findItem(layout, "chipPlanBadge")->isVisible());
        QCOMPARE(textOf(findItem(layout, "avatarInitial")), QStringLiteral("A"));
        QQuickItem *kivi = findItem(layout, "Settings.Group.kivi");
        QQuickItem *you = findItem(layout, "Settings.Group.you");
        QQuickItem *app = findItem(layout, "Settings.Group.app");
        QVERIFY(kivi && you && app);
        QCOMPARE(textOf(kivi), QStringLiteral("Kivi"));
        QCOMPARE(textOf(you), QStringLiteral("You"));
        QCOMPARE(textOf(app), QString());
        QSignalSpy selected(layout, SIGNAL(paneSelected(QString)));
        const QList<QPair<QString, QString>> windowsPanes{
            {QStringLiteral("general"), QStringLiteral("General")},
            {QStringLiteral("shortcuts"), QStringLiteral("Shortcuts")},
            {QStringLiteral("orb"), QStringLiteral("The orb")},
            {QStringLiteral("microphone"), QStringLiteral("Microphone")},
            {QStringLiteral("permissions"), QStringLiteral("Permissions")},
            {QStringLiteral("privacy"), QStringLiteral("Privacy & data")},
            {QStringLiteral("plan"), QStringLiteral("Plan & billing")},
            {QStringLiteral("account"), QStringLiteral("Account")},
            {QStringLiteral("about"), QStringLiteral("About")},
        };
        QCOMPARE(settingsPaneIds().size(), windowsPanes.size());
        for (const auto &pane : windowsPanes) {
            QQuickItem *row = findItem(layout, "Settings.Pane." + pane.first);
            QVERIFY(row);
            QCOMPARE(accessibleName(row), pane.second);
            QCOMPARE(textOf(row->property("contentItem").value<QQuickItem *>()), pane.second);
        }
        scene.click(findItem(layout, "Settings.Pane.shortcuts"));
        scene.click(findItem(layout, "SettingsPage.AccountChip"));
        QCOMPARE(selected.count(), 2);
        QCOMPARE(selected.at(0).at(0).toString(), QStringLiteral("shortcuts"));
        QCOMPARE(selected.at(1).at(0).toString(), QStringLiteral("account"));
    }

    void generalPaneAsksAndNeverFlipsItself() {
        Scene scene(QStringLiteral("light"), {860, 980});
        QQuickItem *pane = scene.add("SettingsGeneralPane", {{"openAtRestartState", "off"},
                                                             {"idleTimeoutSecs", 420}});
        QVERIFY(scene.show());
        QSignalSpy appearance(pane, SIGNAL(appearanceSelected(QString)));
        QSignalSpy autostart(pane, SIGNAL(openAtRestartRequested(bool)));
        QSignalSpy motion(pane, SIGNAL(reduceAnimationToggled(bool)));
        QSignalSpy replay(pane, SIGNAL(replayRequested()));
        scene.click(findItem(pane, "Settings.Appearance.Dark"));
        QCOMPARE(appearance.value(0).value(0).toString(), QStringLiteral("dark"));
        QQuickItem *toggle = findItem(pane, "openAtRestartSwitch");
        scene.click(toggle);
        QCOMPARE(autostart.value(0).value(0).toBool(), true);
        QCOMPARE(toggle->property("on").toBool(), false);
        scene.click(findItem(pane, "reduceAnimationSwitch"));
        QCOMPARE(motion.count(), 1);
        QCOMPARE(findItem(pane, "idleTimeoutBox")->property("displayText").toString(), QStringLiteral("Custom (7 min)"));
        QVERIFY(QMetaObject::invokeMethod(findItem(pane, "replayButton"), "clicked"));
        QCOMPARE(replay.count(), 1);
        pane->setProperty("openAtRestartState", "unreadable");
        QVERIFY(!toggle->isEnabled());
        QCOMPARE(textOf(findItem(pane, "openAtRestartError")), QStringLiteral("Couldn't read startup settings."));
    }

    void captureFieldCommitsTheLargestChordOnRelease() {
        Scene scene;
        Shortcuts shortcuts;
        QQuickItem *field = scene.add("HotkeyCaptureField",
                                      {{"catalog", QVariant::fromValue<QObject *>(&shortcuts.model)}}, nullptr,
                                      QSizeF(160, 28));
        QVERIFY(scene.show());
        QSignalSpy committed(field, SIGNAL(chordCommitted(QString)));
        QSignalSpy active(field, SIGNAL(captureActiveChanged(bool)));
        QCOMPARE(textOf(findItem(field, "capturePrompt")), QStringLiteral("click to set"));
        QCOMPARE(field->property("hint").toString(), QStringLiteral("click to set a shortcut"));

        scene.click(field);
        QVERIFY(field->property("capturing").toBool());
        QCOMPARE(textOf(findItem(field, "capturePrompt")), QStringLiteral("press keys"));
        scene.key(QEvent::KeyPress, Qt::Key_Control, 37);
        scene.key(QEvent::KeyPress, Qt::Key_Alt, 64);
        scene.key(QEvent::KeyPress, Qt::Key_Space, 65);
        scene.key(QEvent::KeyRelease, Qt::Key_Space, 65);
        QCOMPARE(committed.count(), 0);
        scene.key(QEvent::KeyRelease, Qt::Key_Alt, 64);
        scene.key(QEvent::KeyRelease, Qt::Key_Control, 37);
        QCOMPARE(committed.value(0).value(0).toString(), QStringLiteral("Ctrl_L+Alt_L+Space"));
        QVERIFY(!field->property("capturing").toBool());
        QCOMPARE(active.count(), 2);

        field->setProperty("chord", "Ctrl+Alt+Space");
        QCOMPARE(findItem(field, "captureKeycap")->property("label").toString(), QStringLiteral("Ctrl + Alt + Space"));
        QCOMPARE(field->property("hint").toString(), QStringLiteral("click to change this shortcut"));
        QCOMPARE(accessibleName(field), QStringLiteral("Ctrl + Alt + Space"));
    }

    void captureFieldCancelsAndRefusesBlockedKeys() {
        Scene scene;
        Shortcuts shortcuts;
        QQuickItem *field = scene.add("HotkeyCaptureField",
                                      {{"catalog", QVariant::fromValue<QObject *>(&shortcuts.model)}}, nullptr,
                                      QSizeF(160, 28));
        QVERIFY(scene.show());
        QSignalSpy committed(field, SIGNAL(chordCommitted(QString)));
        QSignalSpy verdicts(field, SIGNAL(verdict(QVariant)));

        scene.click(field);
        scene.key(QEvent::KeyPress, Qt::Key_Escape, 9);
        QVERIFY(!field->property("capturing").toBool());

        scene.click(field);
        scene.click(field);
        QVERIFY(!field->property("capturing").toBool());

        scene.click(field);
        field->setFocus(false);
        QVERIFY(!field->property("capturing").toBool());

        scene.click(field);
        scene.key(QEvent::KeyPress, Qt::Key_Super_L, 133);
        scene.key(QEvent::KeyPress, Qt::Key_L, 46);
        scene.key(QEvent::KeyRelease, Qt::Key_L, 46);
        scene.key(QEvent::KeyRelease, Qt::Key_Super_L, 133);
        QCOMPARE(committed.count(), 0);
        QVERIFY(field->property("capturing").toBool());
        QCOMPARE(verdicts.last().value(0).toMap().value("risk").toString(), QStringLiteral("blocked"));
    }

    void shortcutsPaneDrivesTheModel() {
        Scene scene;
        Shortcuts shortcuts;
        shortcuts.model.load({});
        QQuickItem *pane = scene.add("SettingsShortcutsPane",
                                     {{"model", QVariant::fromValue<QObject *>(&shortcuts.model)}});
        QVERIFY(scene.show());
        QSignalSpy capture(pane, SIGNAL(captureActiveChanged(bool)));
        QCOMPARE(accessibleName(findItem(pane, "resetKiviKey")), QStringLiteral("Reset Kivi key"));
        QCOMPARE(accessibleName(findItem(pane, "clearHeyKiviKey")), QStringLiteral("Clear Hey Kivi key"));
        QVERIFY(!findItem(pane, "clearPasteLast")->isVisible());

        QQuickItem *kivi = findItem(pane, "kiviKeyField");
        scene.click(kivi);
        scene.key(QEvent::KeyPress, Qt::Key_Alt, 108);
        scene.key(QEvent::KeyRelease, Qt::Key_Alt, 108);
        QCOMPARE(shortcuts.talkBound, QStringList{QStringLiteral("Alt_R")});
        QCOMPARE(capture.count(), 2);
        QCOMPARE(findItem(pane, "doubleTapKeycap")->property("label").toString(), QStringLiteral("double-tap r alt"));

        scene.click(findItem(pane, "clearHeyKiviKey"));
        QCOMPARE(shortcuts.model.heyKiviChord(), QString());
        QVERIFY(!findItem(pane, "clearHeyKiviKey")->isVisible());

        scene.click(findItem(pane, "escapeSwitch"));
        QVERIFY(!shortcuts.model.escapeCancelsTake());
        QVERIFY(!findItem(pane, "escKeycap")->isVisible());

        QQuickItem *paste = findItem(pane, "pasteLastField");
        scene.click(paste);
        scene.key(QEvent::KeyPress, Qt::Key_V, 55);
        scene.key(QEvent::KeyRelease, Qt::Key_V, 55);
        QCOMPARE(textOf(findItem(pane, "pasteLastMessage")),
                 QStringLiteral("Choose a modifier plus one key, different from your talk shortcuts."));
    }

    void microphonePaneListsDevicesDefaultFirst() {
        Scene scene;
        QQuickItem *pane = scene.add("SettingsMicrophonePane", {{"access", "granted"},
                                                                {"deviceState", "ready"},
                                                                {"devices", fakeDevices()}});
        QVERIFY(scene.show());
        const auto labels = [pane] {
            QStringList out;
            for (const QVariant &entry : pane->property("choices").value<QJSValue>().toVariant().toList())
                out << entry.toMap().value("label").toString();
            return out;
        };
        QCOMPARE(labels(), (QStringList{"System default (USB Microphone)", "USB Microphone · default", "Headset",
                                        "Webcam"}));
        QVERIFY(!findItem(pane, "Settings.Control.microphone_access")->isVisible());
        QVERIFY(!findItem(pane, "refreshMicrophones")->isVisible());
        QVERIFY(!findItem(pane, "unavailableMicrophone")->isVisible());

        pane->setProperty("inputDevice", "gone");
        QCOMPARE(labels().last(), QStringLiteral("Saved microphone · unavailable"));
        pane->setProperty("inputDeviceLabel", "Old Mic");
        QCOMPARE(labels().last(), QStringLiteral("Old Mic · unavailable"));
        QVERIFY(findItem(pane, "unavailableMicrophone")->isVisible());
        QCOMPARE(findItem(pane, "unavailableMicrophone")->property("label").toString(),
                 QStringLiteral("Old Mic unavailable"));
        QCOMPARE(findItem(pane, "unavailableMicrophone")->property("caption").toString(),
                 QStringLiteral("It isn't connected or is turned off. New recordings use the system default "
                                "(USB Microphone) until it's back."));

        pane->setProperty("access", "muted");
        QVERIFY(findItem(pane, "Settings.Control.microphone_access")->isVisible());
        QCOMPARE(textOf(findItem(pane, "microphoneReason")), QStringLiteral("Microphone muted"));

        QSignalSpy toggled(pane, SIGNAL(testToggleRequested()));
        scene.click(findItem(pane, "micTestButton"));
        QCOMPARE(toggled.count(), 1);
        QCOMPARE(textOf(findItem(pane, "micTestButton")), QStringLiteral("Speak to test"));
        pane->setProperty("testing", true);
        QCOMPARE(textOf(findItem(pane, "micTestButton")), QStringLiteral("Stop"));

        pane->setProperty("devices", QVariantList());
        QVERIFY(findItem(pane, "noMicrophone")->isVisible());
        QCOMPARE(findItem(pane, "noMicrophone")->property("caption").toString(),
                 QStringLiteral("Connect one and it'll appear here automatically."));
        QVERIFY(!findItem(pane, "Settings.Control.test_microphone")->isVisible());
        pane->setProperty("deviceState", "failed");
        QVERIFY(findItem(pane, "microphonesFailed")->isVisible());
    }

    void permissionsPaneReportsAccessAndAsksToToggle() {
        Scene scene;
        QQuickItem *pane = scene.add("SettingsPermissionsPane", {{"access", "granted"}, {"screenContext", true}});
        QVERIFY(scene.show());
        QCOMPARE(accessibleName(findItem(pane, "microphoneStatus")), QStringLiteral("Microphone access granted"));
        QSignalSpy toggled(pane, SIGNAL(screenContextToggled(bool)));
        QSignalSpy open(pane, SIGNAL(openSettingsRequested()));
        QQuickItem *toggle = findItem(pane, "screenContextSwitch");
        scene.click(toggle);
        QCOMPARE(toggled.value(0).value(0).toBool(), false);
        QVERIFY(toggle->property("on").toBool());
        pane->setProperty("access", "missing");
        QCOMPARE(textOf(findItem(pane, "microphoneReason")), QStringLiteral("No microphone found"));
        QTest::qWait(30);
        scene.click(findItem(pane, "Settings.Microphone.OpenPrivacySettings"));
        QCOMPARE(open.count(), 1);
        pane->setProperty("canOpenSettings", false);
        QVERIFY(findItem(pane, "microphoneHint")->isVisible());
    }

    void closingAPaneStopsCaptureAndTheMicTest() {
        Scene scene;
        Shortcuts shortcuts;
        QQuickItem *keys = scene.add("SettingsShortcutsPane",
                                     {{"model", QVariant::fromValue<QObject *>(&shortcuts.model)}});
        QVERIFY(scene.show());
        QSignalSpy capture(keys, SIGNAL(captureActiveChanged(bool)));
        scene.click(findItem(keys, "kiviKeyField"));
        delete keys;
        QCOMPARE(capture.count(), 2);
        QCOMPARE(capture.last().value(0).toBool(), false);

        QQuickItem *mic = scene.add("SettingsMicrophonePane", {{"deviceState", "ready"}, {"devices", fakeDevices()}});
        QSignalSpy shown(mic, SIGNAL(testShownChanged(bool)));
        delete mic;
        QVERIFY(!shown.isEmpty());
        QCOMPARE(shown.last().value(0).toBool(), false);
    }

    void confirmButtonNeedsASecondClick() {
        Scene scene;
        QQuickItem *button = scene.add("SettingsConfirmButton",
                                       {{"title", "Sign out"}, {"confirmation", "Confirm sign out"},
                                        {"timeoutMs", 150}},
                                       nullptr, QSizeF(160, 32));
        QVERIFY(scene.show());
        QSignalSpy confirmed(button, SIGNAL(confirmed()));
        scene.click(button);
        QCOMPARE(textOf(button), QStringLiteral("Confirm sign out"));
        QCOMPARE(confirmed.count(), 0);
        scene.click(button);
        QCOMPARE(confirmed.count(), 1);
        QCOMPARE(textOf(button), QStringLiteral("Sign out"));

        scene.click(button);
        QTRY_COMPARE(textOf(button), QStringLiteral("Sign out"));

        scene.click(button);
        QTest::mouseClick(&scene.window, Qt::LeftButton, Qt::NoModifier, QPoint(600, 400));
        QCOMPARE(textOf(button), QStringLiteral("Sign out"));
        QCOMPARE(confirmed.count(), 1);
    }

    void accountPaneShowsTheProfileAndConfirmsSignOut() {
        Scene scene;
        QQuickItem *pane = scene.add("SettingsAccountPane", {{"signedIn", true},
                                                             {"accountName", "Asha Rao"},
                                                             {"accountEmail", "asha@example.com"}});
        QVERIFY(scene.show());
        QCOMPARE(textOf(findItem(pane, "profileName")), QStringLiteral("Asha Rao"));
        QCOMPARE(textOf(findItem(pane, "profileEmail")), QStringLiteral("asha@example.com"));
        QCOMPARE(textOf(findItem(pane, "profileWorkspace")), QStringLiteral("Personal workspace"));
        pane->setProperty("planName", QStringLiteral("PRO"));
        QCOMPARE(textOf(findItem(pane, "accountPlanBadge")), QStringLiteral("Pro"));
        QVERIFY(findItem(pane, "accountPlanBadge")->isVisible());
        pane->setProperty("planName", QStringLiteral("pro"));
        QCOMPARE(textOf(findItem(pane, "accountPlanBadge")), QStringLiteral("Pro"));
        pane->setProperty("planName", QStringLiteral("free"));
        QVERIFY(!findItem(pane, "accountPlanBadge")->isVisible());
        QSignalSpy out(pane, SIGNAL(signOutRequested()));
        QQuickItem *button = findItem(pane, "signOutButton");
        scene.click(button);
        QCOMPARE(out.count(), 0);
        scene.click(button);
        QCOMPARE(out.count(), 1);
        pane->setProperty("signingOut", true);
        QCOMPARE(textOf(button), QStringLiteral("Signing out…"));
        QVERIFY(!button->isEnabled());
        pane->setProperty("accountName", "");
        QCOMPARE(textOf(findItem(pane, "profileName")), QStringLiteral("asha@example.com"));
        pane->setProperty("accountEmail", QStringLiteral("\u2014"));
        QVERIFY(!findItem(pane, "profileEmail")->isVisible());
        pane->setProperty("accountEmail", "");
        QCOMPARE(textOf(findItem(pane, "profileName")), QStringLiteral("account"));
        QCOMPARE(textOf(findItem(pane, "avatarInitial")), QStringLiteral("A"));
        pane->setProperty("signedIn", false);
        QCOMPARE(textOf(findItem(pane, "profileName")), QStringLiteral("Sign in"));
        QVERIFY(!findItem(pane, "profileEmail")->isVisible());
        QVERIFY(!button->isEnabled());
        pane->setProperty("signingOut", false);
        QVERIFY(button->isEnabled());
    }

    void aboutPaneHelpUpdatesAndLinks() {
        Scene scene;
        QQuickItem *pane = scene.add("SettingsAboutPane");
        QVERIFY(scene.show());
        QSignalSpy url(pane, SIGNAL(openUrlRequested(QString)));
        QSignalSpy mail(pane, SIGNAL(emailLogsRequested()));
        QSignalSpy copy(pane, SIGNAL(copyContactRequested(QString)));
        QSignalSpy check(pane, SIGNAL(checkUpdatesRequested()));
        for (const char *name : {"followX", "followInstagram", "privacyPolicyButton"})
            scene.click(findItem(pane, name));
        QCOMPARE(url.count(), 3);
        QCOMPARE(url.at(0).at(0).toString(), QStringLiteral("https://x.com/heykiviai"));
        QCOMPARE(url.at(1).at(0).toString(), QStringLiteral("https://www.instagram.com/heykiviai"));
        QCOMPARE(url.at(2).at(0).toString(), QStringLiteral("https://heykivi.ai/privacy"));

        QCOMPARE(textOf(findItem(pane, "updateStatus")), QStringLiteral("Updates come from your package manager."));
        QVERIFY(!findItem(pane, "updateButton")->isVisible());
        pane->setProperty("updateState", "dev");
        QCOMPARE(textOf(findItem(pane, "updateButton")), QStringLiteral("Unavailable (dev build)"));
        QVERIFY(!findItem(pane, "updateButton")->isEnabled());
        pane->setProperty("updateState", "idle");
        QTest::qWait(30);
        scene.click(findItem(pane, "updateButton"));
        QCOMPARE(check.count(), 1);
        pane->setProperty("updateState", "checking");
        QCOMPARE(textOf(findItem(pane, "updateButton")), QStringLiteral("Checking…"));
        pane->setProperty("updateState", "available");
        QCOMPARE(textOf(findItem(pane, "updateStatus")),
                 QStringLiteral("Update available — update through your package manager"));
        pane->setProperty("updateState", "uptodate");
        QCOMPARE(textOf(findItem(pane, "updateStatus")), QStringLiteral("Kivi is up to date."));

        QVERIFY(!findItem(pane, "diagnosticsSection")->isVisible());
        pane->setProperty("endpointKind", "staging");
        pane->setProperty("endpointHost", "example.test");
        pane->setProperty("endpointOverrideSource", "KIVI_API_URL");
        QVERIFY(findItem(pane, "diagnosticsSection")->isVisible());
        QCOMPARE(textOf(findItem(pane, "diagnosticsService")),
                 QStringLiteral("staging - OVERRIDDEN to example.test (via KIVI_API_URL)"));

        QObject *popup = pane->property("helpPopup").value<QObject *>();
        QVERIFY(popup);
        scene.click(findItem(pane, "Settings.Control.help"));
        QTRY_VERIFY(popup->property("opened").toBool());
        auto *content = popup->property("contentItem").value<QQuickItem *>();
        QCOMPARE(textOf(findItem(content, "helpTitle")), QStringLiteral("Something not working?"));
        scene.click(findItem(content, "CopyContactEmail"));
        QCOMPARE(copy.value(0).value(0).toString(), QStringLiteral("contact@heykivi.ai"));
        QVERIFY(QMetaObject::invokeMethod(pane, "showCopyResult", Q_ARG(QVariant, true)));
        QCOMPARE(textOf(findItem(content, "helpResult")), QStringLiteral("Copied contact@heykivi.ai"));
        scene.click(findItem(content, "EmailLogs"));
        QCOMPARE(mail.count(), 1);
        QCOMPARE(textOf(findItem(content, "EmailLogs")), QStringLiteral("Preparing…"));
        QVERIFY(QMetaObject::invokeMethod(pane, "showDelivery", Q_ARG(QVariant, "copied")));
        QCOMPARE(textOf(findItem(content, "helpResult")),
                 QStringLiteral("No mail app found — we copied contact@heykivi.ai and the message. Paste them into an email."));
        QVERIFY(QMetaObject::invokeMethod(pane, "showDelivery", Q_ARG(QVariant, "failed")));
        QCOMPARE(textOf(findItem(content, "helpResult")),
                 QStringLiteral("We couldn't open a mail draft. Copy the contact email and write to us."));
        QVERIFY(QMetaObject::invokeMethod(pane, "showDelivery", Q_ARG(QVariant, "draft")));
        QTRY_VERIFY(!popup->property("opened").toBool());
    }

    void screenshotsRenderWhenRequested() {
        const QString dir = qEnvironmentVariable("KIVI_RENDER_DIR");
        if (dir.isEmpty())
            QSKIP("KIVI_RENDER_DIR not set");
        QDir().mkpath(dir);
        for (const QString &mode : {QStringLiteral("light"), QStringLiteral("dark")}) {
            Shortcuts shortcuts;
            shortcuts.model.load({{"pasteLastChord", "Ctrl+V"}, {"hotkeyChord", "Alt_R"},
                                  {"heyKiviChord", "Alt_R+Space"}});
            const QVariant model = QVariant::fromValue<QObject *>(&shortcuts.model);
            const QVariantMap account{{"signedIn", true}, {"accountName", "Asha Rao"},
                                      {"accountEmail", "asha@example.com"}, {"usageFraction", 0.62}};

            const auto grab = [&](const QString &name, const QString &component, const QVariantMap &props,
                                  const QSize &size, const std::function<void(Scene &, QQuickItem *)> &prepare = {},
                                  const QString &paneId = {}) {
                Scene scene(mode, size);
                QQuickItem *item = nullptr;
                if (paneId.isEmpty()) {
                    item = scene.add(component, props);
                } else {
                    QVariantMap chip = account;
                    chip.insert("groups", settingsPaneGroups());
                    chip.insert("version", "0.1.0");
                    chip.insert("planName", "pro");
                    chip.insert("selectedPane", paneId);
                    QQuickItem *layout = scene.add("SettingsPaneLayout", chip);
                    QTest::qWait(20);
                    item = scene.add(component, props, findItem(layout, "paneHost"));
                }
                QVERIFY(item);
                QVERIFY(scene.show());
                if (prepare)
                    prepare(scene, item);
                QTest::qWait(250);
                QVERIFY(scene.window.grabWindow().save(QStringLiteral("%1/%2-%3.png").arg(dir, name, mode)));
            };
            const QSize page(960, 720);
            grab("SettingsGeneralPane", "SettingsGeneralPane", {{"openAtRestartState", "on"}}, {960, 980}, {}, "general");
            grab("SettingsShortcutsPane", "SettingsShortcutsPane", {{"model", model}}, page, {}, "shortcuts");
            grab("HotkeyCaptureField", "SettingsShortcutsPane", {{"model", model}}, page,
                 [](Scene &scene, QQuickItem *item) { scene.click(findItem(item, "kiviKeyField")); }, "shortcuts");
            grab("SettingsOrbPane", "SettingsOrbPane", {}, {960, 480}, {}, "orb");
            grab("SettingsMicrophonePane", "SettingsMicrophonePane",
                 {{"access", "granted"}, {"deviceState", "ready"}, {"devices", fakeDevices()}, {"testing", true},
                  {"testNotice", kReady}, {"meterVisible", true}, {"meterFraction", 0.45}},
                 page, {}, "microphone");
            grab("SettingsMicrophonePane-unavailable", "SettingsMicrophonePane",
                 {{"access", "muted"}, {"deviceState", "ready"}, {"devices", fakeDevices()},
                  {"inputDevice", "gone"}, {"inputDeviceLabel", "Studio Mic"}, {"observing", false}},
                 page, {}, "microphone");
            grab("SettingsPermissionsPane", "SettingsPermissionsPane",
                 {{"access", "granted"}, {"screenContext", true}}, {960, 480}, {}, "permissions");
            grab("SettingsPrivacyPane", "SettingsPrivacyPane", {}, {960, 480}, {}, "privacy");
            grab("SettingsPlanPane", "SettingsPlanPane", {}, {960, 480}, {}, "plan");
            QVariantMap profile = account;
            profile.insert("planName", "Pro");
            grab("SettingsAccountPane", "SettingsAccountPane", profile, page, {}, "account");
            grab("SettingsConfirmButton", "SettingsAccountPane", profile, page,
                 [](Scene &scene, QQuickItem *item) { scene.click(findItem(item, "signOutButton")); }, "account");
            grab("SettingsAboutPane", "SettingsAboutPane", {{"updateState", "idle"}}, page, {}, "about");
            grab("SettingsAboutPane-help", "SettingsAboutPane",
                 {{"endpointKind", "staging"}, {"endpointHost", "example.test"},
                  {"endpointOverrideSource", "KIVI_API_URL"}},
                 page,
                 [](Scene &scene, QQuickItem *item) { scene.click(findItem(item, "Settings.Control.help")); }, "about");
            grab("SettingsPaneLayout-narrow", "SettingsGeneralPane", {{"openAtRestartState", "off"}}, {600, 640}, {},
                 "general");
        }
    }
};

QTEST_MAIN(SettingsFeatureTests)
#include "settings_feature_tests.moc"
