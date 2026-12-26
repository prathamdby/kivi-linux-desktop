// The first-run walkthrough, src/ui/qml/welcome: its rules as JavaScript
// modules, and its pages driven the way a person drives them.

#include "support/qml.h"

#include <QJSValue>
#include <QQmlContext>
#include <QQuickView>
#include <QTemporaryDir>

#include <memory>

using kivi::ui::Theme;

namespace {

// WelcomeFlow.qml in a window of the stage's own size, with no daemon behind it.
struct Walkthrough {
    explicit Walkthrough(QVariantMap properties = {}) : theme(themeDir.path(), nullptr) {
        theme.setAppearance(QStringLiteral("light"));
        view.engine()->rootContext()->setContextProperty(QStringLiteral("theme"), &theme);
        QObject::connect(view.engine(), &QQmlEngine::warnings, &view, [this](const QList<QQmlError> &errors) {
            for (const auto &error : errors)
                warnings << error.toString();
        });
        const QVariantMap defaults{{"desktop", "hyprland"}, {"reducedMotion", true}, {"userId", "User-1"},
                                   {"orgId", "org-1"}, {"workspaceId", "ws-1"}, {"displayName", "Asha Rao"}};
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
    QString screen() const { return flow()->property("screen").toString(); }
    QVariantMap settings() const { return flow()->property("settings").toMap(); }
    QQuickItem *item(const QString &name) const { return support::item(view.rootObject(), name); }
    QString text(const QString &name) const {
        auto *found = item(name);
        return found ? found->property("text").toString() : QStringLiteral("<no ") + name + '>';
    }
    bool shown(const QString &name) const {
        auto *found = item(name);
        return found && found->isVisible();
    }
    // Waits until a person could click it, then clicks once.
    bool click(const QString &name) {
        const bool ready = QTest::qWaitFor([&] {
            auto *found = item(name);
            return found && found->isVisible() && found->isEnabled();
        }, 3000);
        if (!ready)
            return false;
        QTest::qWait(50); // positioners lay out on the next frame
        auto *found = item(name);
        const QPointF centre = found->mapToScene(QPointF(found->width() / 2, found->height() / 2));
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, centre.toPoint());
        return true;
    }
    void go(const QString &name) { QMetaObject::invokeMethod(flow(), "go", Q_ARG(QVariant, name)); }
    void press(const QString &role) { QMetaObject::invokeMethod(practice(), "press", Q_ARG(QVariant, role)); }
    void release(const QString &role) { QMetaObject::invokeMethod(practice(), "release", Q_ARG(QVariant, role)); }
    // What the take pipeline reports when a dictation lands.
    void settle(const QString &words, bool authored = false) {
        practice()->setProperty("phase", "listening");
        practice()->setProperty("phase", "processing");
        practice()->setProperty("text", words);
        practice()->setProperty(authored ? "authored" : "ratable", true);
        practice()->setProperty("phase", "settled");
    }

    bool active = false;
    QTemporaryDir themeDir;
    Theme theme;
    QStringList warnings;
    QQuickView view;
};

} // namespace

class WelcomeTests : public QObject {
    Q_OBJECT

private:
    QQmlEngine m_engine;

    QJSValue call(const QString &module, const QString &function, const QVariantList &arguments = {}) {
        const QJSValue loaded = m_engine.importModule(QStringLiteral(":/welcome/%1.mjs").arg(module));
        QJSValueList values;
        for (const auto &argument : arguments)
            values << m_engine.toScriptValue(argument);
        const QJSValue result = loaded.property(function).call(values);
        if (result.isError())
            qWarning() << module << function << result.toString();
        return result;
    }
    QString string(const QString &module, const QString &function, const QVariantList &arguments = {}) {
        return call(module, function, arguments).toString();
    }
    QVariantMap map(const QString &module, const QString &function, const QVariantList &arguments = {}) {
        return call(module, function, arguments).toVariant().toMap();
    }

private slots:
    void scenesFollowTheJourney() {
        QStringList path{"SignedIn"};
        while (!call("Journey", "forward", {path.last(), true}).isNull())
            path << string("Journey", "forward", {path.last(), true});
        QCOMPARE(path, QStringList({"SignedIn", "Language", "Permissions", "Meet", "Helper", "Dictate", "Overview",
                                    "Chord", "HeyKivi", "Role", "Styles", "Go"}));
        QCOMPARE(string("Journey", "forward", {"Role", false}), QStringLiteral("Go"));
        for (const auto &[from, to] : QList<std::pair<QString, QString>>{
                 {"Meet", "Language"}, {"Helper", "Meet"}, {"Dictate", "Helper"}, {"Overview", "Dictate"},
                 {"Chord", "Overview"}, {"HeyKivi", "Chord"}, {"Pizza", "HeyKivi"}, {"Role", "HeyKivi"},
                 {"Styles", "Role"}, {"Go", "Styles"}, {"Hold", "Go"}, {"MoreExamples", "Go"}})
            QCOMPARE(string("Journey", "back", {from, true}), to);
        QCOMPARE(string("Journey", "back", {"Go", false}), QStringLiteral("HeyKivi"));
        for (const auto &[saved, entry] : QList<std::pair<QString, QString>>{
                 {"", "Meet"}, {"nonsense", "Meet"}, {"Language", "Meet"}, {"Dictate", "Dictate"}, {"Hold", "Go"},
                 {"MoreExamples", "Go"}, {"Pizza", "Role"}, {"Go", "Go"}})
            QCOMPARE(string("Journey", "lessonEntry", {saved}), entry);
    }

    void continueWaitsForTheLesson() {
        const auto can = [this](const QString &scene, const QVariantMap &state) {
            return call("Journey", "canContinue", {scene, state}).toBool();
        };
        QVERIFY(can("Helper", {}));
        QVERIFY(!can("Meet", {}));
        QVERIFY(can("Meet", {{"verified", true}}));
        QVERIFY(!can("Dictate", {}));
        QVERIFY(can("Dictate", {{"completed", true}}));
        for (const QString busy : {"pressed", "recording", "saving", "finishing"})
            QVERIFY2(!can("Dictate", {{"completed", true}, {busy, true}}), qPrintable(busy));

        const auto done = [this](const QString &scene, QVariantMap change) {
            QVariantMap take{{"phase", "settled"}, {"text", "hello"}, {"ratable", true}, {"authored", false}};
            for (auto it = change.begin(); it != change.end(); ++it)
                take.insert(it.key(), it.value());
            return call("Journey", "completedTake", {scene, take}).toBool();
        };
        QVERIFY(done("Dictate", {}));
        QVERIFY(!done("Dictate", {{"phase", "processing"}}));
        QVERIFY(!done("Dictate", {{"text", "   "}}));
        QVERIFY(!done("Dictate", {{"ratable", false}}));
        QVERIFY(!done("Dictate", {{"clarification", QVariantMap{{"question", "Which?"}}}}));
        QVERIFY(!done("HeyKivi", {}));
        QVERIFY(done("HeyKivi", {{"ratable", false}, {"authored", true}}));
        QVERIFY(!done("Meet", {}));
    }

    void languagesDefaultAndSave() {
        QCOMPARE(map("Languages", "defaults", {QVariantMap{}}),
                 QVariantMap({{"primary", ""}, {"secondary", "hi-IN"}}));
        QCOMPARE(map("Languages", "defaults",
                     {QVariantMap{{"languageHint", "ta_in"}, {"secondaryLanguageHint", "en"}}}),
                 QVariantMap({{"primary", "ta-IN"}, {"secondary", "en-IN"}}));
        // Urdu can only be a second language.
        QCOMPARE(map("Languages", "defaults", {QVariantMap{{"languageHint", "ur-IN"}}}),
                 QVariantMap({{"primary", ""}, {"secondary", ""}}));

        const auto count = [this](bool secondary, const QString &primary, const QString &search) {
            return call("Languages", "matches", {secondary, primary, search}).property("length").toInt();
        };
        QCOMPARE(count(false, "", ""), 12);
        QCOMPARE(count(true, "", ""), 24);
        QCOMPARE(count(true, "hi-IN", ""), 23);
        QCOMPARE(count(false, "", "tamil"), 1);
        QCOMPARE(count(false, "", "auto"), 1);
        QCOMPARE(count(false, "", "zzz"), 0);

        const auto romanize = [this](const QString &primary, const QString &secondary, bool wanted,
                                     const QVariant &global) {
            return call("Languages", "choice", {primary, secondary, wanted, global}).property("romanize");
        };
        QVERIFY(romanize("en-IN", "", false, true).isNull());
        QVERIFY(romanize("hi-IN", "", true, true).isNull());
        QCOMPARE(romanize("hi-IN", "", false, true).toBool(), false);
        QCOMPARE(romanize("hi-IN", "", true, QVariant::fromValue(nullptr)).toBool(), true);
        QCOMPARE(map("Languages", "choice", {"hi-IN", "hi-IN", true, true}).value("secondary").toString(), QString());
        QCOMPARE(string("Languages", "example", {"", "hi-IN", true}), QStringLiteral("namaste, aap kaise hain?"));
    }

    void progressBelongsToOneAccount() {
        QVariantMap settings{{"hasOnboarded", true}};
        // The first account inherits an install from before accounts, once.
        QVERIFY(call("Progress", "isOnboarded", {settings, "first"}).toBool());
        settings = map("Progress", "apply", {settings, map("Progress", "markOnboarded", {settings, "first"})});
        QVERIFY(call("Progress", "isOnboarded", {settings, "first"}).toBool());
        QVERIFY(!call("Progress", "isOnboarded", {settings, "second"}).toBool());

        settings = map("Progress", "apply", {settings, map("Progress", "saveScene", {settings, "second", "Dictate"})});
        settings = map("Progress", "apply", {settings, map("Progress", "saveLanguageDone", {settings, "second"})});
        QCOMPARE(string("Progress", "savedScene", {settings, "second"}), QStringLiteral("Dictate"));
        QVERIFY(call("Progress", "languageDone", {settings, "second"}).toBool());
        QCOMPARE(string("Progress", "savedScene", {settings, "third"}), QString());
        settings = map("Progress", "apply", {settings, map("Progress", "saveScene", {settings, "third", "Meet"})});
        QVERIFY(!settings.contains("onboardingLanguageDone"));
        QCOMPARE(string("Progress", "savedScene", {settings, "second"}), QString());

        settings = map("Progress", "apply", {settings, map("Progress", "markOnboarded", {settings, "third"})});
        QVERIFY(!settings.contains("onboardingScene"));
        QVERIFY(!settings.contains("onboardingProgressAccount"));

        QCOMPARE(string("Progress", "accountKey", {" User-9 "}), QStringLiteral("user-9"));
        QCOMPARE(string("Progress", "owner", {"u", "o", "w"}), QStringLiteral("tenant-v1:[\"u\",\"o\",\"w\"]"));
        QCOMPARE(string("Progress", "owner", {"u", "", "w"}), QString());
        settings = map("Progress", "apply", {settings, map("Progress", "queueScript", {"who", false})});
        settings = map("Progress", "apply", {settings, map("Progress", "queueStyles",
                                                           {settings, "who", QVariantMap{{"Email", "formal"}}})});
        QVERIFY(settings.contains("pendingOnboardingStyles"));
        settings = map("Progress", "apply", {settings, map("Progress", "clearPending")});
        QVERIFY(!settings.contains("pendingOnboardingStyles"));
        QVERIFY(!settings.contains("pendingOnboardingScriptOwner"));
        QVERIFY(!settings.contains("pendingOnboardingRomanize"));
    }

    void shortcutsAreCheckedBeforeUse() {
        QCOMPARE(string("Chords", "defaultTalk", {"gnome"}), QStringLiteral("Ctrl + Alt + Space"));
        QCOMPARE(string("Chords", "defaultTalk", {"sway"}), QStringLiteral("Right Alt"));
        QCOMPARE(string("Chords", "defaultHeyKivi", {"kde"}), QStringLiteral("Ctrl + Alt + E"));
        QCOMPARE(string("Chords", "defaultHeyKivi", {"x11"}), QStringLiteral("Super + Alt + E"));

        const auto refusal = [this](const QString &candidate, bool heyKivi, const QString &other) {
            return string("Chords", "refusal", {candidate, heyKivi, other, "sway"});
        };
        QCOMPARE(refusal("Right Ctrl", false, "Super + Alt + E"), QString());
        QCOMPARE(refusal("E", false, "Super + Alt + E"),
                 QStringLiteral("Pick a key you can hold, like Right Ctrl or Right Alt. A lone key stops typing in "
                                "other apps."));
        QCOMPARE(refusal("Shift + E", true, "Right Alt"),
                 QStringLiteral("Pick a shortcut with Ctrl, Alt or Super, like Super + Alt + E. A lone key stops "
                                "typing in other apps."));
        QCOMPARE(refusal("Right Alt", true, "Right Alt"),
                 QStringLiteral("That's your talk hotkey (Right Alt). Pick a different key."));
        QCOMPARE(refusal("Ctrl + Alt + E", false, "Ctrl + Alt"),
                 QStringLiteral("Every press would also fire Hey Kivi (Ctrl + Alt), so it could never dictate. Pick "
                                "a different key."));
        QCOMPARE(refusal("Ctrl + Alt", true, "Ctrl + Alt + E"),
                 QStringLiteral("Hey Kivi would fire every time you press your Kivi key (Ctrl + Alt + E). Pick a "
                                "different key."));

        QCOMPARE(string("Chords", "captured", {int(Qt::Key_E), int(Qt::ControlModifier | Qt::AltModifier), 0}),
                 QStringLiteral("Ctrl + Alt + E"));
        QCOMPARE(string("Chords", "captured", {int(Qt::Key_Alt), int(Qt::AltModifier), 0xffea}),
                 QStringLiteral("Right Alt"));
    }

    void styleExamplesKeepTheirMarkup() {
        QCOMPARE(string("StyleData", "styledText", {"# [[Title]]\n• a < b\n\n**bold**", "#000000"}),
                 QStringLiteral("<b><big><font color=\"#000000\">Title</font></big></b><br>• a &lt; b<br><br>"
                                "<b>bold</b>"));
        QCOMPARE(string("StyleData", "spokenName", {"Best,\nPranav", "Asha"}), QStringLiteral("Best,\nAsha"));
        QCOMPARE(string("StyleData", "spokenName", {"Pranav", "there"}), QStringLiteral("Pranav"));
        QCOMPARE(string("ExampleData", "resultFor", {0, "there"}).right(11), QStringLiteral("Thanks,\nYou"));
        QCOMPARE(string("ExampleData", "note", {1, "Super + Alt + E"}),
                 QStringLiteral("Select the words to change, then press Super + Alt + E."));
    }

    void firstRunWalksToTheEnd() {
        Walkthrough app(QVariantMap{{"reducedMotion", false}, {"micStatus", "allowed"},
                                    {"styleGroups", QVariantMap{{"Developer", "standard"}}}});
        QVERIFY(app.flow() && app.active);
        QSignalSpy finished(app.flow(), SIGNAL(finished(QVariant)));
        QCOMPARE(app.text("signedInHeading"), QStringLiteral("You’re in."));
        QVERIFY(!app.shown("stageBack") && !app.shown("stageSkip"));

        QTRY_COMPARE_WITH_TIMEOUT(app.screen(), QStringLiteral("language"), 4000);
        QCOMPARE(app.text("languageHeading"), QStringLiteral("Your languages. Your voice."));
        QVERIFY(app.click("languageNext"));
        QCOMPARE(app.settings().value("secondaryLanguageHint").toString(), QStringLiteral("hi-IN"));
        QCOMPARE(app.settings().value("pendingOnboardingRomanize").toBool(), true);
        QVERIFY(app.settings().value("onboardingLanguageDone").toBool());

        QCOMPARE(app.screen(), QStringLiteral("permissions"));
        // Nothing to warn about, so the page goes on by itself.
        QTRY_COMPARE_WITH_TIMEOUT(app.scene(), QStringLiteral("Meet"), 5000);

        QCOMPARE(app.text("lessonHeading"), QStringLiteral("Press Right Alt to activate Kivi."));
        QVERIFY(!app.shown("lessonNext") && !app.shown("stageBack") && app.shown("stageSkip"));
        app.press("edit");
        app.release("edit");
        QVERIFY(!app.shown("lessonVerified"));
        app.press("talk");
        QCOMPARE(app.text("lessonHeading"), QStringLiteral("That’s the one."));
        app.release("talk");
        QVERIFY(app.shown("lessonVerified"));
        QVERIFY(app.click("lessonNext"));

        QCOMPARE(app.scene(), QStringLiteral("Helper"));
        QTRY_COMPARE_WITH_TIMEOUT(app.text("lessonHeading"), QStringLiteral("Right here whenever you need it."), 3000);
        QVERIFY(app.click("lessonNext"));

        QCOMPARE(app.scene(), QStringLiteral("Dictate"));
        QCOMPARE(app.text("lessonHeading"), QStringLiteral("Let’s write your first message."));
        QCOMPARE(app.text("practiceInvitation"), QStringLiteral("↘  Click here to start"));
        QVERIFY(!app.shown("lessonNext") && app.shown("lessonFooter") && !app.shown("lessonCancel"));
        QSignalSpy talk(app.practice(), SIGNAL(talkEdge(bool)));
        app.press("talk");
        app.practice()->setProperty("phase", "listening");
        QCOMPARE(talk.count(), 1);
        QCOMPARE(app.text("lessonHeading"), QStringLiteral("Go ahead, I’m listening."));
        QCOMPARE(app.text("practiceInvitation"), QStringLiteral("Try saying"));
        QVERIFY(app.shown("lessonCancel") && !app.flow()->property("navigable").toBool());
        app.release("talk");
        app.settle("Seven works.");
        QCOMPARE(app.text("lessonHeading"), QStringLiteral("Your words are in."));
        QCOMPARE(app.text("practiceEditor"), QStringLiteral("Seven works."));
        QTRY_VERIFY(app.shown("practiceSent"));
        QVERIFY(app.click("lessonNext"));

        QCOMPARE(app.text("examplesHeading"), QStringLiteral("Meet Hey Kivi."));
        QVERIFY(app.click("examplesNext"));
        QCOMPARE(app.scene(), QStringLiteral("Chord"));
        app.press("edit");
        app.release("edit");
        QVERIFY(app.click("lessonNext"));

        QCOMPARE(app.text("lessonHeading"), QStringLiteral("A few words. A complete email."));
        QSignalSpy edit(app.practice(), SIGNAL(editEdge(bool)));
        app.press("talk");
        QVERIFY(!app.practice()->property("pressed").toBool());
        app.press("edit");
        app.release("edit");
        QCOMPARE(edit.count(), 2);
        app.settle("Hi Maya,", true);
        QCOMPARE(app.text("lessonHeading"), QStringLiteral("Your email is ready."));
        QVERIFY(app.click("lessonNext"));

        QCOMPARE(app.text("roleHeading"), QStringLiteral("What do you do?"));
        QVERIFY(app.click("role Founder"));
        QVERIFY(app.click("role Developer"));
        QVERIFY(app.click("roleNext"));
        QCOMPARE(app.settings().value("onboardingRoles").toMap().value("User-1").toStringList(),
                 QStringList({"Developer", "Founder"}));

        QCOMPARE(app.text("stylesHeading"), QStringLiteral("How do you want to sound?"));
        QSignalSpy save(app.flow(), SIGNAL(stylesSaveRequested(QVariant)));
        QVERIFY(app.click("styleCard formal"));
        QCOMPARE(app.text("stylesNext"), QStringLiteral("Use these styles"));
        QVERIFY(app.click("stylesNext"));
        QCOMPARE(save.count(), 1);
        QCOMPARE(app.text("stylesNext"), QStringLiteral("Saving…"));
        QVERIFY(!app.flow()->property("navigable").toBool());
        QVERIFY(app.settings().contains("pendingOnboardingStyles"));
        QMetaObject::invokeMethod(app.flow()->property("page").value<QObject *>(), "saveSucceeded");

        QCOMPARE(app.scene(), QStringLiteral("Go"));
        QCOMPARE(app.text("lessonHeading"), QStringLiteral("You’re ready to go."));
        QVERIFY(app.click("lessonNext"));
        QCOMPARE(finished.count(), 1);
        QCOMPARE(finished.at(0).at(0).toMap().value("talk").toString(), QStringLiteral("Right Alt"));
        QCOMPARE(app.settings().value("onboardedAccounts").toStringList(), QStringList{"user-1"});
        QVERIFY(!app.settings().contains("onboardingScene"));
        QCOMPARE(app.warnings, QStringList());
    }

    void skipAndBackFollowTheRules() {
        Walkthrough app(QVariantMap{{"settings", QVariantMap{{"onboardingScene", "Dictate"}}}});
        // An unfinished run comes back through the microphone check.
        QCOMPARE(app.screen(), QStringLiteral("permissions"));
        QVERIFY(!app.shown("stageSkip"));
        QTRY_VERIFY_WITH_TIMEOUT(app.shown("stageSkip"), 5000);
        QVERIFY(app.click("stageSkip"));
        QCOMPARE(app.scene(), QStringLiteral("Dictate"));

        QVERIFY(app.click("stageBack"));
        QCOMPARE(app.scene(), QStringLiteral("Helper"));
        QVERIFY(!app.shown("stageSkip"));
        app.go("Meet");
        QVERIFY(!app.shown("stageBack"));
        app.go("Chord");
        QVERIFY(app.click("stageSkip"));
        QCOMPARE(app.scene(), QStringLiteral("HeyKivi"));
        QVERIFY(app.click("stageSkip"));
        QCOMPARE(app.scene(), QStringLiteral("Role"));
        QVERIFY(app.click("stageSkip"));
        QCOMPARE(app.scene(), QStringLiteral("Styles"));
        QVERIFY(!app.settings().contains("onboardingRoles"));
        QCOMPARE(app.text("stylesNotice"), QStringLiteral("You can set this group up later in Styles."));
        QVERIFY(app.click("stageSkip"));
        QCOMPARE(app.scene(), QStringLiteral("Go"));
        QVERIFY(app.click("lessonTryHold"));
        QCOMPARE(app.text("lessonHeading"), QStringLiteral("Hold Right Alt to reply."));
        QVERIFY(app.click("stageBack"));
        QVERIFY(app.click("lessonMoreExamples"));
        QCOMPARE(app.text("examplesHeading"), QStringLiteral("More ways to use Hey Kivi."));
        QVERIFY(app.click("examplesNext"));
        QCOMPARE(app.scene(), QStringLiteral("Go"));
        QCOMPARE(app.warnings, QStringList());
    }

    void replayStartsAtTheGreetingAndStoresNoProgress() {
        Walkthrough app(QVariantMap{{"replay", true},
                                    {"settings", QVariantMap{{"onboardedAccounts", QStringList{"user-1"}}}}});
        QSignalSpy stored(app.flow(), SIGNAL(storeRequested(QVariant)));
        QCOMPARE(app.screen(), QStringLiteral("greeting"));
        QCOMPARE(app.text("greetingHello"), QStringLiteral("Hi, welcome to Kivi!"));
        QCOMPARE(app.text("greetingSecondLine"), QStringLiteral("turn into text,"));
        QTest::keyClick(&app.view, Qt::Key_Return);
        QCOMPARE(app.scene(), QStringLiteral("SignedIn"));
        app.go("Meet");
        app.go("Go");
        QCOMPARE(stored.count(), 0);
        QCOMPARE(app.warnings, QStringList());
    }

    void languageMenuSearchesAndPicks() {
        Walkthrough app;
        QTRY_COMPARE_WITH_TIMEOUT(app.screen(), QStringLiteral("language"), 4000);
        QVERIFY(app.click("primaryLanguage"));
        QTRY_VERIFY(app.shown("primarySearch"));
        for (const QChar letter : QStringLiteral("engl"))
            QTest::keyClick(&app.view, letter.toLatin1());
        QVERIFY(app.click("language en-IN"));
        QVERIFY(!app.shown("primarySearch"));
        QVERIFY(app.click("secondaryLanguage"));
        QVERIFY(app.click("language "));
        // English only has no script to choose.
        QVERIFY(!app.shown("scriptHeading"));
        QCOMPARE(app.text("languageExample"), QStringLiteral("Good morning, how are you?"));
        QVERIFY(app.click("secondaryLanguage"));
        QTRY_VERIFY(app.shown("secondarySearch"));
        for (const QChar letter : QStringLiteral("zzz"))
            QTest::keyClick(&app.view, letter.toLatin1());
        QTRY_VERIFY(app.shown("secondaryNone"));
        QTest::keyClick(&app.view, Qt::Key_Escape);
        QTRY_VERIFY(!app.shown("secondarySearch"));
        QVERIFY(app.click("languageNext"));
        QVERIFY(!app.settings().contains("pendingOnboardingRomanize"));
        QCOMPARE(app.warnings, QStringList());
    }

    void microphoneProblemsAreExplained() {
        Walkthrough app(QVariantMap{{"settings", QVariantMap{{"onboardingScene", "Meet"}}}});
        QObject *flow = app.flow();
        flow->setProperty("micDevices", QVariantList{QVariantMap{{"id", "usb"}, {"name", "USB"}}});
        flow->setProperty("micStatus", "failed");
        QCOMPARE(app.text("permissionsCopy"),
                 QStringLiteral("Kivi couldn’t start your microphone.\nChoose another one below, or check it in Sound "
                                "settings."));
        QVERIFY(app.shown("permissionsDevices"));
        QSignalSpy chosen(flow, SIGNAL(micDeviceChosen(QString)));
        QVERIFY(app.click("permissionsDevices"));
        QTRY_VERIFY(app.shown("permissionsDevicesSearch"));
        QVERIFY(app.click("device usb"));
        QCOMPARE(chosen.count(), 1);
        QCOMPARE(chosen.at(0).at(0).toString(), QStringLiteral("usb"));
        QSignalSpy check(flow, SIGNAL(micCheckRequested()));
        QVERIFY(app.click("permissionsAction"));
        QCOMPARE(check.count(), 1);
        flow->setProperty("micStatus", "noDevice");
        QCOMPARE(app.text("permissionsCopy"),
                 QStringLiteral("Kivi can’t find a microphone.\nConnect one, then check again."));
        flow->setProperty("micHint", "muted");
        flow->setProperty("micStatus", "allowed");
        QCOMPARE(app.text("permissionsHint"), QStringLiteral("Your microphone is muted, so Kivi would hear silence."));
        QVERIFY(!app.shown("stageSkip"));
        QVERIFY(app.click("permissionsAction"));
        QCOMPARE(app.scene(), QStringLiteral("Meet"));
        QCOMPARE(app.warnings, QStringList());
    }

    void practiceCanBeCancelledAndAsksBack() {
        Walkthrough app;
        app.go("HeyKivi");
        QSignalSpy cancelled(app.practice(), SIGNAL(cancelled()));
        app.press("edit");
        app.practice()->setProperty("phase", "listening");
        QTest::keyClick(&app.view, Qt::Key_Escape);
        QCOMPARE(cancelled.count(), 1);
        app.practice()->setProperty("hint", "Didn’t catch that.");
        app.practice()->setProperty("phase", "idle");
        QCOMPARE(app.text("lessonSubtitle"), QStringLiteral("Didn’t catch that."));

        app.practice()->setProperty("clarification",
                                    QVariantMap{{"question", "Which Maya?"}, {"draft", ""}, {"actionEnabled", true}});
        QVERIFY(app.shown("practiceClarification"));
        QVERIFY(!app.item("practiceAnswerContinue")->isEnabled());
        QSignalSpy answered(app.practice(), SIGNAL(answerSubmitted()));
        QVERIFY(app.click("practiceAnswer"));
        QTest::keyClick(&app.view, 'M');
        QVERIFY(app.click("practiceAnswerContinue"));
        QCOMPARE(answered.count(), 1);
        app.settle("Hi Maya,", true);
        QVERIFY(!app.shown("lessonNext"));
        app.practice()->setProperty("clarification", QVariant::fromValue(nullptr));
        QVERIFY(app.shown("lessonNext"));
        QCOMPARE(app.warnings, QStringList());
    }

    void recordedShortcutReplacesTheDefault() {
        Walkthrough app(QVariantMap{{"captureAvailable", true}});
        app.go("Meet");
        QSignalSpy chosen(app.flow(), SIGNAL(keyChosen(QString,QString)));
        QVERIFY(app.click("lessonChangeKey"));
        QCOMPARE(app.text("keyPickerTitle"), QStringLiteral("Choose your Kivi key."));
        QCOMPARE(app.text("keyPickerReset"), QStringLiteral("Reset to Right Alt"));
        QTest::keyClick(&app.view, Qt::Key_E);
        QVERIFY(app.text("keyPickerNote").startsWith("Pick a key you can hold"));
        QTest::keyClick(&app.view, Qt::Key_K, Qt::ControlModifier);
        QCOMPARE(chosen.count(), 1);
        QCOMPARE(chosen.at(0).at(1).toString(), QStringLiteral("Ctrl + K"));
        QVERIFY(app.click("keyPickerDone"));
        QCOMPARE(app.text("lessonHeading"), QStringLiteral("Press Ctrl + K to activate Kivi."));
        QCOMPARE(app.warnings, QStringList());
    }

    void listsCloseOutsideAndReturnFocus() {
        Walkthrough app(QVariantMap{{"settings", QVariantMap{{"onboardingScene", "Meet"}}},
                                    {"micStatus", "failed"},
                                    {"micDevices", QVariantList{QVariantMap{{"id", "usb"}, {"name", "USB"}}}}});
        QVERIFY(app.active);
        QVERIFY(app.click(QStringLiteral("permissionsDevices")));
        QTRY_VERIFY(app.shown(QStringLiteral("permissionsDevicesSearch")));
        QTest::mouseClick(&app.view, Qt::LeftButton, Qt::NoModifier, QPoint(20, 40));
        QTRY_VERIFY(!app.shown(QStringLiteral("permissionsDevicesSearch")));
        QVERIFY(app.click(QStringLiteral("permissionsDevices")));
        QVERIFY(app.click(QStringLiteral("device usb")));
        QTRY_VERIFY(app.item(QStringLiteral("permissionsDevices"))->hasActiveFocus());

        Walkthrough language;
        QTRY_COMPARE_WITH_TIMEOUT(language.screen(), QStringLiteral("language"), 4000);
        QVERIFY(language.click(QStringLiteral("primaryLanguage")));
        QVERIFY(language.click(QStringLiteral("language en-IN")));
        QTRY_VERIFY(language.item(QStringLiteral("primaryLanguage"))->hasActiveFocus());
        QCOMPARE(app.warnings, QStringList());
        QCOMPARE(language.warnings, QStringList());
    }

    void openSoundSettingsIsALink() {
        Walkthrough app(QVariantMap{{"settings", QVariantMap{{"onboardingScene", "Meet"}}},
                                    {"micStatus", "failed"}});
        QVERIFY(app.active);
        QVERIFY(app.shown(QStringLiteral("permissionsSound")));
        QCOMPARE(app.text(QStringLiteral("permissionsSound")), QStringLiteral("Open Sound settings"));
        QSignalSpy sound(app.flow(), SIGNAL(soundSettingsRequested()));
        QVERIFY(app.click(QStringLiteral("permissionsSound")));
        QCOMPARE(sound.count(), 1);
        QCOMPARE(app.screen(), QStringLiteral("permissions"));

        app.flow()->setProperty("micStatus", QStringLiteral("noDevice"));
        QVERIFY(!app.shown(QStringLiteral("permissionsSound")));
        app.flow()->setProperty("micStatus", QStringLiteral("busy"));
        QVERIFY(!app.shown(QStringLiteral("permissionsSound")));
        app.flow()->setProperty("micHint", QStringLiteral("muted"));
        app.flow()->setProperty("micStatus", QStringLiteral("allowed"));
        QVERIFY(app.shown(QStringLiteral("permissionsSound")));
        QVERIFY(app.item(QStringLiteral("permissionsSound"))->y()
                > app.item(QStringLiteral("permissionsAction"))->y());
        QCOMPARE(app.warnings, QStringList());
    }

    void microphoneRecheckKeepsTheCard() {
        Walkthrough app(QVariantMap{{"settings", QVariantMap{{"onboardingScene", "Meet"}}},
                                    {"micStatus", "failed"},
                                    {"micDevices", QVariantList{QVariantMap{{"id", "usb"}, {"name", "USB"}}}}});
        QVERIFY(app.active);
        const QString copy = app.text(QStringLiteral("permissionsCopy"));
        QVERIFY(!copy.startsWith(QStringLiteral("Checking")));
        QVERIFY(app.shown(QStringLiteral("stageSkip")));
        QVERIFY(app.shown(QStringLiteral("permissionsDevices")));
        app.flow()->setProperty("micStatus", QStringLiteral("checking"));
        QCOMPARE(app.text(QStringLiteral("permissionsCopy")), copy);
        QVERIFY(app.shown(QStringLiteral("stageSkip")));
        QVERIFY(app.shown(QStringLiteral("permissionsDevices")));
        QVERIFY(!app.item(QStringLiteral("permissionsDevices"))->isEnabled());
        QVERIFY(!app.shown(QStringLiteral("permissionsAction")));
        QVERIFY(app.shown(QStringLiteral("permissionsRecheck")));
        QCOMPARE(app.text(QStringLiteral("permissionsRecheck")), QStringLiteral("Connecting…"));
        QCOMPARE(app.warnings, QStringList());
    }

    void clearedMicWarningWaitsForContinue() {
        Walkthrough app(QVariantMap{{"settings", QVariantMap{{"onboardingScene", "Meet"}}},
                                    {"micStatus", "allowed"},
                                    {"micHint", "muted"}});
        QVERIFY(app.active);
        QVERIFY(app.shown(QStringLiteral("permissionsAction")));
        QCOMPARE(app.text(QStringLiteral("permissionsAction")), QStringLiteral("Continue"));
        app.flow()->setProperty("micHint", QString());
        QTest::qWait(50);
        QCOMPARE(app.screen(), QStringLiteral("permissions"));
        QVERIFY(app.shown(QStringLiteral("permissionsAction")));
        QVERIFY(!app.shown(QStringLiteral("permissionsHint")));
        QCOMPARE(app.text(QStringLiteral("permissionsStatus")), QStringLiteral("✓ Microphone allowed"));
        QCOMPARE(app.warnings, QStringList());
    }

    void languageAndPermissionsEndTheRunningTake() {
        Walkthrough app(QVariantMap{{"settings", QVariantMap{{"onboardingScene", "Meet"}}}});
        QVERIFY(app.active);
        QCOMPARE(app.practice()->property("scene").toString(), QStringLiteral("Permissions"));

        app.go(QStringLiteral("Dictate"));
        app.practice()->setProperty("phase", "processing");
        QSignalSpy cancelled(app.practice(), SIGNAL(cancelled()));
        QVERIFY(QMetaObject::invokeMethod(app.flow(), "language", Q_ARG(QVariant, true)));
        QCOMPARE(app.practice()->property("scene").toString(), QStringLiteral("Language"));
        QCOMPARE(cancelled.count(), 1);
        app.press(QStringLiteral("talk"));
        QVERIFY(!app.practice()->property("pressed").toBool());

        app.go(QStringLiteral("Dictate"));
        app.practice()->setProperty("pressed", true);
        QSignalSpy again(app.practice(), SIGNAL(cancelled()));
        QVERIFY(QMetaObject::invokeMethod(app.flow(), "leaveLanguage", Q_ARG(QVariant, QVariant())));
        QCOMPARE(app.practice()->property("scene").toString(), QStringLiteral("Permissions"));
        QCOMPARE(again.count(), 1);
        app.press(QStringLiteral("talk"));
        QVERIFY(!app.practice()->property("pressed").toBool());
        QCOMPARE(app.warnings, QStringList());
    }

    void pendingScriptBeatsTheAccountValue() {
        const QString owner = QStringLiteral("tenant-v1:[\"User-1\",\"org-1\",\"ws-1\"]");
        const QVariantMap pending{{"pendingOnboardingScriptOwner", owner}, {"pendingOnboardingRomanize", false}};
        QCOMPARE(call("Languages", "shownRomanize", {pending, owner, true}).toBool(), false);
        QCOMPARE(call("Languages", "scriptBaseline", {pending, owner, true}).toBool(), false);
        QVariantMap other = pending;
        other.insert(QStringLiteral("pendingOnboardingScriptOwner"), QStringLiteral("someone-else"));
        QCOMPARE(call("Languages", "shownRomanize", {other, owner, true}).toBool(), true);
        QVERIFY(call("Languages", "scriptBaseline", {other, owner, QVariant::fromValue(nullptr)}).isNull());

        Walkthrough app(QVariantMap{{"globalRomanize", true},
                                    {"settings", QVariantMap{{"pendingOnboardingScriptOwner", owner},
                                                             {"pendingOnboardingRomanize", false},
                                                             {"onboardingScene", "Meet"}}}});
        QVERIFY(app.active);
        QVERIFY(QMetaObject::invokeMethod(app.flow(), "language", Q_ARG(QVariant, true)));
        QCOMPARE(app.screen(), QStringLiteral("language"));
        QVERIFY(app.item(QStringLiteral("nativeScript"))->property("checked").toBool());
        QSignalSpy chosen(app.flow(), SIGNAL(languageChosen(QVariant)));
        QVERIFY(app.click(QStringLiteral("englishLetters")));
        QVERIFY(app.click(QStringLiteral("languageNext")));
        QCOMPARE(chosen.count(), 1);
        QCOMPARE(chosen.at(0).at(0).toMap().value("romanize").toBool(), true);
        QCOMPARE(app.warnings, QStringList());
    }

    void lessonInputNeedsAVisibleWindow() {
        const auto gate = [this](bool visible, bool minimized) {
            return call("Journey", "canReceiveLessonInput", {visible, minimized}).toBool();
        };
        QVERIFY(gate(true, false));
        QVERIFY(!gate(true, true));
        QVERIFY(!gate(false, false));

        Walkthrough app(QVariantMap{{"settings", QVariantMap{{"onboardingScene", "Meet"}}}});
        QVERIFY(app.active);
        app.go(QStringLiteral("Dictate"));
        QCOMPARE(app.practice()->property("canReceiveInput").toBool(), true);
        app.practice()->setProperty("canReceiveInput", false);
        app.press(QStringLiteral("talk"));
        QVERIFY(!app.practice()->property("pressed").toBool());
        QCOMPARE(app.warnings, QStringList());
    }

    void resetSitsAboveTheKeyNote() {
        Walkthrough app({{"captureAvailable", true}});
        QVERIFY(app.active);
        app.go(QStringLiteral("Meet"));
        QVERIFY(app.click(QStringLiteral("lessonChangeKey")));
        auto *reset = app.item(QStringLiteral("keyPickerReset"));
        auto *note = app.item(QStringLiteral("keyPickerNote"));
        QVERIFY(reset && note);
        QVERIFY(reset->y() < note->y());
        QCOMPARE(app.warnings, QStringList());
    }
    void markupCharactersAreEscaped() {
        QCOMPARE(string("Html", "escapeHtml", {"a & b < c > d \"e\""}),
                 QStringLiteral("a &amp; b &lt; c &gt; d &quot;e&quot;"));
    }
    void bannerSitsBetweenTheEscapeQuestionAndTheNotice() {
        const QString banner = QStringLiteral("connection dropped — your recording is saved");
        const QString notice = QStringLiteral("Didn’t catch that.");
        const auto subtitle = [this, &notice](const QString &shown, bool escapePending) {
            return map("LessonCopy", "lessonView",
                       {QVariantMap{{"scene", "Dictate"}, {"talk", "Right Alt"}, {"banner", shown},
                                    {"notice", notice}, {"escapePending", escapePending}}})
                .value(QStringLiteral("subtitle"))
                .toString();
        };
        QCOMPARE(subtitle(banner, false), banner);
        QVERIFY(subtitle(banner, true).startsWith(QStringLiteral("did you mean to cancel this take?")));
        QCOMPARE(subtitle(QString(), false), notice);
        QCOMPARE(subtitle(QStringLiteral("new session"), false), notice);
    }

    void lessonBannerLastsUntilAnotherScene() {
        const QString banner = QStringLiteral("connection dropped — your recording is saved");
        Walkthrough app(QVariantMap{{"settings", QVariantMap{{"onboardingScene", "Meet"}}}});
        QVERIFY(app.active);
        app.go(QStringLiteral("Dictate"));
        app.practice()->setProperty("banner", banner);
        QCOMPARE(app.text(QStringLiteral("lessonSubtitle")), banner);
        app.go(QStringLiteral("HeyKivi"));
        QCOMPARE(app.practice()->property("banner").toString(), QString());
        QCOMPARE(app.warnings, QStringList());
    }
    void clearedWarningKeepsSoundSettings() {
        Walkthrough app(QVariantMap{{"settings", QVariantMap{{"onboardingScene", "Meet"}}},
                                    {"micStatus", "allowed"},
                                    {"micHint", "muted"},
                                    {"micDevices", QVariantList{QVariantMap{{"id", "usb"}, {"name", "USB"}}}}});
        QVERIFY(app.active);
        QVERIFY(app.shown(QStringLiteral("permissionsHint")));
        QVERIFY(app.shown(QStringLiteral("permissionsDevices")));
        app.flow()->setProperty("micHint", QString());
        QTest::qWait(50);
        QCOMPARE(app.screen(), QStringLiteral("permissions"));
        QVERIFY(app.shown(QStringLiteral("permissionsAction")));
        QCOMPARE(app.text(QStringLiteral("permissionsAction")), QStringLiteral("Continue"));
        QVERIFY(!app.shown(QStringLiteral("permissionsHint")));
        QVERIFY(!app.shown(QStringLiteral("permissionsDevices")));
        QVERIFY(app.shown(QStringLiteral("permissionsSound")));
        QVERIFY(app.item(QStringLiteral("permissionsSound"))->y()
                > app.item(QStringLiteral("permissionsAction"))->y());
        QCOMPARE(app.warnings, QStringList());
    }

    void lateMicWarningStopsThePage() {
        Walkthrough app(QVariantMap{{"settings", QVariantMap{{"onboardingScene", "Meet"}}},
                                    {"micStatus", "checking"}});
        QVERIFY(app.active);
        app.flow()->setProperty("micStatus", QStringLiteral("allowed"));
        app.flow()->setProperty("micHint", QStringLiteral("muted"));
        QTest::qWait(50);
        QCOMPARE(app.screen(), QStringLiteral("permissions"));
        QVERIFY(app.shown(QStringLiteral("permissionsHint")));
        QCOMPARE(app.text(QStringLiteral("permissionsAction")), QStringLiteral("Continue"));
        QCOMPARE(app.warnings, QStringList());
    }
    void cancelledSecondTakeKeepsTheSentence() {
        Walkthrough app;
        QVERIFY(app.active);
        app.go(QStringLiteral("Dictate"));
        app.settle(QStringLiteral("Seven works."));
        QCOMPARE(app.text("practiceEditor"), QStringLiteral("Seven works."));
        const auto opacity = [&app] { return app.item(QStringLiteral("practiceEditor"))->opacity(); };

        app.practice()->setProperty("phase", "listening");
        QCOMPARE(app.text("practiceEditor"), QStringLiteral("Seven works."));
        QVERIFY(app.shown("practiceEditor"));
        QCOMPARE(opacity(), 0.0);
        QVERIFY(app.shown("practiceSuggestion"));
        QCOMPARE(app.text("practiceInvitation"), QStringLiteral("Try saying"));
        QCOMPARE(app.item(QStringLiteral("practiceSuggestion"))->y(), app.item(QStringLiteral("practiceEditor"))->y());

        app.practice()->setProperty("phase", "idle");
        QCOMPARE(app.text("practiceEditor"), QStringLiteral("Seven works."));
        QCOMPARE(opacity(), 1.0);
        QVERIFY(!app.shown("practiceSuggestion"));
        QCOMPARE(app.text("practiceInvitation"), QStringLiteral("↘  Click here to start"));

        app.practice()->setProperty("phase", "listening");
        app.practice()->setProperty("phase", "processing");
        app.practice()->setProperty("text", QString());
        app.practice()->setProperty("ratable", false);
        app.practice()->setProperty("phase", "settled");
        QCOMPARE(app.text("practiceEditor"), QStringLiteral("Seven works."));
        QCOMPARE(opacity(), 1.0);
        QVERIFY(!app.shown("practiceSuggestion"));

        app.settle(QStringLiteral("Eight works."));
        QCOMPARE(app.text("practiceEditor"), QStringLiteral("Eight works."));
        QCOMPARE(app.warnings, QStringList());
    }
    void aWarnedPageStillWaitsAfterAnotherCheck() {
        for (const bool reduced : {true, false}) {
            Walkthrough app(QVariantMap{{"settings", QVariantMap{{"onboardingScene", "Meet"}}},
                                        {"reducedMotion", reduced},
                                        {"micStatus", "allowed"},
                                        {"micHint", "muted"}});
            QVERIFY(app.active);
            QTRY_VERIFY_WITH_TIMEOUT(app.shown(QStringLiteral("permissionsAction")), 3000);
            app.flow()->setProperty("micStatus", QStringLiteral("checking"));
            app.flow()->setProperty("micHint", QString());
            app.flow()->setProperty("micStatus", QStringLiteral("allowed"));
            QTRY_VERIFY_WITH_TIMEOUT(app.shown(QStringLiteral("permissionsAction")), 3000);
            QTest::qWait(reduced ? 50 : 1900);
            QCOMPARE(app.screen(), QStringLiteral("permissions"));
            QCOMPARE(app.warnings, QStringList());
        }
    }
    void theMicListClosesWithThePicker() {
        Walkthrough app(QVariantMap{{"settings", QVariantMap{{"onboardingScene", "Meet"}}},
                                    {"micStatus", "allowed"},
                                    {"micHint", "muted"},
                                    {"micDevices", QVariantList{QVariantMap{{"id", "usb"}, {"name", "USB"}}}}});
        QVERIFY(app.active);
        QVERIFY(app.click(QStringLiteral("permissionsDevices")));
        QTRY_VERIFY(app.shown(QStringLiteral("permissionsDevicesSearch")));
        app.flow()->setProperty("micHint", QString());
        app.flow()->setProperty("micHint", QStringLiteral("muted"));
        QVERIFY(app.shown(QStringLiteral("permissionsDevices")));
        QVERIFY(!app.shown(QStringLiteral("permissionsDevicesSearch")));
        QCOMPARE(app.warnings, QStringList());
    }
    void micWarningRowsWaitForTheConnection() {
        Walkthrough app(QVariantMap{{"settings", QVariantMap{{"onboardingScene", "Meet"}}},
                                    {"reducedMotion", false},
                                    {"micStatus", "allowed"},
                                    {"micHint", "muted"},
                                    {"micDevices", QVariantList{QVariantMap{{"id", "usb"}, {"name", "USB"}}}}});
        QVERIFY(app.active);
        QCOMPARE(app.text(QStringLiteral("permissionsStatus")), QStringLiteral("Connecting…"));
        for (const char *row : {"permissionsHint", "permissionsDevices", "permissionsAction", "permissionsSound"})
            QVERIFY2(!app.shown(QString::fromLatin1(row)), row);
        QTRY_VERIFY_WITH_TIMEOUT(app.shown(QStringLiteral("permissionsAction")), 3000);
        for (const char *row : {"permissionsHint", "permissionsDevices", "permissionsSound"})
            QVERIFY2(app.shown(QString::fromLatin1(row)), row);
        QCOMPARE(app.warnings, QStringList());
    }
    void textClearedBeforeATakeKeepsTheSentence() {
        Walkthrough app;
        QVERIFY(app.active);
        app.go(QStringLiteral("Dictate"));
        app.settle(QStringLiteral("Seven works."));
        app.practice()->setProperty("text", QString());
        app.practice()->setProperty("phase", "listening");
        app.practice()->setProperty("phase", "idle");
        QCOMPARE(app.text(QStringLiteral("practiceEditor")), QStringLiteral("Seven works."));
        QVERIFY(!app.shown(QStringLiteral("practiceSuggestion")));
        QCOMPARE(app.warnings, QStringList());
    }
};

QTEST_MAIN(WelcomeTests)
#include "welcome_tests.moc"
