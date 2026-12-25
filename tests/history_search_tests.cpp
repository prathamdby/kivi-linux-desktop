#include "ui/models/historysearch.h"

#include <QtTest>

using namespace kivi::ui;
using namespace Qt::StringLiterals;

namespace {

HistoryTake takeWith(const QString &text, HistoryKind kind = HistoryKind::Dictation) {
    HistoryTake take;
    take.kind = kind;
    take.formattedText = text;
    take.rawText = text;
    return take;
}

} // namespace

class HistorySearchTests : public QObject {
    Q_OBJECT

private slots:
    void emptyQueryMatchesEveryTake() {
        const HistorySearch search(u"   "_s);
        QVERIFY(search.empty());
        QCOMPARE(search.query(), u"   "_s);
        QVERIFY(search.matches(takeWith(u"anything"_s)));
    }

    void queryIsCappedBeforeTheWordsAreSplit() {
        const QString kept(512, u'a');
        const HistorySearch search(kept + u" zebra"_s);
        QCOMPARE(search.query(), kept);
        QVERIFY(search.matches(takeWith(kept)));
        QVERIFY(!search.matches(takeWith(u"zebra"_s)));
    }

    void searchKeepsFourLongestWordsInOrder() {
        const HistorySearch search(u"one two three four five six"_s);
        QVERIFY(search.matches(takeWith(u"one three four five"_s)));
        QVERIFY(!search.matches(takeWith(u"one two three four"_s)));
    }

    void searchFoldsApostrophes() {
        QVERIFY(HistorySearch(u"don\u2019t panic"_s).matches(takeWith(u"don't panic"_s)));
        HistoryTake curly = takeWith(u"don\u2019t"_s);
        QVERIFY(HistorySearch(u"don't"_s).matches(curly));
        curly.formattedText = u"don\u2018t"_s;
        curly.rawText = curly.formattedText;
        QVERIFY(!HistorySearch(u"don't"_s).matches(curly));
    }

    void searchDropsStopWordsUnlessThatLeavesNothing() {
        const HistorySearch search(u"Please show me the quarterly report"_s);
        QVERIFY(search.matches(takeWith(u"Quarterly report for the team"_s)));
        QVERIFY(!search.matches(takeWith(u"Please show me"_s)));
        QVERIFY(HistorySearch(u"the"_s).matches(takeWith(u"the"_s)));
        QVERIFY(HistorySearch(u"x"_s).matches(takeWith(u"x marks"_s)));
        QVERIFY(!HistorySearch(u"x"_s).matches(takeWith(u"yy"_s)));
    }

    void cafeMatchesAccentedCafe() {
        QVERIFY(HistorySearch(u"cafe"_s).matches(takeWith(u"caf\u00e9"_s)));
    }

    void edgeMarksAreTrimmedAndDuplicatesDropped() {
        QVERIFY(HistorySearch(u"\"report\" report,"_s).matches(takeWith(u"report"_s)));
    }

    void heyKiviAskIsSearchedButADictationAskIsNot() {
        HistoryTake ask = takeWith(u"unrelated"_s, HistoryKind::HeyKivi);
        ask.conversationAsk = u"summarize the report"_s;
        QVERIFY(HistorySearch(u"report"_s).matches(ask));
        ask.kind = HistoryKind::Dictation;
        QVERIFY(!HistorySearch(u"report"_s).matches(ask));
    }

    void statusTitleAndEditAskAreSearched() {
        HistoryTake take = takeWith(u"unrelated"_s, HistoryKind::HeyKivi);
        take.conversationStatusText = u"needs a detail"_s;
        QVERIFY(HistorySearch(u"detail"_s).matches(take));
        take.conversationStatusText.reset();
        take.conversationTitle = u"weekly standup"_s;
        QVERIFY(HistorySearch(u"standup"_s).matches(take));
        take.kind = HistoryKind::Edit;
        take.conversationAsk = u"rewrite the agenda"_s;
        QVERIFY(HistorySearch(u"agenda"_s).matches(take));
        take.kind = HistoryKind::Dictation;
        QVERIFY(!HistorySearch(u"agenda"_s).matches(take));
    }

    void rawTextIsSearchedWhenTheFormattedTextIsBlank() {
        HistoryTake take;
        take.rawText = u"only raw words"_s;
        QVERIFY(HistorySearch(u"raw"_s).matches(take));
    }

    void defectQueryItselfIsCapped() {
        QCOMPARE(HistorySearch(QString(600, u'a')).query().size(), 512);
    }
    void defectAnyUnicodeSpaceSplitsWords() {
        QVERIFY(HistorySearch(u"quarterly\u00a0report"_s).matches(takeWith(u"report quarterly"_s)));
    }
};

QTEST_GUILESS_MAIN(HistorySearchTests)
#include "history_search_tests.moc"
