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

        const char32_t points[] = {0x1F468, 0x200D, 0x1F469, 0x200D, 0x1F467, 0x200D, 0x1F466};
        const QString family = QString::fromUcs4(points, 7);
        QCOMPARE(ShortcutRules::clamp(QString(119, QLatin1Char('a')) + family, 120),
                 QString(119, QLatin1Char('a')));
        QCOMPARE(ShortcutRules::clamp(QString(118, QLatin1Char('a')) + family + u"z"_s, 125),
                 QString(118, QLatin1Char('a')) + family);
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

    void warmMarksBothCopies() {
        const QList<ShortcutRules::Range> ranges =
            ShortcutRules::matchRanges(u"Warm warm regards"_s, u"warm"_s);
        QCOMPARE(ranges.size(), 2);
        QCOMPARE(ranges.at(0).start, 0);
        QCOMPARE(ranges.at(0).length, 4);
        QCOMPARE(ranges.at(1).start, 5);
        QCOMPARE(ranges.at(1).length, 4);
    }

    void compatibilityFormsDoNotMatch() {
        const QString ligature = QString(QChar(0xFB01)) + u"le"_s;
        QVERIFY(ShortcutRules::matchRanges(ligature, u"file"_s).isEmpty());
        QVERIFY(ShortcutRules::matchRanges(u"x"_s + QChar(0x00B2), u"2"_s).isEmpty());
    }

    void cafeMatchDoesNotCoverTheNextWord() {
        const QString text = u"Café Warm"_s;
        const QList<ShortcutRules::Range> ranges = ShortcutRules::matchRanges(text, u"cafe"_s);
        QCOMPARE(ranges.size(), 1);
        QCOMPARE(ranges.at(0).start, 0);
        QCOMPARE(text.mid(ranges.at(0).start, ranges.at(0).length), u"Café"_s);
        QVERIFY(!covers(ranges.at(0), text.indexOf(u"Warm"_s), 4));
    }

    void countsFollowTheInterfaceLocale() {
        LocaleGuard guard;
        QLocale::setDefault(QLocale(QLocale::English, QLocale::UnitedStates));
        QCOMPARE(ShortcutRules::matchCount(0).english(), u"0 shortcuts"_s);
        QCOMPARE(ShortcutRules::matchCount(1).english(), u"1 shortcut"_s);
        QCOMPARE(ShortcutRules::matchCount(100000).english(), u"100,000 shortcuts"_s);
        QCOMPARE(ShortcutRules::textCount(QString(15000, u'a')).english(), u"15,000 of 16,000 characters"_s);

        const QLocale german(QLocale::German, QLocale::Germany);
        QLocale::setDefault(german);
        QCOMPARE(ShortcutRules::matchCount(1000).english(), u"1.000 shortcuts"_s);
        QCOMPARE(ShortcutRules::textCount(QString(15999, u'a')).english(), u"15.999 of 16.000 characters"_s);
    }

    void textCountStaysQuietBelowTheThreshold() {
        QVERIFY(ShortcutRules::textCount(QString(ShortcutRules::textCountFrom - 1, u'a')).isEmpty());
        QCOMPARE(ShortcutRules::textCount(QString(ShortcutRules::textLimit, u'a')).english(),
                 u"16,000 characters is the most a shortcut can hold."_s);
    }

    void textCountCountsCharactersNotCodeUnits() {
        LocaleGuard guard;
        QLocale::setDefault(QLocale(QLocale::English, QLocale::UnitedStates));
        QVERIFY(ShortcutRules::textCount(emoji(7500)).isEmpty());
        QCOMPARE(ShortcutRules::textCount(emoji(15000)).english(), u"15,000 of 16,000 characters"_s);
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

        const ShortcutRules::TriggerNote punctuated =
            ShortcutRules::triggerNote({}, u"My Sign off!"_s, existing);
        QCOMPARE(punctuated.kind, ShortcutRules::NoteKind::Duplicate);
        QCOMPARE(punctuated.duplicateId, u"s1"_s);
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

    void searchKeepsPhraseTextOrSpokenForm() {
        const QString trigger = u"My Sign-off"_s;
        const QString replacement = u"Warm regards,\nPranav"_s;
        const auto found = [&](const QString &query) { return ShortcutRules::matches(trigger, replacement, query); };
        QVERIFY(found(u"  "_s));
        QVERIFY(found(u"sign off"_s));
        QVERIFY(found(u"MY SIGN-OFF"_s));
        QVERIFY(found(u" warm regards "_s));
        QVERIFY(found(u"Pranav"_s));
        QVERIFY(!found(u"unrelated"_s));
        QVERIFY(!found(u"!!!"_s));
        QVERIFY(ShortcutRules::matches(u"Café"_s, {}, u"cafe"_s));
        QVERIFY(ShortcutRules::matches(u"my \U0001F389 sign"_s, {}, u"my sign"_s));
        QVERIFY(ShortcutRules::matches(u"\u201CHi\u201D \u2018there\u2019"_s, {}, u"\"hi\" 'there'"_s));
        QVERIFY(!ShortcutRules::matches(u"x\u00B2"_s, {}, u"2"_s));
    }

    void previewDropsBlankLinesAndOuterSpaces() {
        QCOMPARE(ShortcutRules::preview(u"  line one \n\n line two\t"_s), u"line one\nline two"_s);
        QCOMPARE(ShortcutRules::preview(u"a\r\nb\u2028c"_s), u"a\nb\nc"_s);
        QCOMPARE(ShortcutRules::preview(u"\u00A0hello"_s), u"\u00A0hello"_s);
    }

    void excerptKeepsTheTextForANearMatch() {
        const QString text = u"one\ntwo target"_s;
        QCOMPARE(ShortcutRules::excerpt(text, u"target"_s), text);
        QCOMPARE(ShortcutRules::excerpt(text, u"  "_s), text);
        QCOMPARE(ShortcutRules::excerpt(text, u"missing"_s), text);
        const QString crlf = u"one\r\ntarget"_s;
        QCOMPARE(ShortcutRules::excerpt(crlf, u"target"_s), crlf);
    }

    void excerptStartsNearAFarMatch() {
        const QString lines = u"line 0\nline 1\nline 2\nline 3\nthe target"_s;
        QCOMPARE(ShortcutRules::excerpt(lines, u"target"_s), u"\u2026the target"_s);

        const QString wide = u"hello "_s + QString(90, u'a') + u" target word after"_s;
        QCOMPARE(ShortcutRules::excerpt(wide, u"target"_s), u"\u2026target word after"_s);

        const QString ligatures = QString(2, QChar(0xFB01)) + QString(100, u'x') + u" target"_s;
        QCOMPARE(ShortcutRules::excerpt(ligatures, u"target"_s), u"\u2026target"_s);

        const QString surrogate = QString(80, u'a') + emoji(1) + QString(23, u'b') + u"target"_s;
        QCOMPARE(ShortcutRules::excerpt(surrogate, u"target"_s),
                 u"\u2026"_s + emoji(1) + QString(23, u'b') + u"target"_s);
    }

    void rowPreviewCutsAtFourHundred() {
        QCOMPARE(ShortcutRules::rowLimit, 400);
        QCOMPARE(ShortcutRules::rowPreview(QString(500, u'x') + u" target"_s, {}), QString(400, u'x'));
        QCOMPARE(ShortcutRules::rowPreview(emoji(401), {}), emoji(400));
    }

    void shortTitleCutsAtFortyByDefault() {
        const QString title = ShortcutRules::shortTitle(QString(60, u'a'));
        QCOMPARE(title, QString(39, u'a') + u"\u2026"_s);
        QCOMPARE(ShortcutRules::shortTitle(QString(130, u'a'), ShortcutRules::triggerLimit),
                 QString(119, u'a') + u"\u2026"_s);
    }

    void atLimitSentenceOnlyWhenFull() {
        LocaleGuard guard;
        QLocale::setDefault(QLocale(QLocale::English, QLocale::UnitedStates));
        QVERIFY(ShortcutRules::atLimit(499, 500).isEmpty());
        QCOMPARE(ShortcutRules::atLimit(500, 500).english(),
                 u"You have 500 shortcuts, the most Kivi keeps. Delete one to add another."_s);
        QCOMPARE(ShortcutRules::atLimit(1001, 1000).english(),
                 u"You have 1,000 shortcuts, the most Kivi keeps. Delete one to add another."_s);
        QVERIFY(ShortcutRules::atLimit(0, 0).isEmpty());
    }

    void deleteSentencesShortenThePhrase() {
        QCOMPARE(ShortcutRules::deleted(u"my sign-off"_s).english(), u"Deleted \u201Cmy sign-off\u201D"_s);
        QCOMPARE(ShortcutRules::deleted(QString(60, u'x')).english(),
                 u"Deleted \u201C"_s + QString(39, u'x') + u"\u2026\u201D"_s);
        QCOMPARE(ShortcutRules::deleteFailed(u"my sign-off"_s).english(),
                 u"We couldn\u2019t delete \u201Cmy sign-off\u201D. Try again."_s);
    }

    void noMatchSentencesShortenTheQuery() {
        QCOMPARE(ShortcutRules::noMatchTitle(u"warm"_s).english(), u"No shortcuts match \u201Cwarm\u201D"_s);
        QCOMPARE(ShortcutRules::noMatchAdd(u"warm"_s).english(), u"Add \u201Cwarm\u201D"_s);
        QCOMPARE(ShortcutRules::noMatchTitle(QString(60, u'x')).english(),
                 u"No shortcuts match \u201C"_s + QString(47, u'x') + u"\u2026\u201D"_s);
        QCOMPARE(ShortcutRules::noMatchAdd(QString(60, u'x')).english(),
                 u"Add \u201C"_s + QString(31, u'x') + u"\u2026\u201D"_s);
    }

    void saveErrorSaysWhatFailed() {
        LocaleGuard guard;
        QLocale::setDefault(QLocale(QLocale::English, QLocale::UnitedStates));
        using Failure = ShortcutRules::SaveFailure;
        const auto sentence = [](Failure failure, bool isNew) {
            return ShortcutRules::saveError(failure, isNew, 500).english();
        };
        QCOMPARE(sentence(Failure::Duplicate, true),
                 u"You already have a shortcut with this phrase. Try another one."_s);
        QCOMPARE(sentence(Failure::Limit, true),
                 u"You have 500 shortcuts, the most Kivi keeps. Delete one to add this."_s);
        QCOMPARE(sentence(Failure::Gone, false),
                 u"This shortcut was deleted. Copy your text, then add it again."_s);
        QCOMPARE(sentence(Failure::Other, true),
                 u"We couldn\u2019t add this shortcut. It\u2019s still here, so try again."_s);
        QCOMPARE(sentence(Failure::Other, false),
                 u"We couldn\u2019t save your changes. They\u2019re still here, so try again."_s);
    }

    void refusedSaveIsReadFromTheReply() {
        using Failure = ShortcutRules::SaveFailure;
        QCOMPARE(ShortcutRules::saveFailure(409, u"Spoken phrase exists"_s), Failure::Duplicate);
        QCOMPARE(ShortcutRules::saveFailure(409, {}), Failure::Duplicate);
        QCOMPARE(ShortcutRules::saveFailure(409, u"Active shortcut Limit reached"_s), Failure::Limit);
        QCOMPARE(ShortcutRules::saveFailure(500, u"limit"_s), Failure::Other);
        QCOMPARE(ShortcutRules::saveFailure(0, {}), Failure::Other);
    }

    void draftIsDirtyWhenPhraseOrTextChanged() {
        QVERIFY(!ShortcutRules::isDirty(u"  my sign-off "_s, u"Warm"_s, u"my sign-off"_s, u"Warm"_s));
        QVERIFY(ShortcutRules::isDirty(u"cheers"_s, u"Warm"_s, u"my sign-off"_s, u"Warm"_s));
        QVERIFY(ShortcutRules::isDirty(u"my sign-off"_s, u"Warm "_s, u"my sign-off"_s, u"Warm"_s));
    }

    void selectionMovesToTheNeighbourOfADeletedRow() {
        const QStringList visible{u"a"_s, u"b"_s, u"c"_s};
        QCOMPARE(ShortcutRules::selectionAfterDelete(visible, u"a"_s), u"b"_s);
        QCOMPARE(ShortcutRules::selectionAfterDelete(visible, u"b"_s), u"c"_s);
        QCOMPARE(ShortcutRules::selectionAfterDelete(visible, u"c"_s), u"b"_s);
        QCOMPARE(ShortcutRules::selectionAfterDelete({u"a"_s}, u"a"_s), QString());
    }

    void editSavesOnlyWhenDirty() {
        QVERIFY(!ShortcutRules::canSave(u"phrase"_s, u"text"_s, false, false, true, ShortcutRules::NoteKind::None));
        QVERIFY(ShortcutRules::canSave(u"phrase"_s, u"text"_s, false, true, true, ShortcutRules::NoteKind::None));
        QVERIFY(!ShortcutRules::canSave(u"phrase"_s, u"  "_s, true, true, true, ShortcutRules::NoteKind::None));
    }
};

QTEST_GUILESS_MAIN(ShortcutRulesTests)
#include "ui_shortcutrules_tests.moc"
