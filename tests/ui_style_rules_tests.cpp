#include <QCoreApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QtTest>

#include "ui/models/rulemarks.h"
#include "ui/models/stylefailure.h"
#include "ui/models/stylerulerows.h"
#include "ui/models/styleruleeditor.h"
#include "ui/models/stylesuggestions.h"
#include "ui/models/stylevoices.h"
#include "ui/models/text.h"
#include "ui/translator.h"

#include "support/files.h"

using namespace Qt::StringLiterals;
using namespace kivi::ui;
using namespace support;

namespace {

QStringList idsOf(const QVector<StyleSuggestion> &cards) {
    QStringList ids;
    for (const StyleSuggestion &card : cards)
        ids.append(card.id);
    return ids;
}

QStringList column(const QVariantList &rows, const QString &key) {
    QStringList values;
    for (const QVariant &row : rows)
        values.append(row.toMap().value(key).toString());
    return values;
}

QStringList marked(const QString &text, const QVariant &ranges) {
    QStringList words;
    for (const QVariant &value : ranges.toList()) {
        const QVariantMap range = value.toMap();
        words.append(text.mid(range.value(u"start"_s).toInt(), range.value(u"length"_s).toInt()));
    }
    return words;
}

QVariantMap cardRow(const QString &id) {
    const QVariantList rows = styleSuggestionRows(StyleSuggestions::all(), {});
    for (const QVariant &row : rows) {
        if (row.toMap().value(u"id"_s).toString() == id)
            return row.toMap();
    }
    return {};
}

QString ranged(const QVector<RuleRange> &ranges, const QString &text) {
    QStringList words;
    for (const RuleRange &range : ranges)
        words.append(text.mid(range.start, range.length));
    return words.join(u'|');
}

QString unsafeBody(const QString &part) {
    return uR"({"error":"rule_unsafe","unsafe_parts":[{"text":"%1"}]})"_s.arg(part);
}

} // namespace

class UiStyleRulesTests : public QObject {
    Q_OBJECT

private slots:
    void voicesFoldLegacyNames() {
        QCOMPARE(StyleVoices::fromName(u"Personal Messaging"_s), StyleVoice::Personal);
        QCOMPARE(StyleVoices::fromName(u"messaging"_s), StyleVoice::Work);
        QCOMPARE(StyleVoices::fromName(u"Sales & Support"_s), StyleVoice::Work);
        QCOMPARE(StyleVoices::fromName(u"mail"_s), StyleVoice::Email);
        QCOMPARE(StyleVoices::fromName(u"Developer"_s), StyleVoice::Developer);
        QCOMPARE(StyleVoices::fromName(u"Writing"_s), StyleVoice::Other);
        QCOMPARE(StyleVoices::fromName(u"productivity"_s), StyleVoice::Other);
        QCOMPARE(StyleVoices::copy(StyleVoice::Work).title.english(), u"Work messaging"_s);
        QCOMPARE(StyleVoices::all().size(), 5);
        QVERIFY(!StyleVoices::copy(StyleVoice::Personal).document);
        QVERIFY(StyleVoices::copy(StyleVoice::Email).document);
    }

    void aPersonasVoiceComesFromItsDisplayName() {
        const auto voice = [](const char *json) {
            return StyleVoices::ofPersona(QJsonDocument::fromJson(json).object());
        };
        QCOMPARE(voice(R"({"slug":"developer","display_name":"Developer"})"), StyleVoice::Developer);
        QCOMPARE(voice(R"({"slug":"developer","display_name":""})"), StyleVoice::Other);
        QCOMPARE(voice(R"({"slug":"developer","display_name":"Developer","is_global":true})"), StyleVoice::Other);
        QCOMPARE(voice(R"({"slug":"global","display_name":"Developer"})"), StyleVoice::Other);
        QCOMPARE(voice(R"({"slug":"default","display_name":"Developer"})"), StyleVoice::Other);
        QCOMPARE(voice(R"({"slug":"global","display_name":"Developer","is_global":false})"), StyleVoice::Developer);
    }

    void voiceCardsCarryTheTonesAndTheExample() {
        const QVariantMap card = styleVoiceMap(StyleVoices::copy(StyleVoice::Personal),
                                               StyleVoices::tones(StyleVoice::Personal));
        QCOMPARE(card.value(u"voice"_s).toString(), u"personal"_s);
        QCOMPARE(card.value(u"exampleApp"_s).toString(), u"WhatsApp"_s);
        const QVariantList tones = card.value(u"tones"_s).toList();
        QCOMPARE(column(tones, u"card"_s), QStringList({u"custom"_s, u"standard"_s, u"formal"_s}));
        QCOMPARE(tones.at(0).toMap().value(u"name"_s).toString(), u"Casual"_s);
        QVERIFY(tones.at(0).toMap().value(u"example"_s).toString().startsWith(u"hey ngl"_s));
        QVERIFY(tones.at(0).toMap().value(u"writes"_s).toString().startsWith(u"Kivi writes, Casual:"_s));
    }

    void eachPlaceOffersItsOwnSuggestions() {
        const auto ids = [](const QString &scope, StyleVoice voice) {
            return idsOf(suggestionsForPlace(scope, voice));
        };
        QCOMPARE(ids(u"everywhere"_s, StyleVoice::Other),
                 QStringList({u"card_31"_s, u"card_30"_s, u"card_02"_s, u"card_01"_s}));
        QCOMPARE(ids(u"persona"_s, StyleVoice::Developer),
                 QStringList({u"card_06"_s, u"card_08"_s, u"card_07"_s, u"card_11"_s}));
        QCOMPARE(ids(u"persona"_s, StyleVoice::Work), QStringList({u"card_13"_s, u"card_12"_s, u"card_17"_s}));
        QCOMPARE(ids(u"persona"_s, StyleVoice::Personal), QStringList({u"card_20"_s, u"card_18"_s, u"card_22"_s}));
        QCOMPARE(ids(u"persona"_s, StyleVoice::Email), QStringList({u"card_23"_s, u"card_25"_s, u"card_27"_s}));
        QVERIFY(ids(u"persona"_s, StyleVoice::Other).isEmpty());
        QVERIFY(ids(u"app"_s, StyleVoice::Developer).isEmpty());
        QCOMPARE(StyleSuggestions::all().size(), 17);
    }

    void aRuleCameFromOneCard() {
        const QVector<StyleSuggestion> all = StyleSuggestions::all();
        const QString dashes = all.at(2).text.english();
        QCOMPARE(StyleSuggestions::source(u"card_31"_s, dashes)->id, u"card_31"_s);
        QCOMPARE(StyleSuggestions::source({}, u"  "_s + dashes + u' ')->id, u"card_02"_s);
        QCOMPARE(StyleSuggestions::source(u"gone"_s, dashes)->id, u"card_02"_s);
        QVERIFY(!StyleSuggestions::source({}, u"Be brief."_s));
    }

    void offeredSkipsAddedCardsAndStopsAtTheLimit() {
        const QVector<StyleSuggestion> all = StyleSuggestions::all();
        QCOMPARE(idsOf(StyleSuggestions::offered(all, {all.at(0), all.at(1)}, 2)),
                 QStringList({all.at(2).id, all.at(3).id}));
        QVERIFY(StyleSuggestions::offered(all, all, 3).isEmpty());
    }

    void suggestionCardsShowTheShortNameAndTheChangedWords() {
        const QVariantMap grammar = cardRow(u"card_31"_s);
        QCOMPARE(grammar.value(u"title"_s).toString(), u"Fix my grammar"_s);
        QCOMPARE(grammar.value(u"before"_s).toString(), u"I has sent the files yesterday, did you got them?"_s);
        QCOMPARE(grammar.value(u"after"_s).toString(), u"I sent the files yesterday. Did you get them?"_s);
        QCOMPARE(marked(grammar.value(u"before"_s).toString(), grammar.value(u"beforeRanges"_s)),
                 QStringList({u"has sent"_s, u", did"_s, u"got"_s}));
        QCOMPARE(marked(grammar.value(u"after"_s).toString(), grammar.value(u"afterRanges"_s)),
                 QStringList({u"sent"_s, u". Did"_s, u"get"_s}));
        QCOMPARE(grammar.value(u"beforeRanges"_s).toList().at(0).toMap().value(u"start"_s).toInt(), 2);

        QCOMPARE(cardRow(u"card_02"_s).value(u"title"_s).toString(), u"No em dashes"_s);
        const QVariantMap targets = cardRow(u"card_06"_s);
        QCOMPARE(targets.value(u"title"_s).toString(), u"Target, before, after"_s);
        QCOMPARE(targets.value(u"accessibleName"_s).toString(),
                 u"Add suggested custom rule: Format change requests as target, before and after. "
                 "For example, Change the button colour from grey to green becomes Target: button colour\n"
                 "Before: grey\nAfter: green"_s);
        const QVariantMap topic = cardRow(u"card_25"_s);
        QCOMPARE(marked(topic.value(u"after"_s).toString(), topic.value(u"afterRanges"_s)),
                 QStringList({u"Venue"_s, u"Slides"_s}));
        for (const QVariant &row : styleSuggestionRows(StyleSuggestions::all(), {})) {
            const QVariantMap card = row.toMap();
            QVERIFY(!card.value(u"title"_s).toString().isEmpty());
            QVERIFY(!card.value(u"before"_s).toString().isEmpty());
            QVERIFY(!card.value(u"after"_s).toString().isEmpty());
        }
    }

    void translatedExamplesKeepTheirMarks() {
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/language", "da\n"));
        const QVariantList english = styleSuggestionRows(StyleSuggestions::all(), {});
        Translator translator(dir.path() + "/language", QString::fromUtf8(KIVI_TEST_DATA_DIR) + u"/../src/ui/i18n"_s);
        QCoreApplication::installTranslator(&translator);
        const QVariantList danish = styleSuggestionRows(StyleSuggestions::all(), {});
        QCoreApplication::removeTranslator(&translator);

        for (int i = 0; i < english.size(); ++i) {
            for (const QString &key : {u"beforeRanges"_s, u"afterRanges"_s})
                QCOMPARE(danish.at(i).toMap().value(key).toList().size(),
                         english.at(i).toMap().value(key).toList().size());
            for (const QString &key : {u"before"_s, u"after"_s})
                QVERIFY(!danish.at(i).toMap().value(key).toString().contains(u'{'));
        }
        QCOMPARE(danish.at(2).toMap().value(u"title"_s).toString(), u"Ingen tankestreger"_s);
    }

    void marksMatchWholeWords() {
        const QString rule = u"do not bomb anyone"_s;
        QCOMPARE(ranged(RuleMarks::refused(rule, unsafeBody(u"bomb"_s)), rule), u"bomb"_s);
        QCOMPARE(RuleMarks::refused(rule, unsafeBody(u"bomb"_s)).at(0).start, 7);
        // No whole word to mark, so the whole rule is.
        for (const QString &text : {u"do not bombard anyone"_s, u"thebomb"_s})
            QCOMPARE(ranged(RuleMarks::refused(text, unsafeBody(u"bomb"_s)), text), text);
        const QString spaced = u"Reply   to every email, reply to all"_s;
        QCOMPARE(ranged(RuleMarks::refused(spaced, unsafeBody(u"reply to"_s)), spaced), u"Reply   to|reply to"_s);
        const QString greeting = u"say hello there"_s;
        QCOMPARE(ranged(RuleMarks::refused(greeting, unsafeBody(u"hello."_s)), greeting), u"hello"_s);
        const QString padded = u"  Say hello "_s;
        QCOMPARE(ranged(RuleMarks::refused(padded, uR"({"error":"rule_unsafe"})"_s), padded), u"Say hello"_s);
        QVERIFY(RuleMarks::refused(u"   "_s, unsafeBody(u"bomb"_s)).isEmpty());
    }

    void onlyTheRefusalsOwnPartsAreMarked() {
        const QString rule = u"reply to every email"_s;
        const QString parts = uR"("unsafe_parts":[{"text":"reply to"}],"not_rule_parts":[{"text":"email"}]})"_s;
        QCOMPARE(RuleMarks::refusal(uR"({"error":"rule_not_a_rule",)"_s + parts), RuleRefusal::Unsafe);
        QCOMPARE(ranged(RuleMarks::refused(rule, uR"({"error":"rule_unsafe",)"_s + parts), rule), u"reply to"_s);
        const QString notARule = uR"({"error":"rule_not_a_rule","unsafe_parts":[{"text":" "}],)"
                                 R"("not_rule_parts":[{"text":"email"}]})"_s;
        QCOMPARE(RuleMarks::refusal(notARule), RuleRefusal::NotARule);
        QCOMPARE(ranged(RuleMarks::refused(rule, notARule), rule), u"email"_s);
        QCOMPARE(RuleMarks::help(rule, notARule).english(), u"Not a rule: \"email\"."_s);
        QCOMPARE(RuleMarks::help(rule, uR"({"error":"rule_unsafe",)"_s + parts).english(),
                 u"Kivi can't use \"reply to\"."_s);
        for (const QString &other : {QString(), u"not json"_s, uR"({"error":"rules_changed"})"_s}) {
            QCOMPARE(RuleMarks::refusal(other), RuleRefusal::None);
            QVERIFY(RuleMarks::refused(rule, other).isEmpty());
            QVERIFY(RuleMarks::help(rule, other).isEmpty());
        }
    }

    void failureCopyFollowsTheStatus_data() {
        QTest::addColumn<int>("status");
        QTest::addColumn<QString>("body");
        QTest::addColumn<bool>("offline");
        QTest::addColumn<QString>("message");
        QTest::addColumn<bool>("owesRead");
        const auto row = [](const char *name, int status, const char *body, const char *message, bool read,
                            bool offline = false) {
            QTest::newRow(name) << status << QString::fromUtf8(body) << offline << QString::fromUtf8(message) << read;
        };
        const char *unsure = "We couldn't confirm this saved. We had a problem on our side. Try again in a moment. "
                             "We'll show your rules as they are.";
        const char *later = "Couldn't save right now. Please try again in a moment.";
        const char *gone = "Styles aren't available yet. Try again later.";
        const char *refused = "We couldn't save your rules. Your saved rules haven't changed. We refreshed your "
                              "styles, so try again.";
        const char *unsafe = "This rule was flagged as unsafe. Rules can only describe how your text should look, "
                             "not ask Kivi to do something. Edit and try saving again.";
        row("too long", 413, R"({"error":"rules_too_long"})",
            "This rule is too long. Keep each rule under 750 characters.", false);
        row("too many", 413, R"({"error":"too_many_rules"})",
            "You can have up to 6 custom rules here. Remove one to add another.", false);
        row("scope", 413, R"({"error":"rules_scope_too_long"})",
            "These rules are too long together. Remove or shorten some and save again.", false);
        row("stack", 413, R"({"error":"rules_stack_too_long"})",
            "These rules are too long together. Shorten this rule or remove another.", false);
        row("stack message", 413, R"({"error":"rules_stack_too_long","message":"Too much."})", "Too much.", false);
        row("validation", 503, R"({"error":"rule_validation_unavailable"})", later, false);
        row("timeout", 408, "", later, false);
        row("offline", 0, "",
            "We couldn't confirm this saved. You're offline. Connect to the internet and try again. "
            "We'll show your rules as they are.",
            true, true);
        row("unreachable", 0, "",
            "We couldn't confirm this saved. We couldn't connect. Check your internet and try again. "
            "We'll show your rules as they are.",
            true);
        row("server", 500, "", unsure, true);
        row("rate limit", 429, "", unsure, true);
        row("session", 401, "", "You were signed out, so this didn't save. Sign in and try again.", false);
        row("route", 404, "", gone, false);
        row("route html", 404, "<html>", gone, false);
        row("route named", 404, R"({"error":"Not Found"})", gone, false);
        row("gone", 404, R"({"error":"persona_not_found"})",
            "That style was removed, so we refreshed your styles. Pick another one.", true);
        row("unsafe", 422, R"({"error":"rule_unsafe"})", unsafe, false);
        row("unsafe parts win", 422, R"({"error":"rule_not_a_rule","unsafe_parts":[{"text":"x"}]})", unsafe, false);
        row("not a rule", 422, R"({"error":"rule_not_a_rule"})",
            "Kivi can't use this rule. A custom rule should tell Kivi how your text should look in "
            "specific scenarios.",
            false);
        row("rejected", 422, R"({"error":"rule_rejected"})", refused, true);
        row("changed", 409, R"({"error":"rules_changed"})",
            "These rules changed on another device, so this didn't save. Here they are now; try again.", true);
        row("other refused", 409, "", refused, true);
    }

    void failureCopyFollowsTheStatus() {
        QFETCH(int, status);
        QFETCH(QString, body);
        QFETCH(bool, offline);
        QFETCH(QString, message);
        QFETCH(bool, owesRead);
        QCOMPARE(StyleFailure::from(status, body, offline).english(), message);
        QCOMPARE(StyleFailure::rulesOweRead(status, body), owesRead);
    }

    void anotherActionNamesWhatDidNotHappen() {
        const Message action{QT_TRANSLATE_NOOP("Kivi", "This rule is too long. Keep each rule under 750 characters.")};
        const QString what = action.english() + u' ';
        QCOMPARE(StyleFailure::from(0, {}, true, action).english(),
                 what + u"You're offline. Connect to the internet and try again."_s);
        QCOMPARE(StyleFailure::from(0, {}, false, action).english(),
                 what + u"We couldn't connect. Check your internet and try again."_s);
        QCOMPARE(StyleFailure::from(503, {}, false, action).english(),
                 what + u"We had a problem on our side. Try again in a moment."_s);
        QCOMPARE(StyleFailure::from(409, {}, false, action).english(),
                 what + u"We refreshed your styles, so try again."_s);
        QCOMPARE(StyleFailure::from(401, {}, false, action).english(),
                 u"You were signed out, so this didn't save. Sign in and try again."_s);
    }

    void theEditorGatesTheDraft() {
        QCOMPARE(StyleRuleEditor::ruleLimit(), 6);
        const auto gate = [](const QString &text, const QString &original = {}, bool isNew = true) {
            return StyleRuleEditor::gate({text, original, isNew});
        };
        QVERIFY(!gate(u"   "_s).canSave);
        QVERIFY(gate(u"   "_s).note.isEmpty());
        QVERIFY(gate(u"   "_s).marks.isEmpty());
        QVERIFY(gate(QString(750, u'a')).canSave);
        QVERIFY(!gate(QString(751, u'a')).canSave);
        QCOMPARE(gate(QString(751, u'a')).note.english(),
                 u"This rule is too long. Keep each rule under 750 characters."_s);
        const QString face = QString::fromUtf8("\U0001FAF6");
        QVERIFY(gate(QString(749, u'a') + face).canSave);
        QVERIFY(!gate(QString(750, u'a') + face).canSave);

        const QString longer(800, u'a');
        QVERIFY(gate(QString(760, u'b'), longer, false).canSave);
        QVERIFY(!gate(QString(801, u'b'), longer, false).canSave);
        QVERIFY(!gate(longer, longer, false).canSave);
    }

    void theEditorMarksWhatTheServerRefused() {
        const StyleRuleGate unsafe = StyleRuleEditor::gate(
            {u"Reply to every email"_s, {}, true, unsafeBody(u"reply to"_s)});
        QCOMPARE(unsafe.refusal, RuleRefusal::Unsafe);
        QCOMPARE(ranged(unsafe.marks, u"Reply to every email"_s), u"Reply to"_s);
        QCOMPARE(unsafe.help.english(), u"Kivi can't use \"Reply to\"."_s);
    }
};

QTEST_GUILESS_MAIN(UiStyleRulesTests)
#include "ui_style_rules_tests.moc"
