#include "ui/models/shortcutrules.h"

#include <QLocale>
#include <QtTest>

using namespace Qt::StringLiterals;
using namespace kivi::ui;

namespace {

QString repeated(const QString &element, int count) {
    QString out;
    out.reserve(element.size() * count);
    for (int i = 0; i < count; ++i)
        out.append(element);
    return out;
}

QString emoji(int count) {
    const char32_t face = 0x1F600;
    return repeated(QString::fromUcs4(&face, 1), count);
}

bool covers(const ShortcutRules::Range &range, int start, int length) {
    return range.start < start + length && start < range.start + range.length;
}

struct LocaleGuard {
    QLocale previous = QLocale();
    ~LocaleGuard() { QLocale::setDefault(previous); }
};

} // namespace

class ShortcutRulesTests : public QObject {
    Q_OBJECT

private slots:
    void shortKeepsFortyEmojiUnderFortyEight() {
        const QString forty = emoji(40);
        QVERIFY(forty.size() > 48);
        QCOMPARE(ShortcutRules::shortTitle(forty, 48), forty);
    }

    void shortCutsOnATextElement() {
        const QString fifty = emoji(50);
        QCOMPARE(ShortcutRules::shortTitle(fifty, 48), emoji(47) + u"…"_s);
    }

    void shortCollapsesWhitespace() {
        QCOMPARE(ShortcutRules::shortTitle(u"my   sign-off\nplease"_s), u"my sign-off please"_s);
    }

    void clampCountsScalarsAndKeepsTheElementWhole() {
        const QString letters(ShortcutRules::triggerLimit, QLatin1Char('a'));
        QCOMPARE(ShortcutRules::clamp(letters, ShortcutRules::triggerLimit), letters);
        QCOMPARE(ShortcutRules::clamp(letters + u"b"_s, ShortcutRules::triggerLimit), letters);

        const QString face = emoji(1);
        QCOMPARE(face.size(), 2);
        const QString faces = emoji(ShortcutRules::triggerLimit);
        QCOMPARE(ShortcutRules::clamp(faces, ShortcutRules::triggerLimit), faces);
        QCOMPARE(ShortcutRules::clamp(faces + face, ShortcutRules::triggerLimit), faces);

        const QString mark = u"e\u0301"_s;
        QCOMPARE(ShortcutRules::clamp(mark + u"x"_s, 2), mark);
        QCOMPARE(ShortcutRules::clamp(mark + u"x"_s, 1), QString());
        QCOMPARE(ShortcutRules::clamp(QString(119, QLatin1Char('a')) + mark, ShortcutRules::triggerLimit),
                 QString(119, QLatin1Char('a')));
    }

    void signDoesNotMarkWarm() {
        const QString trigger = u"my sign-off"_s;
        const QString replacement = u"Warm regards"_s;
        QVERIFY(!replacement.contains(u"sign"_s, Qt::CaseInsensitive));

        const int warm = replacement.indexOf(u"Warm"_s);
        for (const ShortcutRules::Range &range : ShortcutRules::matchRanges(replacement, u"sign"_s))
            QVERIFY(!covers(range, warm, 4));

        const QString row = trigger + u" "_s + replacement;
        const int signAt = row.indexOf(u"sign"_s);
        const int warmAt = row.indexOf(u"Warm"_s);
        const QList<ShortcutRules::Range> ranges = ShortcutRules::matchRanges(row, u"sign"_s);
        QCOMPARE(ranges.size(), 1);
        QCOMPARE(ranges.at(0).start, signAt);
        QCOMPARE(ranges.at(0).length, 4);
        QVERIFY(!covers(ranges.at(0), warmAt, 4));
    }

    void signMarksLettersInsideALongerWord() {
        const QList<ShortcutRules::Range> ranges = ShortcutRules::matchRanges(u"assignment"_s, u"sign"_s);
        QCOMPARE(ranges.size(), 1);
        QCOMPARE(ranges.at(0).start, 2);
        QCOMPARE(ranges.at(0).length, 4);
    }

    void cafeMatchDoesNotCoverTheNextWord() {
        const QString text = u"Café Warm"_s;
        const QList<ShortcutRules::Range> ranges = ShortcutRules::matchRanges(text, u"cafe"_s);
        QCOMPARE(ranges.size(), 1);
        QCOMPARE(ranges.at(0).start, 0);
        QCOMPARE(text.mid(ranges.at(0).start, ranges.at(0).length), u"Café"_s);
        QVERIFY(!covers(ranges.at(0), text.indexOf(u"Warm"_s), 4));
    }

    void countUsesInterfaceLocale() {
        LocaleGuard guard;
        QLocale::setDefault(QLocale(QLocale::English, QLocale::UnitedStates));
        QCOMPARE(ShortcutRules::groupedCount(1000), u"1,000"_s);
        QCOMPARE(ShortcutRules::textCount(15000).english(), u"15,000 of 16,000 characters"_s);
        QCOMPARE(ShortcutRules::matchCount(1000).english(), u"1,000 shortcuts"_s);

        const QLocale german(QLocale::German, QLocale::Germany);
        QLocale::setDefault(german);
        QCOMPARE(ShortcutRules::groupedCount(1000), german.toString(1000));
        QVERIFY(ShortcutRules::groupedCount(1000) != u"1,000"_s);
        QCOMPARE(ShortcutRules::textCount(15000).english(),
                 german.toString(15000) + u" of "_s + german.toString(16000) + u" characters"_s);
        QCOMPARE(ShortcutRules::matchCount(1).english(), german.toString(1) + u" shortcut"_s);
        Q_UNUSED(guard)
    }

    void textCountStaysQuietBelowTheThreshold() {
        QVERIFY(ShortcutRules::textCount(ShortcutRules::textCountFrom - 1).isEmpty());
        QCOMPARE(ShortcutRules::textCount(ShortcutRules::textLimit).english(),
                 u"16,000 characters is the most a shortcut can hold."_s);
    }

    void refreshDoesNotTreatOpenTailAsComplete() {
        const bool firstPageHasMore = true;
        QVERIFY(!ShortcutRules::refreshComplete(firstPageHasMore));
        QVERIFY(ShortcutRules::refreshComplete(false));
    }

    void emptyTriggerNoteIsNone() {
        const ShortcutRules::TriggerNote note = ShortcutRules::triggerNote({}, {}, {});
        QCOMPARE(note.kind, ShortcutRules::NoteKind::None);
        QVERIFY(note.message.isEmpty());
        QVERIFY(!ShortcutRules::canSave({}, u"text"_s, true, false, true, note.kind));
    }

    void noLettersBlocksSave() {
        const ShortcutRules::TriggerNote note = ShortcutRules::triggerNote({}, u"!!!"_s, {});
        QCOMPARE(note.kind, ShortcutRules::NoteKind::NoLetters);
        QCOMPARE(note.message.english(), u"Use at least one letter or number."_s);
        QVERIFY(!ShortcutRules::canSave(u"!!!"_s, u"text"_s, true, false, true, note.kind));
    }

    void duplicateNoteBlocksSave() {
        const QList<ShortcutRules::Phrase> existing{{u"s1"_s, u"my sign-off"_s}};
        const ShortcutRules::TriggerNote note =
            ShortcutRules::triggerNote({}, u"My Sign-off"_s, existing);
        QCOMPARE(note.kind, ShortcutRules::NoteKind::Duplicate);
        QCOMPARE(note.duplicateId, u"s1"_s);
        QCOMPARE(note.message.english(), u"You already have “my sign-off”."_s);
        QVERIFY(!ShortcutRules::canSave(u"My Sign-off"_s, u"Warm regards"_s, true, false, true, note.kind));

        const ShortcutRules::TriggerNote same =
            ShortcutRules::triggerNote(u"s1"_s, u"My Sign-off"_s, existing);
        QCOMPARE(same.kind, ShortcutRules::NoteKind::None);
    }

    void oneWordNoteDoesNotBlockSave() {
        const ShortcutRules::TriggerNote one =
            ShortcutRules::triggerNote({}, u"thanks"_s, {});
        QCOMPARE(one.kind, ShortcutRules::NoteKind::OneWord);
        QVERIFY(one.message.english().contains(u"Two or three words are safer."_s));
        QVERIFY(ShortcutRules::canSave(u"thanks"_s, u"text"_s, true, false, true, one.kind));
        QVERIFY(!ShortcutRules::canSave(u"thanks"_s, u"text"_s, true, false, false, one.kind));

        const ShortcutRules::TriggerNote two =
            ShortcutRules::triggerNote({}, u"thank you"_s, {});
        QCOMPARE(two.kind, ShortcutRules::NoteKind::None);
        QVERIFY(ShortcutRules::canSave(u"thank you"_s, u"text"_s, true, true, true, two.kind));
    }

    void editSavesOnlyWhenDirty() {
        QVERIFY(!ShortcutRules::canSave(u"phrase"_s, u"text"_s, false, false, true, ShortcutRules::NoteKind::None));
        QVERIFY(ShortcutRules::canSave(u"phrase"_s, u"text"_s, false, true, true, ShortcutRules::NoteKind::None));
        QVERIFY(!ShortcutRules::canSave(u"phrase"_s, u"  "_s, true, true, true, ShortcutRules::NoteKind::None));
    }
};

QTEST_GUILESS_MAIN(ShortcutRulesTests)
#include "shortcut_rules_tests.moc"
