#include <QDateTime>
#include <QJsonDocument>
#include <QTimeZone>
#include <QTranslator>
#include <QtTest>

#include "ui/models/dictionarycard.h"
#include "ui/models/limitnotice.h"
#include "ui/models/statslides.h"
#include "ui/models/stylescard.h"
#include "ui/models/takestats.h"
#include "ui/models/text.h"
#include "ui/models/voicecard.h"
#include "ui/models/wordladder.h"

using namespace Qt::StringLiterals;
using namespace kivi::ui;

namespace {

const QDateTime kNow(QDate(2026, 3, 20), QTime(12, 0), QTimeZone::systemTimeZone());

QJsonObject json(const char *text) {
    return QJsonDocument::fromJson(text).object();
}

RecentFinished takeAt(const QString &text, const QDateTime &when = kNow, const QString &app = u"Notes"_s) {
    RecentFinished take;
    take.id = text + when.toString(Qt::ISODate);
    take.text = text;
    take.appName = app;
    take.atUtc = when.toUTC();
    return take;
}

RecentFinished editAt(const QString &text, const QDateTime &when = kNow) {
    RecentFinished take = takeAt(text, when);
    take.mode = RecentMode::Edit;
    return take;
}

Conversations heard(const QVector<QDateTime> &turns, const QVector<QDateTime> &editTurns = {}) {
    Conversations conversations;
    conversations.turnsUtc = turns;
    conversations.editTurnsUtc = editTurns;
    return conversations;
}

DayStats dayOf(const QVector<RecentFinished> &takes, const Conversations &conversations = {},
               std::optional<StoredWords> stored = std::nullopt) {
    return TakeStats::day(takes, conversations, kNow, stored);
}

StatSlide slide(const QVector<StatSlide> &slides, const QString &id) {
    for (const StatSlide &item : slides) {
        if (item.id == id)
            return item;
    }
    return {};
}

QStringList idsOf(const QVector<StatSlide> &slides) {
    QStringList ids;
    for (const StatSlide &item : slides)
        ids.append(item.id);
    return ids;
}

DayStats lifetime(qint64 words) {
    DayStats day;
    day.words = 1;
    day.takes = 1;
    day.hasEverTaken = true;
    day.lifetimeWords = words;
    return day;
}

QStringList strings(const QVariantMap &map, const char *key) {
    return map.value(QLatin1String(key)).toStringList();
}

QString value(const QVariantMap &map, const char *key) {
    return map.value(QLatin1String(key)).toString();
}

QVariantMap at(const QVariantMap &map, const char *key, int index) {
    return map.value(QLatin1String(key)).toList().value(index).toMap();
}

int size(const QVariantMap &map, const char *key) {
    return map.value(QLatin1String(key)).toList().size();
}

QVariantMap voiceMap(const VoiceUse &use, const QStringList &keys = {u"Ctrl"_s, u"K"_s}, bool firstDay = false) {
    return voiceCardMap(VoiceCard::copy(use, keys, firstDay));
}

DictionaryWord word(const QString &text, const QString &heardAs, bool learned, int daysAgo) {
    DictionaryWord item;
    item.id = text;
    item.text = text;
    item.heard = heardAs;
    item.learned = learned;
    item.createdAtUtc = kNow.toUTC().addDays(-daysAgo);
    return item;
}

QVariantMap dictionaryMap(const QVector<DictionaryWord> &words, bool firstDay = false) {
    return dictionaryCardMap(DictionaryCard::copy(words, kNow, firstDay));
}

QStringList fixWords(const QVariantMap &card) {
    QStringList words;
    for (const QVariant &fix : card.value(u"fixes"_s).toList())
        words.append(value(fix.toMap(), "word"));
    return words;
}

QJsonObject styles() {
    return json(R"({"personas":[
        {"slug":"work","display_name":"Work Messaging","sort_index":1,"active_card":"standard"},
        {"slug":"mail","display_name":"Email","sort_index":2,"active_card":"standard"},
        {"slug":"dev","display_name":"Developer","sort_index":4,"active_card":"custom"},
        {"slug":"own","display_name":"Poetry","sort_index":6,"active_card":"formal"},
        {"slug":"global","display_name":"Everything","is_global":true,"sort_index":0,"active_card":"standard"}],
      "apps":[
        {"bundle_id":"slack","name":"Slack","persona_slug":"work","placement":"assigned","use_count":2},
        {"bundle_id":"outlook","name":"Outlook","persona_slug":"mail","placement":"assigned","use_count":1},
        {"bundle_id":"code","name":"Code","persona_slug":"dev","placement":"suggested","use_count":0}]})");
}

StyleTakeMark mark(const QString &take, const QString &app, const QString &persona) {
    return {take, app, persona, {}};
}

QVariantMap stylesMap(const QJsonObject &snapshot, const QVector<StyleTakeMark> &marks = {}) {
    return stylesCardMap(StylesCard::copy(snapshot, marks));
}

QStringList titles(const QVariantMap &card, const char *key) {
    QStringList found;
    for (const QVariant &row : card.value(QLatin1String(key)).toList())
        found.append(value(row.toMap(), "title"));
    return found;
}

class Marked : public QTranslator {
public:
    QString translate(const char *, const char *source, const char *, int) const override {
        return u"da:"_s + QString::fromUtf8(source);
    }
    bool isEmpty() const override { return false; }
};

} // namespace

class RecordCardsTests : public QObject {
    Q_OBJECT

private slots:
    void wordsAreSplitAtSpacesTabsAndLineBreaks() {
        QCOMPARE(TakeStats::words(u"one two  three"_s), 3);
        QCOMPARE(TakeStats::words(u"\thello\nworld\r"_s), 2);
        QCOMPARE(TakeStats::words({}), 0);
    }

    void minutesTurnIntoHoursFromSixty() {
        QCOMPARE(TakeStats::minutes(18).first, u"18"_s);
        QCOMPARE(shown(TakeStats::minutes(18).second), u"min"_s);
        QCOMPARE(TakeStats::minutes(90).first, u"1 h 30"_s);
        QCOMPARE(shown(TakeStats::minutes(90).second), u"min"_s);
        QCOMPARE(TakeStats::minutes(120).first, u"2"_s);
        QCOMPARE(shown(TakeStats::minutes(120).second), u"h"_s);
    }

    void aDayCountsTheFinishedTakesOfToday() {
        RecentFinished raw = takeAt({});
        raw.rawText = u"two words"_s;
        RecentFinished unfinished = takeAt(u"not counted"_s);
        unfinished.status = u"rawOnly"_s;
        const QVector<RecentFinished> takes{takeAt(u"hello world"_s), raw, unfinished, takeAt(u"  "_s),
                                            takeAt(u"old words here"_s, kNow.addDays(-2))};

        const DayStats day = dayOf(takes, heard({kNow.toUTC(), kNow.toUTC().addDays(-2)}));

        QCOMPARE(day.words, 4);
        QCOMPARE(day.takes, 3);
        QCOMPARE(day.lifetimeWords, std::optional<qint64>(7));
        QVERIFY(day.hasEverTaken);
    }

    void voiceEditsCountAsTakesButNotAsWords() {
        RecentFinished edit = editAt(u"fixed this up"_s);
        edit.durationSeconds = 30;
        RecentFinished said = takeAt(u"hello"_s);
        said.durationSeconds = 2;

        const DayStats day = dayOf({edit, said});

        QCOMPARE(day.takes, 2);
        QCOMPARE(day.words, 1);
        QCOMPARE(day.lifetimeWords, std::optional<qint64>(1));
        QCOMPARE(day.apps.at(0).words, 1);
        QCOMPARE(day.apps.at(0).takes, 2);
        QCOMPARE(day.seconds, 2.0);
        QVERIFY(day.durationsKnown);
    }

    void appsAreOrderedByWordsThenTakesThenName() {
        const DayStats day = dayOf({takeAt(u"a b c"_s, kNow, u"Zed"_s), takeAt(u"d"_s, kNow, u"slack"_s),
                                    takeAt(u"e f"_s, kNow, u"Slack"_s), takeAt(u"g h i"_s, kNow, u"Alpha"_s),
                                    editAt(u"only an edit"_s)});
        QStringList names;
        for (const DayStats::App &app : day.apps)
            names.append(app.name);
        QCOMPARE(names, QStringList({u"slack"_s, u"Alpha"_s, u"Zed"_s}));
    }

    void theStoredCountReplacesTheOneFromTheTakes() {
        const QVector<RecentFinished> takes{takeAt(u"hello world"_s)};
        QCOMPARE(dayOf(takes, {}, StoredWords{544}).lifetimeWords, std::optional<qint64>(544));
        QVERIFY(!dayOf(takes, {}, StoredWords{}).lifetimeWords.has_value());
    }

    void durationsAreKnownOnlyWhenEveryTakeHasOne() {
        RecentFinished timed = takeAt(u"one"_s);
        timed.durationSeconds = 1;
        QVERIFY(dayOf({timed}).durationsKnown);
        QVERIFY(!dayOf({timed, takeAt(u"two"_s)}).durationsKnown);
        QVERIFY(!dayOf({}).durationsKnown);
    }

    void aConversationAloneMeansKiviWasUsed() {
        Conversations conversations;
        conversations.recent = {RecentConversation{}};
        QVERIFY(dayOf({}, conversations).hasEverTaken);
        QVERIFY(!dayOf({}).hasEverTaken);
    }

    void theFirstDayNamesTheDictationKey() {
        const QVector<StatSlide> slides = StatSlides::slides(dayOf({}), false, u"Right Alt"_s);
        QCOMPARE(idsOf(slides), QStringList({u"today"_s}));
        const QVariantMap map = statSlideMap(slides.at(0));
        QCOMPARE(value(map, "label"), u"Words today"_s);
        QCOMPARE(value(map, "figure"), u"No words yet"_s);
        QCOMPARE(value(map, "caption"), u"Hold Right Alt to dictate"_s);
        QCOMPARE(value(map, "accessibleName"), u"No words yet. Hold Right Alt to dictate"_s);
        QVERIFY(map.value(u"firstDay"_s).toBool());
    }

    void theFirstDayWithoutAKeyNamesNone() {
        const StatSlide today = StatSlides::slides(dayOf({})).at(0);
        QCOMPARE(shown(today.caption), u"today"_s);
        QVERIFY(!today.firstDay);
    }

    void todaySaysHowManyWordsInHowManyTakes() {
        QCOMPARE(shown(StatSlides::slides(dayOf({takeAt(u"hello"_s)})).at(0).caption), u"word today, in 1 take"_s);
        const StatSlide two = StatSlides::slides(dayOf({takeAt(u"hello world"_s), takeAt(u"again"_s)})).at(0);
        QCOMPARE(shown(two.figure), u"3"_s);
        QCOMPARE(shown(two.caption), u"words today, in 2 takes"_s);
        QVERIFY(!two.firstDay);
        const StatSlide quiet = StatSlides::slides(dayOf({takeAt(u"old"_s, kNow.addDays(-2))})).at(0);
        QCOMPARE(shown(quiet.figure), u"No words yet"_s);
        QCOMPARE(shown(quiet.caption), u"today"_s);
    }

    void savedTimeAndTopAppGetTheirOwnSlides() {
        RecentFinished take = takeAt(u"word "_s.repeated(100), kNow, u"Slack"_s);
        take.durationSeconds = 1;
        const QVector<StatSlide> slides = StatSlides::slides(dayOf({take}), true);

        QCOMPARE(idsOf(slides), QStringList({u"today"_s, u"saved"_s, u"topApp"_s, u"allTime"_s}));
        const StatSlide saved = slide(slides, u"saved"_s);
        QCOMPARE(shown(saved.label), u"Saved today"_s);
        QCOMPARE(shown(saved.figure), u"1"_s);
        QCOMPARE(shown(saved.unit), u"min"_s);
        QCOMPARE(shown(saved.caption), u"of typing saved today"_s);
        QCOMPARE(value(statSlideMap(saved), "accessibleName"), u"Saved today: 1 min. of typing saved today"_s);
        const StatSlide top = slide(slides, u"topApp"_s);
        QCOMPARE(shown(top.label), u"Where you talk most"_s);
        QCOMPARE(shown(top.figure), u"Slack"_s);
        QCOMPARE(shown(top.caption), u"is where you talk most: 100 words today"_s);
    }

    void noSlideForSavedTimeOrAnUnnamedApp() {
        const QVector<StatSlide> slides = StatSlides::slides(dayOf({takeAt(u"hello"_s, kNow, {})}), true);
        QCOMPARE(idsOf(slides), QStringList({u"today"_s, u"allTime"_s}));
    }

    void allTimeSaysWhatTheCountCovers() {
        const StatSlide whole = slide(StatSlides::slides(lifetime(544), true), u"allTime"_s);
        QCOMPARE(shown(whole.label), u"Words, all time"_s);
        QCOMPARE(shown(whole.figure), u"544"_s);
        QCOMPARE(shown(whole.caption), u"words since you started.\nAbout 2 Gettysburg Addresses."_s);
        QCOMPARE(shown(slide(StatSlides::slides(lifetime(544), false), u"allTime"_s).caption),
                 u"words on this PC so far"_s);
        QCOMPARE(shown(slide(StatSlides::slides(lifetime(1), true), u"allTime"_s).caption),
                 u"word since you started"_s);
        QCOMPARE(idsOf(StatSlides::slides(lifetime(0), true)), QStringList({u"today"_s}));

        DayStats counting = lifetime(1);
        counting.lifetimeWords.reset();
        const StatSlide pending = slide(StatSlides::slides(counting, true), u"allTime"_s);
        QCOMPARE(shown(pending.figure), u"Counting\u2026"_s);
        QCOMPARE(shown(pending.caption), u"your words since you started"_s);
    }

    void theLadderPicksAFamousRungNearTheCount() {
        QVERIFY(!WordLadder::pick(99).has_value());
        QCOMPARE(WordLadder::pick(100)->big, u"1.2 Preambles of India's Constitution"_s);
        QCOMPARE(WordLadder::pick(544)->id, u"gettysburg"_s);
        QCOMPARE(WordLadder::pick(544)->big, u"2 Gettysburg Addresses"_s);
        QCOMPARE(WordLadder::pick(200000)->big, u"2.6 Harry Potters"_s);
        QCOMPARE(WordLadder::multiple(2.0), u"2"_s);
        QCOMPARE(WordLadder::multiple(9.94), u"9.9"_s);
        QCOMPARE(WordLadder::multiple(9.95), u"10"_s);
        QCOMPARE(WordLadder::multiple(12.4), u"12"_s);
    }

    void theLadderPhraseInTheCaptionIsTranslated() {
        Marked translator;
        QCoreApplication::installTranslator(&translator);
        const QString caption = shown(slide(StatSlides::slides(lifetime(544), true), u"allTime"_s).caption);
        QCoreApplication::removeTranslator(&translator);
        QVERIFY2(caption.contains(u"da:Gettysburg Addresses"_s), qPrintable(caption));
    }

    void voiceUseCountsEditsAndAsks() {
        const QDateTime today = kNow.toUTC();
        Conversations conversations = heard({today, today, today.addDays(-2)}, {today});
        conversations.usedHey = true;
        RecentFinished unfinished = editAt(u"lost"_s);
        unfinished.status = u"audioPending"_s;

        const VoiceUse use =
            VoiceCard::use({editAt(u"fixed"_s), takeAt(u"said"_s), unfinished, editAt(u"old"_s, kNow.addDays(-2))},
                           conversations, kNow);

        QCOMPARE(use.edits, 2);
        QCOMPARE(use.asks, 1);
        QVERIFY(use.usedEdit);
        QVERIFY(use.usedHey);
    }

    void voiceUseRemembersEarlierUseAndNeverGoesBelowZero() {
        const VoiceUse earlier = VoiceCard::use({editAt(u"old"_s, kNow.addDays(-2))}, {}, kNow);
        QCOMPARE(earlier.edits, 0);
        QVERIFY(earlier.usedEdit);
        QVERIFY(!earlier.usedHey);

        Conversations conversations = heard({}, {kNow.toUTC()});
        conversations.usedEdit = true;
        const VoiceUse edits = VoiceCard::use({}, conversations, kNow);
        QCOMPARE(edits.edits, 1);
        QCOMPARE(edits.asks, 0);
        QVERIFY(edits.usedEdit);
    }

    void theVoiceCardInvitesUntilItWasUsed() {
        const QVariantMap card = voiceMap({});
        QCOMPARE(value(card, "label"), u"Voice edit and Hey Kivi. Ask Kivi"_s);
        QCOMPARE(value(card, "headline"), u"Ask Kivi"_s);
        QCOMPARE(value(card, "line"), u"Select text, press Ctrl + K and ask for changes"_s);
        QCOMPARE(strings(card, "asks"),
                 QStringList({u"Make this a short reply in Hindi"_s, u"Turn this into bullets"_s}));
        QCOMPARE(size(card, "counts"), 0);
        QVERIFY(value(card, "askLabel").isEmpty());
        QCOMPARE(value(card, "foot"), u"How it works"_s);
        QCOMPARE(value(card, "howToTab"), u"edit"_s);
        QVERIFY(!card.value(u"everUsed"_s).toBool());
        QCOMPARE(value(voiceMap({}, {}), "line"), u"Turn on the Hey Kivi key in Settings first."_s);
    }

    void theVoiceCardShowsTodaysCountsOnceUsed() {
        const QVariantMap card = voiceMap({1, 2, true, false});
        QCOMPARE(value(card, "label"), u"Voice edit and Hey Kivi. 1 voice edit and 2 Hey Kivi asks today"_s);
        QVERIFY(value(card, "headline").isEmpty());
        QVERIFY(value(card, "line").isEmpty());
        QCOMPARE(value(card, "askLabel"), u"Ask Kivi"_s);
        QCOMPARE(strings(card, "asks").size(), 2);
        QCOMPARE(size(card, "counts"), 2);
        QCOMPARE(value(at(card, "counts", 0), "figure"), u"1"_s);
        QCOMPARE(value(at(card, "counts", 0), "caption"), u"voice edit"_s);
        QCOMPARE(value(at(card, "counts", 0), "tip"), u"Voice edits today"_s);
        QCOMPARE(value(at(card, "counts", 0), "accessibleName"), u"1 voice edit"_s);
        QCOMPARE(value(at(card, "counts", 1), "caption"), u"Hey Kivi asks"_s);
        QCOMPARE(value(at(card, "counts", 1), "tip"), u"Hey Kivi asks today"_s);
        QCOMPARE(value(card, "howToTab"), u"hey"_s);
        QCOMPARE(value(voiceMap({0, 0, true, true}), "howToTab"), u"edit"_s);
    }

    void theVoiceCardInvitesOnTheFirstDay() {
        const QVariantMap card = voiceMap({4, 0, true, false}, {u"Ctrl"_s}, true);
        QVERIFY(!card.value(u"everUsed"_s).toBool());
        QCOMPARE(value(card, "headline"), u"Ask Kivi"_s);
    }

    void theForestGivesActiveWordsWithTheirWrongForms() {
        const QVector<DictionaryWord> words = DictionaryCard::words(json(R"({"trees":[{
            "node":{"id":"w1","canonical_words":"Namma Metro","state":"active","origin":"kivi",
                    "created_at":"2026-03-19T10:00:00"},
            "aliases":[{"heard_form":"nama metro","alias_source":"user","state":"active"},
                       {"heard_form":"namma metro","alias_source":"user","state":"active"},
                       {"heard_form":"Nama Metro","alias_source":"user","state":"active"},
                       {"heard_form":"skip","alias_source":"generated","state":"active"},
                       {"heard_form":"nama meter","alias_source":"user","state":"active"},
                       {"heard_form":"third","alias_source":"user","state":"active"}],
            "children":[
              {"node":{"id":"w1","canonical_words":"Again","state":"active"}},
              {"node":{"id":"off","canonical_words":"Hidden","state":"dormant"}},
              {"node":{"id":"w2","canonical_words":"Rhea","state":"active","created_at":"2026-03-19"}}]}]})"));

        QCOMPARE(words.size(), 2);
        QCOMPARE(words.at(0).text, u"Namma Metro"_s);
        QCOMPARE(words.at(0).heard, u"nama metro, nama meter"_s);
        QVERIFY(words.at(0).learned);
        QCOMPARE(*words.at(0).createdAtUtc, QDateTime(QDate(2026, 3, 19), QTime(10, 0), QTimeZone::UTC));
        QCOMPARE(words.at(1).text, u"Rhea"_s);
        QVERIFY(!words.at(1).learned);
        QVERIFY(!words.at(1).createdAtUtc.has_value());
    }

    void anEmptyDictionaryShowsTwoExamples() {
        const QVariantMap firstDay = dictionaryMap({word(u"Canon"_s, {}, true, 1)}, true);
        QCOMPARE(value(firstDay, "mode"), u"empty"_s);
        QCOMPARE(fixWords(firstDay), QStringList({u"Namma Metro"_s, u"Rhea"_s}));

        const QVariantMap card = dictionaryMap({});
        QCOMPARE(value(card, "mode"), u"empty"_s);
        QCOMPARE(value(card, "label"), u"Dictionary. Your words"_s);
        QCOMPARE(value(card, "headline"), u"Your words"_s);
        QCOMPARE(value(card, "line"), u"Kivi spells names and phrases your way"_s);
        QCOMPARE(value(card, "foot"), u"Add word"_s);
        QVERIFY(card.value(u"adds"_s).toBool());
        QCOMPARE(fixWords(card), QStringList({u"Namma Metro"_s, u"Rhea"_s}));
        QCOMPARE(value(at(card, "fixes", 0), "heard"), u"nama metro"_s);
        QCOMPARE(value(at(card, "fixes", 1), "heard"), u"Riya"_s);
        QVERIFY(value(at(card, "fixes", 0), "tip").isEmpty());
    }

    void threeWordsOrFewerWithNothingNewAreSeeded() {
        const QVector<DictionaryWord> words{word(u"Namma Metro"_s, u"nama metro"_s, false, 19),
                                            word(u"Rhea"_s, u"Riya, Ria"_s, false, 18),
                                            word(u"Canon"_s, {}, false, 30)};
        const QVariantMap card = dictionaryMap(words);
        QCOMPARE(value(card, "mode"), u"seeded"_s);
        QCOMPARE(value(card, "label"), u"Dictionary. 3 words"_s);
        QCOMPARE(value(card, "headline"), u"Your words"_s);
        QCOMPARE(value(card, "line"), u"Names Kivi spells your way"_s);
        QCOMPARE(strings(card, "chips"), QStringList({u"Rhea"_s, u"Namma Metro"_s}));
        QCOMPARE(size(card, "fixes"), 0);
        QCOMPARE(value(card, "foot"), u"Add word"_s);
        QVERIFY(card.value(u"adds"_s).toBool());

        const QVariantMap first = dictionaryMap(words, true);
        QCOMPARE(value(first, "mode"), u"seeded"_s);
        QCOMPARE(value(first, "label"), u"Dictionary. Your words"_s);
    }

    void newlyLearnedWordsAreListedNewestFirst() {
        QVector<DictionaryWord> words{word(u"Older"_s, u"old form"_s, true, 5), word(u"Edge"_s, u"edge"_s, true, 7),
                                      word(u"Newest"_s, u"new form, other"_s, true, 1),
                                      word(u"Outside"_s, u"out"_s, true, 8), word(u"Future"_s, u"later"_s, true, -1),
                                      word(u"Taught"_s, u"taught"_s, false, 1)};
        const QVariantMap card = dictionaryMap(words);

        QCOMPARE(value(card, "mode"), u"new"_s);
        QCOMPARE(value(card, "label"), u"Dictionary. 3 new words"_s);
        QCOMPARE(value(card, "headline"), u"3"_s);
        QCOMPARE(value(card, "unit"), u"new words"_s);
        QCOMPARE(value(card, "line"), u"Learned from your takes"_s);
        QCOMPARE(value(card, "foot"), u"Review"_s);
        QVERIFY(!card.value(u"adds"_s).toBool());
        QCOMPARE(fixWords(card), QStringList({u"Newest"_s, u"Older"_s, u"Edge"_s}));
        QCOMPARE(value(at(card, "fixes", 0), "heard"), u"new form"_s);
        QCOMPARE(value(at(card, "fixes", 0), "tip"), u"Kivi heard \u201Cnew form\u201D and now writes Newest"_s);
        QCOMPARE(value(at(card, "fixes", 0), "accessibleName"), u"Kivi heard new form and writes Newest"_s);

        const QVariantMap one = dictionaryMap({word(u"Rhea"_s, u"Riya"_s, true, 1)});
        QCOMPARE(value(one, "unit"), u"new word"_s);
        QCOMPARE(value(one, "label"), u"Dictionary. 1 new word"_s);
    }

    void otherwiseTheLatestThreeWordsAreListed() {
        const QVector<DictionaryWord> words{word(u"One"_s, u"1"_s, false, 40), word(u"Two"_s, {}, false, 30),
                                            word(u"Three"_s, u"3"_s, false, 10), word(u"Four"_s, u"4"_s, false, 20)};
        const QVariantMap card = dictionaryMap(words);

        QCOMPARE(value(card, "mode"), u"recent"_s);
        QCOMPARE(value(card, "label"), u"Dictionary. 4 words"_s);
        QCOMPARE(value(card, "headline"), u"4"_s);
        QCOMPARE(value(card, "unit"), u"words"_s);
        QCOMPARE(value(card, "line"), u"Recently added"_s);
        QVERIFY(value(card, "foot").isEmpty());
        QCOMPARE(fixWords(card), QStringList({u"Three"_s, u"Four"_s, u"Two"_s}));
        QCOMPARE(value(at(card, "fixes", 2), "accessibleName"), u"Two"_s);
        QCOMPARE(value(at(card, "fixes", 2), "tip"), u"Kivi learned Two from your takes"_s);
    }

    void undatedWordsAreListedAsTheyCame() {
        QVector<DictionaryWord> words;
        for (const QString &text : {u"A"_s, u"B"_s, u"C"_s, u"D"_s}) {
            DictionaryWord item = word(text, {}, true, 1);
            item.createdAtUtc.reset();
            words.append(item);
        }
        QCOMPARE(fixWords(dictionaryMap(words)), QStringList({u"A"_s, u"B"_s, u"C"_s}));
    }

    void stylesShowExamplesUntilThereIsSomethingToList() {
        for (const QVariantMap &card : {stylesMap({}), stylesMap(json(R"({"apps":[]})"))}) {
            QCOMPARE(value(card, "label"), u"Styles. Sound like you"_s);
            QCOMPARE(value(card, "headline"), u"Sound like you"_s);
            QCOMPARE(value(card, "line"), u"Same words, the right tone for each app"_s);
            QCOMPARE(value(card, "foot"), u"Choose styles"_s);
            QCOMPARE(size(card, "legend"), 0);
            QCOMPARE(size(card, "examples"), 2);
            QCOMPARE(value(at(card, "examples", 0), "appId"), u"slack"_s);
            QCOMPARE(value(at(card, "examples", 0), "app"), u"Slack"_s);
            QCOMPARE(value(at(card, "examples", 0), "text"), u"running 5 min late"_s);
            QCOMPARE(value(at(card, "examples", 0), "accessibleName"), u"Slack: running 5 min late"_s);
            QCOMPARE(value(at(card, "examples", 1), "app"), u"Outlook"_s);
            QCOMPARE(value(at(card, "examples", 1), "text"), u"Hi Ravi, running five minutes late."_s);
        }
        QVERIFY(!stylesMap({}).value(u"loaded"_s).toBool());
        QVERIFY(!stylesMap({}, {mark(u"t"_s, u"slack"_s, u"work"_s)}).value(u"spokeToday"_s).toBool());
    }

    void stylesListEachAppsToneBeforeAnythingIsSaid() {
        const QVariantMap card = stylesMap(styles());

        QVERIFY(card.value(u"loaded"_s).toBool());
        QVERIFY(!card.value(u"spokeToday"_s).toBool());
        QCOMPARE(value(card, "headline"), u"Sound like you"_s);
        QCOMPARE(value(card, "line"), u"Clear in Slack, professional in Outlook"_s);
        QCOMPARE(value(card, "foot"), u"Choose styles"_s);
        QCOMPARE(titles(card, "legend"), QStringList({u"Clear"_s, u"Professional"_s}));
        QCOMPARE(size(card, "bar"), 0);
        QCOMPARE(size(card, "examples"), 0);
        QVERIFY(!at(card, "legend", 0).contains(u"percent"_s));
        QCOMPARE(value(at(card, "legend", 0), "accessibleName"), u"Clear"_s);
        QCOMPARE(at(card, "legend", 0).value(u"slot"_s).toInt(), 0);
        QCOMPARE(value(at(at(card, "legend", 0), "apps", 0), "id"), u"slack"_s);
        QCOMPARE(value(at(at(card, "legend", 0), "apps", 0), "name"), u"Slack"_s);
    }

    void theSoundLineSkipsAStyleWithoutAnApp() {
        const QJsonObject snapshot = json(R"({"personas":[
            {"slug":"work","display_name":"Work Messaging"},{"slug":"mail","display_name":"Email"}],
          "apps":[{"bundle_id":"","persona_slug":"work","placement":"assigned","use_count":1},
                  {"bundle_id":"outlook","name":"Outlook","persona_slug":"mail","placement":"assigned"}]})");
        QCOMPARE(value(stylesMap(snapshot), "line"), u"professional in Outlook"_s);
    }

    void stylesSharesTodaysTakes() {
        const QVariantMap card = stylesMap(styles(), {mark(u"1"_s, u"code"_s, u"dev"_s),
                                                      mark(u"2"_s, u"slack"_s, u"work"_s),
                                                      mark(u"3"_s, u"outlook"_s, u"mail"_s)});

        QVERIFY(card.value(u"spokeToday"_s).toBool());
        QCOMPARE(value(card, "label"), u"Styles. 3 styles today"_s);
        QCOMPARE(value(card, "headline"), u"3"_s);
        QCOMPARE(value(card, "unit"), u"styles today"_s);
        QCOMPARE(value(card, "line"), u"Kivi matched each app\u2019s tone"_s);
        QVERIFY(value(card, "foot").isEmpty());
        QCOMPARE(titles(card, "legend"), QStringList({u"Work messaging"_s, u"Email"_s, u"Developer"_s}));
        QCOMPARE(at(card, "legend", 0).value(u"percent"_s).toInt(), 34);
        QCOMPARE(at(card, "legend", 1).value(u"percent"_s).toInt(), 33);
        QCOMPARE(at(card, "legend", 2).value(u"percent"_s).toInt(), 33);
        QCOMPARE(value(at(card, "legend", 0), "percentLabel"), u"34%"_s);
        QCOMPARE(value(at(card, "legend", 0), "accessibleName"), u"Work messaging, 34%"_s);
        QCOMPARE(value(at(card, "bar", 0), "tip"), u"Work messaging: 1 take"_s);
        QCOMPARE(value(card, "barName"), u"Work messaging 34%, Email 33%, Developer 33%"_s);

        const QVariantMap one = stylesMap(styles(), {mark(u"1"_s, u"outlook"_s, u"mail"_s)});
        QCOMPARE(value(one, "unit"), u"style today"_s);
        QCOMPARE(value(one, "label"), u"Styles. 1 style today"_s);
    }

    void unknownAndEverywhereStylesKeepTheirNames() {
        const QVariantMap card = stylesMap(
            styles(),
            {mark(u"1"_s, u"a"_s, u"own"_s), mark(u"2"_s, u"b"_s, u"default"_s), mark(u"3"_s, u"b"_s, u"gone"_s)});
        QCOMPARE(titles(card, "legend"), QStringList({u"Other apps"_s, u"Poetry"_s}));
        QCOMPARE(at(card, "legend", 0).value(u"percent"_s).toInt(), 67);
        QCOMPARE(at(card, "legend", 1).value(u"slot"_s).toInt(), 11);
    }

    void aDefaultPersonaIsTheOneForEveryOtherApp() {
        const QJsonObject snapshot = json(R"({"personas":[{"slug":"default","display_name":"Work Messaging"}]})");
        QCOMPARE(titles(stylesMap(snapshot, {mark(u"1"_s, u"a"_s, u"default"_s)}), "legend"),
                 QStringList({u"Other apps"_s}));
    }

    void theLegendIsCutButTheBarShowsEveryStyle() {
        QJsonArray personas;
        QVector<StyleTakeMark> marks;
        for (int i = 0; i < 6; ++i) {
            const QString slug = u"p%1"_s.arg(i);
            personas.append(QJsonObject{{u"slug"_s, slug}, {u"display_name"_s, slug}, {u"sort_index"_s, i}});
            for (int app = 0; app < 5; ++app)
                marks.append(mark(u"t"_s, u"app%1"_s.arg(app), slug));
        }
        const QVariantMap card = stylesMap({{u"personas"_s, personas}}, marks);

        QCOMPARE(size(card, "bar"), 6);
        QCOMPARE(size(card, "legend"), 5);
        QCOMPARE(size(at(card, "legend", 0), "apps"), 4);
        QCOMPARE(value(card, "unit"), u"styles today"_s);
        QCOMPARE(value(card, "headline"), u"6"_s);
        QVector<int> percents;
        for (const StylesCardRow &row : StylesCard::copy({{u"personas"_s, personas}}, marks).rows)
            percents.append(row.percent);
        QCOMPARE(percents, QVector<int>({17, 17, 17, 17, 16, 16}));
        QCOMPARE(size(card, "examples"), 0);
    }

    void stylesOfOneColourAreListedByName() {
        const QJsonObject snapshot = json(R"({"apps":[
            {"bundle_id":"a","placement":"assigned","use_count":9,"override":{"card":"custom"}},
            {"bundle_id":"b","placement":"assigned","use_count":1}]})");
        QCOMPARE(titles(stylesMap(snapshot), "legend"), QStringList({u"Balanced"_s, u"Minimal"_s}));
    }

    void onlyTodaysTakesKeepTheirStyle() {
        RecentFinished now = takeAt(u"now"_s);
        now.id = u"now"_s;
        RecentFinished old = takeAt(u"old"_s, kNow.addDays(-1));
        old.id = u"old"_s;
        const QVector<StyleTakeMark> marks = StylesCard::today(
            {mark(u"now"_s, u"a"_s, u"work"_s), mark(u"old"_s, u"a"_s, u"work"_s), mark(u"gone"_s, u"a"_s, u"work"_s)},
            {now, old}, kNow);
        QCOMPARE(marks.size(), 1);
        QCOMPARE(marks.at(0).takeId, u"now"_s);
    }

    void theStyleLinesAreTranslated() {
        Marked translator;
        QCoreApplication::installTranslator(&translator);
        const QString line = value(stylesMap(styles()), "line");
        QCoreApplication::removeTranslator(&translator);
        QCOMPARE(line, u"da:da:Clear in Slack, da:da:professional in Outlook"_s);
    }

    void theLimitCalloutSaysWhichLimitWasReached() {
        const QString week = u"You\u2019ve used this week\u2019s words. They reset on Monday."_s;
        const QString month = u"You\u2019ve used this month\u2019s words. They renew next month."_s;
        UsageLeft usage;
        usage.allowed = false;
        QVERIFY(LimitNotice::limit(usage).isEmpty());
        usage.loaded = true;
        usage.allowed = true;
        QVERIFY(LimitNotice::limit(usage).isEmpty());
        usage.hasWeeklyRemaining = true;
        usage.weeklyRemaining = 12;
        usage.hasWordsRemaining = true;
        usage.wordsRemaining = 4;
        QVERIFY(LimitNotice::limit(usage).isEmpty());

        usage.allowed = false;
        QCOMPARE(shown(LimitNotice::limit(usage)),
                 u"Kivi can\u2019t take new words right now. Settings \u25B8 Plan says why."_s);
        usage.reason = u"weekly_word_limit_exceeded"_s;
        QCOMPARE(shown(LimitNotice::limit(usage)), week);
        usage.reason = u"monthly_word_limit_exceeded"_s;
        QCOMPARE(shown(LimitNotice::limit(usage)), month);
        usage.reason = u"monthly_audio_limit_exceeded"_s;
        usage.weeklyRemaining = 0;
        QCOMPARE(shown(LimitNotice::limit(usage)),
                 u"You\u2019ve used this month\u2019s talking time. It renews next month."_s);
        usage.reason = u"org_disabled"_s;
        QCOMPARE(shown(LimitNotice::limit(usage)),
                 u"Your workspace is turned off. Ask its admin to turn it back on."_s);

        usage.allowed = true;
        usage.reason.clear();
        QCOMPARE(shown(LimitNotice::limit(usage)), week);
        usage.weeklyRemaining = -1;
        QCOMPARE(shown(LimitNotice::limit(usage)), week);
        usage.weeklyRemaining = 3;
        usage.wordsRemaining = 0;
        QCOMPARE(shown(LimitNotice::limit(usage)), month);
    }
};

QTEST_GUILESS_MAIN(RecordCardsTests)
#include "ui_record_cards_tests.moc"
