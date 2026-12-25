// The Shortcuts pane.

#include "core/hotkey_chords.h"
#include "ui/models/hotkeysettings.h"

#include <QPointer>
#include <QtTest>

#include <functional>

using kivi::core::HotkeyChord;
using kivi::ui::HotkeySettings;

namespace {

HotkeyChord chord(const QString &storage) {
    return kivi::core::parseHotkeyChord(storage).value_or(HotkeyChord{});
}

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
        QObject::connect(&model, &HotkeySettings::pasteLastBindingRequested, &model,
                         [this](const QString &value) {
                             pasteBound << value;
                             if (!registrationWorks)
                                 model.setPasteLastError(registrationError);
                         });
    }
};

} // namespace

class UiHotkeysettingsTests : public QObject {
    Q_OBJECT

private slots:
    void settingsStoresBindsAndRefuses() {
        Shortcuts shortcuts;
        HotkeySettings &model = shortcuts.model;
        model.load({});
        QCOMPARE(model.talkChord(), QStringLiteral("Ctrl+Alt+Space"));
        QCOMPARE(model.heyKiviChord(), QStringLiteral("Super+Alt+E"));
        QCOMPARE(model.pasteLastChord(), QString());
        QVERIFY(model.escapeCancelsTake());
        QCOMPARE(model.resetTooltip(), QStringLiteral("Reset to Ctrl + Alt + Space"));

        model.commitTalk(QStringLiteral("Nope"));
        QVERIFY(shortcuts.talkBound.isEmpty() && shortcuts.stored.isEmpty());

        model.commitTalk(QStringLiteral("Super+Alt+E"));
        QCOMPARE(model.talkChord(), QStringLiteral("Ctrl+Alt+Space"));
        QVERIFY(shortcuts.talkBound.isEmpty() && shortcuts.stored.isEmpty());
        QCOMPARE(model.kiviNote(),
                 QStringLiteral("That's your Hey Kivi key (Super + Alt + E). Pick a different key."));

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
        QVERIFY(!model.escapeCancelsTake());

        model.resetPane();
        QCOMPARE(model.heyKiviChord(), QStringLiteral("Super+Alt+E"));
        QVERIFY(model.escapeCancelsTake());
        QVERIFY(!shortcuts.stored.contains(QStringLiteral("heyKiviChord")));
        QCOMPARE(shortcuts.stored.value(QStringLiteral("escapeCancelsTake")).toBool(), true);
    }

    void loadRepairsHeyAndOwesOneNotice() {
        Shortcuts shortcuts;
        shortcuts.model.load({{QStringLiteral("heyKiviChord"), QStringLiteral("Ctrl+Alt")}});
        QCOMPARE(shortcuts.model.heyKiviChord(), QStringLiteral("Super+Alt+E"));
        QCOMPARE(shortcuts.stored.value(QStringLiteral("heyKiviMovedNotice")).toString(),
                 QStringLiteral("Super+Alt+E"));
        QCOMPARE(shortcuts.model.takeMovedNotice(),
                 QStringLiteral("Your Hey Kivi key clashed with your Kivi key, so Kivi changed it to "
                                "Super + Alt + E."));
        QCOMPARE(shortcuts.model.takeMovedNotice(), QString());
        QVERIFY(!shortcuts.stored.contains(QStringLiteral("heyKiviMovedNotice")));
    }

    void savedNoticeIsShownOnceAndHiddenWhenHeyIsOff() {
        Shortcuts shortcuts;
        shortcuts.model.load({{QStringLiteral("heyKiviMovedNotice"), QStringLiteral("Super+Alt+E")}});
        QCOMPARE(shortcuts.model.takeMovedNotice(),
                 QStringLiteral("Your Hey Kivi key clashed with your Kivi key, so Kivi changed it to "
                                "Super + Alt + E."));
        shortcuts.model.load({{QStringLiteral("heyKiviChord"), QString()},
                              {QStringLiteral("heyKiviMovedNotice"), QStringLiteral("Super+Alt+E")}});
        QCOMPARE(shortcuts.model.takeMovedNotice(), QString());
    }

    void pasteLastAsksToBindAndKeepsABinderError() {
        Shortcuts shortcuts;
        HotkeySettings &model = shortcuts.model;
        const QString invalid = QStringLiteral("Choose a modifier plus one key, different from your talk shortcuts.");
        model.commitPasteLast(QStringLiteral("V"));
        QCOMPARE(model.pasteLastMessage(), invalid);
        QVERIFY(shortcuts.pasteBound.isEmpty());
        QVERIFY(!shortcuts.stored.contains(QStringLiteral("pasteLastChord")));

        shortcuts.registrationWorks = false;
        shortcuts.registrationError = QStringLiteral("That shortcut is already in use. Choose another.");
        model.commitPasteLast(QStringLiteral("Ctrl+Shift+V"));
        QCOMPARE(model.pasteLastMessage(), shortcuts.registrationError);
        QCOMPARE(model.pasteLastChord(), QString());
        QVERIFY(!shortcuts.stored.contains(QStringLiteral("pasteLastChord")));
        QCOMPARE(shortcuts.pasteBound, QStringList{QStringLiteral("Ctrl+Shift+V")});

        shortcuts.registrationWorks = true;
        shortcuts.registrationError.clear();
        model.commitPasteLast(QStringLiteral("Ctrl+V"));
        QCOMPARE(model.pasteLastChord(), QStringLiteral("Ctrl+V"));
        QCOMPARE(model.pasteLastMessage(), QString());
        QCOMPARE(shortcuts.stored.value(QStringLiteral("pasteLastChord")).toString(), QStringLiteral("Ctrl+V"));

        model.clearPasteLast();
        QCOMPARE(shortcuts.pasteBound.last(), QString());
        QCOMPARE(model.pasteLastChord(), QString());
        QCOMPARE(model.pasteLastMessage(), QString());
        QVERIFY(!shortcuts.stored.contains(QStringLiteral("pasteLastChord")));
    }

    void assessMapTranslatesTheVerdict() {
        Shortcuts shortcuts;
        const QVariantMap lone = shortcuts.model.assess(QStringLiteral("A"));
        QCOMPARE(lone.value(QStringLiteral("risk")).toString(), QStringLiteral("warn"));
        QCOMPARE(lone.value(QStringLiteral("message")).toString(),
                 QStringLiteral("Heads up: a lone key stops typing in other apps. Add a modifier."));
        const QVariantMap ok = shortcuts.model.assess(QStringLiteral("Alt_R"));
        QCOMPARE(ok.value(QStringLiteral("risk")).toString(), QStringLiteral("ok"));
        QCOMPARE(ok.value(QStringLiteral("message")).toString(), QString());
        QCOMPARE(shortcuts.model.compose({QStringLiteral("space"), QStringLiteral("alt"), QStringLiteral("CTRL")}),
                 QStringLiteral("Ctrl+Alt+Space"));
        QCOMPARE(shortcuts.model.tokenForKey(Qt::Key_Control, 37), QStringLiteral("Ctrl_L"));
    }

    void customDefaultsReplaceTheUnboundChords() {
        HotkeySettings model;
        model.setDefaults(chord("Alt_R"), chord("Ctrl+Shift+E"));
        QCOMPARE(model.talkChord(), QStringLiteral("Alt_R"));
        QCOMPARE(model.heyKiviChord(), QStringLiteral("Ctrl+Shift+E"));
        QCOMPARE(model.resetTooltip(), QStringLiteral("Reset to R Alt"));
        model.load({});
        QCOMPARE(model.talkChord(), QStringLiteral("Alt_R"));
    }

    void cancelRowFollowsTheTalkKeyAndTheEscSwitch() {
        Shortcuts shortcuts;
        HotkeySettings &model = shortcuts.model;
        model.load({});
        QCOMPARE(model.doubleTapKeycap(), QStringLiteral("double-tap ctrl + alt + space"));
        QCOMPARE(model.escapeCaption(),
                 QStringLiteral("While you're talking, esc is Kivi's \u2014 the app you're in won't get it."));
        model.setEscapeCancelsTake(false);
        QCOMPARE(model.escapeCaption(),
                 QStringLiteral("Esc goes to the app you're in, as usual. Double-tap your Kivi key to cancel."));
        model.commitTalk(QStringLiteral("Alt_R"));
        QCOMPARE(model.doubleTapKeycap(), QStringLiteral("double-tap r alt"));
    }

    void storedChordsAreDescribedForTheFields() {
        HotkeySettings model;
        QCOMPARE(model.describe(QStringLiteral("Ctrl+Alt+Space")), QStringLiteral("Ctrl + Alt + Space"));
        QCOMPARE(model.describe(QString()), QString());
    }

    void aBinderWithNothingToSayStillRefusesPasteLast() {
        Shortcuts shortcuts;
        shortcuts.registrationWorks = false;
        shortcuts.model.commitPasteLast(QStringLiteral("Ctrl+Shift+V"));
        QCOMPARE(shortcuts.model.pasteLastMessage(), QStringLiteral("Shortcut registration is unavailable."));
        QCOMPARE(shortcuts.model.pasteLastChord(), QString());
    }

    void aListenerMayDeleteThePane_data() {
        QTest::addColumn<int>("action");
        const char *names[] = {"load", "notice", "talk", "reset talk", "hey", "clear hey",
                               "paste", "clear paste", "esc", "reset pane"};
        for (int i = 0; i < 10; ++i)
            QTest::newRow(names[i]) << i;
    }

    void aListenerMayDeleteThePane() {
        QFETCH(int, action);
        const std::function<void(HotkeySettings &)> actions[] = {
            [](HotkeySettings &m) { m.load({{QStringLiteral("heyKiviChord"), QStringLiteral("Ctrl+Alt")}}); },
            [](HotkeySettings &m) { m.takeMovedNotice(); },
            [](HotkeySettings &m) { m.commitTalk(QStringLiteral("Alt_R")); },
            [](HotkeySettings &m) { m.resetTalk(); },
            [](HotkeySettings &m) { m.commitHeyKivi(QStringLiteral("Ctrl+Shift+E")); },
            [](HotkeySettings &m) { m.clearHeyKivi(); },
            [](HotkeySettings &m) { m.commitPasteLast(QStringLiteral("Ctrl+Shift+V")); },
            [](HotkeySettings &m) { m.clearPasteLast(); },
            [](HotkeySettings &m) { m.setEscapeCancelsTake(false); },
            [](HotkeySettings &m) { m.resetPane(); },
        };
        for (int fatal = 1;; ++fatal) {
            auto *model = new HotkeySettings;
            // A talk chord that clashes with the Hey Kivi default, so resetting it repairs too.
            model->load({{QStringLiteral("hotkeyChord"), QStringLiteral("Alt_R")},
                         {QStringLiteral("heyKiviChord"), QStringLiteral("Ctrl+Alt+Space")},
                         {QStringLiteral("heyKiviMovedNotice"), QStringLiteral("Super+Alt+E")}});
            const QPointer<HotkeySettings> alive(model);
            int requests = 0;
            const auto request = [&] {
                if (++requests == fatal)
                    delete model;
            };
            connect(model, &HotkeySettings::storeRequested, this, request);
            connect(model, &HotkeySettings::talkBindingRequested, this, request);
            connect(model, &HotkeySettings::heyKiviBindingRequested, this, request);
            connect(model, &HotkeySettings::pasteLastBindingRequested, this, request);
            actions[action](*model);
            if (alive) {
                delete model;
                QVERIFY(fatal > 1);
                return;
            }
        }
    }
};

QTEST_GUILESS_MAIN(UiHotkeysettingsTests)
#include "ui_hotkeysettings_tests.moc"
