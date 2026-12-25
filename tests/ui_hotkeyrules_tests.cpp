// Chords, and whether one is allowed.

#include "core/hotkey_chords.h"
#include "ui/models/hotkeyrules.h"
#include "ui/models/text.h"

#include <QtTest>

using kivi::core::HotkeyChord;
using kivi::ui::HotkeyRisk;
using kivi::ui::HotkeyRules;

namespace {

HotkeyChord chord(const QString &storage) {
    return kivi::core::parseHotkeyChord(storage).value_or(HotkeyChord{});
}

QString english(const Message &message) {
    return message.english();
}

} // namespace

class UiHotkeyrulesTests : public QObject {
    Q_OBJECT

private slots:
    void chordsParseSortAndLabel() {
        QCOMPARE(chord("space+alt+CTRL").storage(), QStringLiteral("Ctrl+Alt+Space"));
        QCOMPARE(english(HotkeyRules::describe(chord("Ctrl+Alt+Space"))), QStringLiteral("Ctrl + Alt + Space"));
        QCOMPARE(english(HotkeyRules::describe(chord("Alt_R"))), QStringLiteral("R Alt"));
        QCOMPARE(english(HotkeyRules::describe(chord("e+super+alt"))), QStringLiteral("Super + Alt + E"));
        QVERIFY(!kivi::core::parseHotkeyChord(QString()));
        QVERIFY(!kivi::core::parseHotkeyChord(QStringLiteral("Ctrl+Nope")));
        QCOMPARE(kivi::core::defaultTalkChord().storage(), QStringLiteral("Ctrl+Alt+Space"));
        QCOMPARE(kivi::core::defaultHeyKiviChord().storage(), QStringLiteral("Super+Alt+E"));
        QCOMPARE(chord("Ctrl+Alt+Space"), kivi::core::defaultTalkChord());
        QVERIFY(chord("Ctrl+Alt+Space") != chord("Alt_R"));
    }

    void keyPressBecomesAToken() {
        QCOMPARE(kivi::core::hotkeyTokenForKey(Qt::Key_Control, 37), QStringLiteral("Ctrl_L"));
        QCOMPARE(kivi::core::hotkeyTokenForKey(Qt::Key_Control, 105), QStringLiteral("Ctrl_R"));
        QCOMPARE(kivi::core::hotkeyTokenForKey(Qt::Key_AltGr, 108), QStringLiteral("Alt_R"));
        QCOMPARE(kivi::core::hotkeyTokenForKey(Qt::Key_Exclam, 10), QStringLiteral("1"));
        QCOMPARE(kivi::core::hotkeyTokenForKey(Qt::Key_unknown, 0), QString());
        const QString token = kivi::core::hotkeyTokenForKey(Qt::Key_Space, 65);
        QCOMPARE(kivi::core::parseHotkeyChord(token)->storage(), token);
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
        QCOMPARE(english(HotkeyRules::refusal(chord(talk), chord(hey), editingHey)), expected);
    }

    void overlapWarnsWhenHeyStartsWithTalk() {
        QCOMPARE(english(HotkeyRules::overlap(chord("Alt_R"), chord("Alt_R+Space"))),
                 QStringLiteral("Heads up: Hey Kivi starts with your Kivi key. Press Space within half a second "
                                "to switch to Hey Kivi; later, Kivi keeps dictating."));
        QVERIFY(HotkeyRules::overlap(chord("Alt_R+Space"), chord("Alt_R")).isEmpty());
    }

    void onlyALoneKeyIsWarnedAbout() {
        const kivi::ui::HotkeyVerdict lone = HotkeyRules::assess(chord("A"));
        QCOMPARE(lone.risk, HotkeyRisk::Warn);
        QCOMPARE(english(lone.message),
                 QStringLiteral("Heads up: a lone key stops typing in other apps. Add a modifier."));
        for (const char *storage : {"A+B", "F12", "PrintScreen"})
            QCOMPARE(HotkeyRules::assess(chord(QString::fromLatin1(storage))).risk, HotkeyRisk::Warn);
        for (const char *storage : {"Alt_R", "Ctrl+Alt+Space", "Super+Alt+E"})
            QCOMPARE(HotkeyRules::assess(chord(QString::fromLatin1(storage))).risk, HotkeyRisk::Ok);
    }

    void uncertainDesktopClashesAreNotReported() {
        for (const char *storage : {"Super+L", "Ctrl+Alt+Delete", "Ctrl+Alt+Backspace", "Alt+Tab", "Ctrl+C",
                                    "Ctrl+Shift", "Super+E"}) {
            const auto verdict = HotkeyRules::assess(chord(QString::fromLatin1(storage)));
            QCOMPARE(verdict.risk, HotkeyRisk::Ok);
            QVERIFY(verdict.message.isEmpty());
        }
    }

    void heyFallbackTriesKeysInOrder_data() {
        QTest::addColumn<QString>("talk");
        QTest::addColumn<QString>("expected");
        QTest::newRow("default is free") << "Ctrl+Alt+Space" << "Super+Alt+E";
        QTest::newRow("left ctrl first") << "Super+Alt+E" << "Ctrl_L+Super+Alt+E";
        QTest::newRow("no fourth family") << "Ctrl_L+Super+Alt+E" << "Ctrl_L+Ctrl_R+Super+Alt+E";
        QTest::newRow("unsided covers both sides") << "Ctrl+Super+Alt+E" << "Ctrl+Super+Alt+Backspace+E";
        QTest::newRow("other keys in code order") << "Ctrl+Super+Alt+Backspace+E"
                                                  << "Ctrl+Super+Alt+Backspace+E+Tab";
        QTest::newRow("all four already") << "Ctrl_L+Super+Alt+Shift+E" << "Ctrl_L+Ctrl_R+Super+Alt+Shift+E";
        QTest::newRow("sided talk") << "Ctrl_L+Super_L+Alt_L+E" << "Ctrl_L+Ctrl_R+Super_L+Alt_L+E";
    }

    void heyFallbackTriesKeysInOrder() {
        QFETCH(QString, talk);
        QFETCH(QString, expected);
        QCOMPARE(HotkeyRules::heyFallback(chord(talk), kivi::core::defaultHeyKiviChord()).storage(), expected);
    }

    void punctuationKeepsItsUnshiftedToken_data() {
        QTest::addColumn<int>("key");
        QTest::addColumn<int>("scanCode");
        QTest::addColumn<QString>("expected");
        QTest::newRow("minus") << int(Qt::Key_Underscore) << 20 << "Minus";
        QTest::newRow("equal") << int(Qt::Key_Plus) << 21 << "Equal";
        QTest::newRow("bracket left") << int(Qt::Key_BraceLeft) << 34 << "BracketLeft";
        QTest::newRow("bracket right") << int(Qt::Key_BraceRight) << 35 << "BracketRight";
        QTest::newRow("semicolon") << int(Qt::Key_Colon) << 47 << "Semicolon";
        QTest::newRow("quote") << int(Qt::Key_QuoteDbl) << 48 << "Quote";
        QTest::newRow("backquote") << int(Qt::Key_AsciiTilde) << 49 << "Backquote";
        QTest::newRow("backslash") << int(Qt::Key_Bar) << 51 << "Backslash";
        QTest::newRow("comma") << int(Qt::Key_Less) << 59 << "Comma";
        QTest::newRow("period") << int(Qt::Key_Greater) << 60 << "Period";
        QTest::newRow("slash") << int(Qt::Key_Question) << 61 << "Slash";
        QTest::newRow("keypad plus stays") << int(Qt::Key_Plus) << 86 << "Plus";
        QTest::newRow("danish minus stays") << int(Qt::Key_Minus) << 61 << "Minus";
        QTest::newRow("danish plus stays") << int(Qt::Key_Plus) << 20 << "Plus";
    }

    void punctuationKeepsItsUnshiftedToken() {
        QFETCH(int, key);
        QFETCH(int, scanCode);
        QFETCH(QString, expected);
        QCOMPARE(kivi::core::hotkeyTokenForKey(key, quint32(scanCode)), expected);
    }

    void pasteLastNeedsAModifierAndOneOtherKey() {
        const HotkeyChord talk = kivi::core::defaultTalkChord();
        const HotkeyChord hey = kivi::core::defaultHeyKiviChord();
        QVERIFY(HotkeyRules::pasteLastOk(chord("Ctrl+Shift+V"), talk, hey));
        QVERIFY(!HotkeyRules::pasteLastOk(chord("V"), talk, hey));
        QVERIFY(!HotkeyRules::pasteLastOk(chord("Ctrl+Shift"), talk, hey));
        QVERIFY(!HotkeyRules::pasteLastOk(chord("Ctrl+F12"), talk, hey));
        QVERIFY(!HotkeyRules::pasteLastOk(chord("Ctrl+Alt+Space"), talk, hey));
        QVERIFY(!HotkeyRules::pasteLastOk(chord("Super+Alt+E"), talk, hey));
    }

    void clashingHeyKeyIsRepaired() {
        const HotkeyChord talk = chord("Ctrl+Alt+Space");
        const HotkeyRules::HeyBinding repaired = HotkeyRules::loadHey(QStringLiteral("Ctrl+Alt"), talk,
                                                                      kivi::core::defaultHeyKiviChord());
        QVERIFY(repaired.repaired);
        QCOMPARE(repaired.chord->storage(), QStringLiteral("Super+Alt+E"));
        QVERIFY(!repaired.stored);
        QCOMPARE(english(kivi::ui::heyMovedNotice(*repaired.chord)),
                 QStringLiteral("Your Hey Kivi key clashed with your Kivi key, so Kivi changed it to "
                                "Super + Alt + E."));
        QVERIFY(!HotkeyRules::loadHey(QStringLiteral(""), talk, kivi::core::defaultHeyKiviChord()).chord);
        QVERIFY(!HotkeyRules::loadHey(std::nullopt, talk, kivi::core::defaultHeyKiviChord()).repaired);

        const HotkeyRules::HeyBinding fallback =
            HotkeyRules::loadHey(std::nullopt, chord("Super+Alt+E"), kivi::core::defaultHeyKiviChord());
        QCOMPARE(fallback.chord->storage(), QStringLiteral("Ctrl_L+Super+Alt+E"));
        QCOMPARE(fallback.stored, std::optional<QString>(QStringLiteral("Ctrl_L+Super+Alt+E")));
        QCOMPARE(english(kivi::ui::heyMovedNotice(*fallback.chord)),
                 QStringLiteral("Your Hey Kivi key clashed with your Kivi key, so Kivi changed it to "
                                "L Ctrl + Super + Alt + E."));
    }

    void shownFillsTheCatalogText() {
        const Message message{QT_TRANSLATE_NOOP("Kivi", "Reset to %1"), {QStringLiteral("R Alt")}, {}};
        QCOMPARE(kivi::ui::shown(message), QStringLiteral("Reset to R Alt"));
        QCOMPARE(kivi::ui::shown(Message::text(QStringLiteral("R Alt"))), QStringLiteral("R Alt"));
    }
};

QTEST_GUILESS_MAIN(UiHotkeyrulesTests)
#include "ui_hotkeyrules_tests.moc"
