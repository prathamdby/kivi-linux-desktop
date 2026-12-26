#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSignalSpy>
#include <QtTest>

#include "ui/models/stylerulesmodel.h"
#include "ui/models/stylesuggestions.h"

using namespace Qt::StringLiterals;
using namespace kivi::ui;

namespace {

QJsonObject json(const char *text) {
    QJsonParseError error;
    const QJsonDocument document = QJsonDocument::fromJson(text, &error);
    if (error.error != QJsonParseError::NoError)
        qFatal("bad test JSON: %s", qPrintable(error.errorString()));
    return document.object();
}

// Five voices, apps and rules.
QJsonObject snapshot() {
    return json(R"({
      "everywhere": {"rules_revision": 4, "rules": [{"id": "g1", "text": "Use British spelling."}]},
      "personas": [
        {"slug": "global", "display_name": "Other Apps", "is_global": true, "rules": [], "rules_revision": 0},
        {"slug": "developer", "display_name": "Developer", "rules_revision": 2,
         "rules": [{"id": "d1", "text": "Keep file names exact."}]},
        {"slug": "work", "display_name": "Work Messaging", "rules": [], "rules_revision": 0},
        {"slug": "email", "display_name": "Email", "rules": []}
      ],
      "apps": [
        {"bundle_id": "code", "name": "Code", "persona_slug": "developer"},
        {"bundle_id": "Slack", "name": "Slack", "persona_slug": "work", "rules": [], "rules_revision": 6,
         "excluded_rule_ids": []},
        {"bundle_id": "org.example.gimp", "persona_slug": "global", "rules": []}
      ]
    })");
}

QJsonObject everywhere(const QJsonArray &rules, int revision = 1) {
    return {{u"everywhere"_s, QJsonObject{{u"rules"_s, rules}, {u"rules_revision"_s, revision}}}};
}

QJsonObject rule(const QString &id, const QString &text, const QString &suggestionId = {}) {
    QJsonObject object{{u"id"_s, id}, {u"text"_s, text}};
    if (!suggestionId.isEmpty())
        object.insert(u"suggestion_id"_s, suggestionId);
    return object;
}

QJsonArray numbered(int count) {
    QJsonArray rules;
    for (int i = 0; i < count; ++i)
        rules.append(rule(QString::number(i), u"Rule %1"_s.arg(i)));
    return rules;
}

QStringList column(const QVariant &rows, const QString &key) {
    QStringList values;
    for (const QVariant &row : rows.toList())
        values.append(row.toMap().value(key).toString());
    return values;
}

QByteArray compact(const QJsonArray &array) {
    return QJsonDocument(array).toJson(QJsonDocument::Compact);
}

QString text(const QVariantMap &map, const char *key) {
    return map.value(QString::fromLatin1(key)).toString();
}

bool yes(const QVariantMap &map, const char *key) {
    return map.value(QString::fromLatin1(key)).toBool();
}

struct Place {
    StyleRulesModel model;
    QSignalSpy requests{&model, &StyleRulesModel::saveRequested};
    QSignalSpy refreshes{&model, &StyleRulesModel::refreshNeeded};

    explicit Place(const QString &scope, const QString &id = {}, const QJsonObject &page = snapshot(),
                   bool fresh = true) {
        model.setSnapshot(page, scope, id, fresh);
    }

    void write(const QString &words, const QString &ruleId = {}) {
        model.beginDraft(ruleId);
        model.setDraft(words);
    }

    QJsonArray sentRules() const { return requests.last().at(2).toJsonArray(); }
    int sentRevision() const { return requests.last().at(3).toInt(); }
    QVariantMap list() const { return model.list(); }
    QVariantMap editor() const { return model.editor(); }
};

const QString kChanged =
    u"These rules changed on another device, so this didn't save. Here they are now; try again."_s;
const QString kDeleted = u"Deleted on another device. Save to add it as a new rule."_s;
const QString kTooMany = u"You can have up to 6 custom rules here. Remove one to add another."_s;
const QString kTooLong = u"This rule is too long. Keep each rule under 750 characters."_s;
const QString kLoading = u"Your styles are still loading. Try again in a moment."_s;

} // namespace

class UiStyleRulesModelTests : public QObject {
    Q_OBJECT

private slots:
    void nothingShowsBeforeASnapshot() {
        StyleRulesModel model;
        QVERIFY(!yes(model.list(), "shown"));
        QCOMPARE(model.note(), QString());
        QCOMPARE(text(model.list(), "message"), QString());
        QVERIFY(model.rules().isEmpty());
        QVERIFY(model.suggestions().isEmpty());
        QVERIFY(!model.canSave());
    }

    void theListNamesItsPlace() {
        Place global(u"everywhere"_s);
        const QVariantMap list = global.list();
        QVERIFY(yes(list, "shown"));
        QVERIFY(yes(list, "readable"));
        QCOMPARE(text(list, "label"), u"Global custom rules"_s);
        QCOMPARE(text(list, "count"), u"(1/6)"_s);
        QCOMPARE(text(list, "countAccessible"), u"1 of 6 rules"_s);
        QCOMPARE(text(list, "info"), u"Custom rules that apply in every app on top of each style’s own rules."_s);
        QCOMPARE(text(list, "suggestionsLabel"), u"Suggested custom rules"_s);
        QCOMPARE(text(list, "empty"), QString());
        QVERIFY(yes(list, "canAdd"));
        global.model.beginDraft();
        QCOMPARE(text(global.editor(), "placeholder"), u"e.g. never use exclamation marks"_s);

        Place work(u"persona"_s, u"work"_s);
        QCOMPARE(text(work.list(), "label"), u"Custom rules"_s);
        QCOMPARE(text(work.list(), "count"), u"(0/6)"_s);
        QCOMPARE(text(work.list(), "info"),
                 u"Specific instructions for Kivi’s writing style in work messaging apps.\n"
                 "For example, “Never use exclamation marks.”"_s);
        QCOMPARE(text(work.list(), "suggestionsLabel"), u"Suggested rules"_s);
        QCOMPARE(text(work.list(), "empty"), u"No custom rules here yet."_s);
        work.model.beginDraft();
        QCOMPARE(text(work.editor(), "placeholder"), u"e.g. keep messages short, skip sign-offs"_s);
        QCOMPARE(text(work.list(), "empty"), QString());

        Place slack(u"app"_s, u"slack"_s);
        QVERIFY(text(slack.list(), "info").contains(u" in Slack.\n"_s));
        Place unnamed(u"app"_s, u"org.example.gimp"_s);
        QVERIFY(text(unnamed.list(), "info").contains(u" in Gimp.\n"_s));
        unnamed.model.setSnapshot(snapshot(), u"app"_s, u"org.example.gimp"_s, true, u"GNU Image Editor"_s);
        QVERIFY(text(unnamed.list(), "info").contains(u" in GNU Image Editor.\n"_s));
    }

    void rowsAreTheAppliedRulesWithTheirWarnings() {
        Place place(u"everywhere"_s, {}, json(R"({"everywhere": {"rules_revision": 1, "rules": [
          {"id": "a", "text": "a", "dropped": [{"reason": "answer"}]},
          {"id": "b", "text": "b", "dropped": [{"reason": "Internals"}]},
          {"id": "c", "text": "c", "dropped": [{"reason": "wrapper"}]},
          {"id": "d", "text": "d", "dropped": [{"reason": "abuse"}]},
          {"id": "e", "text": "e", "dropped": [{"reason": "new"}]},
          {"id": "f", "text": "f", "origin": "legacy", "dropped": [{"text": "zzz", "reason": "abuse"}]},
          {"id": "s", "text": "Keep the slur out", "origin": "legacy",
           "dropped": [{"text": "SLUR", "reason": "ABUSE"}]},
          {"id": "g", "text": "g", "not_applied": true},
          {"id": "h", "text": "h", "applied": false}]}})"));
        const QString abuse = u"Kivi won't apply this. It won't add slurs, threats or abuse aimed at people."_s;
        QCOMPARE(column(place.model.rules(), u"warning"_s),
                 QStringList({u"Kivi won't apply this. It writes down what you say and can't answer it."_s,
                              u"Kivi won't apply this. It can't share or change how it works inside."_s,
                              u"Kivi won't apply this. It pastes only your words, so it can't add code blocks, "
                              "labels or notes."_s,
                              abuse, u"Kivi won't apply this."_s, QString(), abuse}));
        QCOMPARE(column(place.model.rules(), u"accessibleName"_s).at(4), u"e. Kivi won't apply this."_s);
        QCOMPARE(column(place.model.rules(), u"accessibleName"_s).at(5), u"f"_s);
        QCOMPARE(text(place.list(), "count"), u"(7/6)"_s);
    }

    void unreadableRulesSayTheyCannotBeRead() {
        const QString unreadable = u"We couldn't read these rules. Try loading them again."_s;
        Place code(u"app"_s, u"code"_s);
        QVERIFY(yes(code.list(), "shown"));
        QVERIFY(!yes(code.list(), "readable"));
        QCOMPARE(text(code.list(), "unreadable"), unreadable);
        QCOMPARE(text(code.list(), "empty"), QString());
        QVERIFY(!yes(code.list(), "canAdd"));
        code.write(u"Terse."_s);
        code.model.save();
        QCOMPARE(code.requests.size(), 0);

        const QJsonArray twice{rule(u"a"_s, u"one"_s), rule(u"a"_s, u"two"_s)};
        Place broken(u"persona"_s, u"developer"_s,
                     {{u"everywhere"_s, QJsonObject()},
                      {u"personas"_s, QJsonArray{QJsonObject{{u"slug"_s, u"developer"_s}, {u"rules"_s, twice}}}}});
        QCOMPARE(text(broken.list(), "unreadable"), unreadable);
        QVERIFY(broken.model.rules().isEmpty());
        QVERIFY(broken.model.suggestions().isEmpty());

        // The global list has no heading of its own to hang the sentence on.
        Place global(u"everywhere"_s, {}, {{u"everywhere"_s, QJsonObject()}});
        QVERIFY(!yes(global.list(), "shown"));
        Place old(u"persona"_s, u"developer"_s, {{u"personas"_s, QJsonArray()}});
        QVERIFY(!yes(old.list(), "shown"));
    }

    void aNewRuleIsSavedWithTheOthers() {
        Place place(u"persona"_s, u"developer"_s);
        place.model.beginDraft();
        QVERIFY(yes(place.editor(), "open"));
        QVERIFY(!place.model.canSave());
        QVERIFY(!yes(place.list(), "canAdd"));
        place.model.setDraft(u"  No emoji.  "_s);
        QVERIFY(place.model.canSave());
        place.model.save();
        QCOMPARE(place.requests.size(), 1);
        QCOMPARE(place.requests.at(0).at(0).toString(), u"persona"_s);
        QCOMPARE(place.requests.at(0).at(1).toString(), u"developer"_s);
        QCOMPARE(compact(place.sentRules()),
                 QByteArray(R"([{"id":"d1","text":"Keep file names exact."},{"text":"No emoji."}])"));
        QCOMPARE(place.sentRevision(), 2);
        QVERIFY(place.requests.at(0).at(4).toJsonValue().isUndefined());
        QVERIFY(yes(place.list(), "saving"));
        QVERIFY(yes(place.list(), "locked"));
        QVERIFY(!place.model.canSave());
        place.model.save();
        place.model.discardDraft();
        QCOMPARE(place.requests.size(), 1);
        QVERIFY(yes(place.editor(), "open"));

        place.model.saveSucceeded(json(R"({"rules_revision": 3, "rules": [
            {"id": "d1", "text": "Keep file names exact."}, {"id": "d2", "text": "No emoji."}]})"));
        QCOMPARE(column(place.model.rules(), u"id"_s), QStringList({u"d1"_s, u"d2"_s}));
        QVERIFY(!yes(place.editor(), "open"));
        QVERIFY(!yes(place.list(), "saving"));
        QCOMPARE(text(place.list(), "message"), QString());
    }

    void aNewRuleKeepsItsLineBreaks() {
        Place place(u"everywhere"_s);
        place.write(u"Line\ntwo"_s);
        place.model.save();
        QCOMPARE(place.sentRules().last().toObject().value(u"text"_s).toString(), u"Line\ntwo"_s);
    }

    void aDuplicateOrAbandonedDraftSendsNothing() {
        Place place(u"everywhere"_s);
        place.write(u"Use British spelling. "_s);
        place.model.save();
        QVERIFY(!yes(place.editor(), "open"));
        place.write(u"Something"_s);
        place.model.discardDraft();
        QVERIFY(!yes(place.editor(), "open"));
        QCOMPARE(place.model.draft(), QString());
        place.write(u"   "_s);
        place.model.save();
        place.model.discardDraft();
        place.model.setDraft(u"No draft is open."_s);
        place.model.save();
        QCOMPARE(place.model.draft(), QString());
        QCOMPARE(place.requests.size(), 0);
    }

    void savedAsWrittenIsNotAnError() {
        Place place(u"everywhere"_s);
        place.model.remove(u"g1"_s);
        QCOMPARE(compact(place.sentRules()), QByteArray("[]"));
        QCOMPARE(place.sentRevision(), 4);
        place.model.saveSucceeded(
            json(R"({"rules": [], "rules_revision": 5, "saved_as_typed": true, "compile_fallback": true})"));
        QVERIFY(place.model.rules().isEmpty());
        QCOMPARE(text(place.list(), "message"), u"Saved as you wrote it."_s);
        QVERIFY(!yes(place.list(), "messageIsError"));

        Place quiet(u"everywhere"_s);
        quiet.model.remove(u"g1"_s);
        quiet.model.saveSucceeded(json(R"({"rules": [], "rules_revision": 5, "compile_fallback": true})"));
        QCOMPARE(text(quiet.list(), "message"), QString());
    }

    void anAnswerWithoutTheRulesAsksForThemAgain() {
        for (const char *answer : {R"({"page": null})", R"({"saved": true})"}) {
            Place place(u"everywhere"_s);
            place.write(u"No emoji."_s);
            place.model.save();
            place.model.saveSucceeded(json(answer));
            QCOMPARE(place.refreshes.size(), 1);
            QCOMPARE(column(place.model.rules(), u"id"_s), QStringList{u"g1"_s});
            QVERIFY(!yes(place.editor(), "open"));
            QVERIFY(!yes(place.list(), "saving"));
        }
    }

    void theAnswersPersonaWinsOverItsRules() {
        Place place(u"persona"_s, u"developer"_s);
        place.model.remove(u"d1"_s);
        place.model.saveSucceeded(json(R"({"rules": [], "rules_revision": 3,
            "persona": {"slug": "developer", "rules_revision": 9, "rules": [{"id": "n", "text": "new"}]}})"));
        QCOMPARE(column(place.model.rules(), u"id"_s), QStringList{u"n"_s});
        place.model.remove(u"n"_s);
        QCOMPARE(place.sentRevision(), 9);
    }

    void aSavedSuggestionShowsItsNameAndIsNotOfferedAgain() {
        const QString dashes = StyleSuggestions::all().at(2).text.english();
        Place place(u"everywhere"_s, {}, everywhere({rule(u"s1"_s, dashes, u"card_02"_s)}));
        QCOMPARE(column(place.model.rules(), u"title"_s), QStringList{u"Remove em dashes from my writing"_s});
        QCOMPARE(column(place.model.suggestions(), u"id"_s),
                 QStringList({u"card_31"_s, u"card_30"_s, u"card_01"_s}));

        Place mixed(u"everywhere"_s, {}, everywhere({rule(u"s1"_s, dashes, u"card_31"_s)}));
        QCOMPARE(column(mixed.model.suggestions(), u"id"_s),
                 QStringList({u"card_30"_s, u"card_02"_s, u"card_01"_s}));
    }

    void aVoiceOffersThreeSuggestionsAndAnAppNone() {
        Place developer(u"persona"_s, u"developer"_s);
        QCOMPARE(developer.model.suggestions().size(), 3);
        QVERIFY(Place(u"app"_s, u"slack"_s).model.suggestions().isEmpty());
        QVERIFY(Place(u"persona"_s, u"global"_s).model.suggestions().isEmpty());
        QCOMPARE(Place(u"everywhere"_s).model.suggestions().size(), 4);
    }

    void anEditKeepsTheSuggestionOnlyWhileTheTextMatches() {
        const QString dashes = StyleSuggestions::all().at(2).text.english();
        const QJsonObject page = everywhere({rule(u"s1"_s, dashes, u"card_02"_s)});
        Place same(u"everywhere"_s, {}, page);
        same.write(dashes + u" "_s, u"s1"_s);
        same.model.save();
        QCOMPARE(same.sentRules().first().toObject().value(u"suggestion_id"_s).toString(), u"card_02"_s);

        Place changed(u"everywhere"_s, {}, page);
        changed.model.beginDraft(u"s1"_s);
        QCOMPARE(changed.model.draft(), dashes);
        QCOMPARE(column(changed.model.rules(), u"editing"_s), QStringList{u"true"_s});
        changed.model.setDraft(dashes + u" Always."_s);
        changed.model.save();
        const QJsonObject sent = changed.sentRules().first().toObject();
        QCOMPARE(sent.value(u"id"_s).toString(), u"s1"_s);
        QVERIFY(!sent.contains(u"suggestion_id"_s));
    }

    void addingASuggestionSendsItsTextAndId() {
        Place place(u"persona"_s, u"developer"_s);
        place.model.useSuggestion(u"card_13"_s);
        QCOMPARE(place.requests.size(), 0);
        place.model.useSuggestion(u"card_06"_s);
        const QJsonObject added = place.sentRules().last().toObject();
        QCOMPARE(added.value(u"suggestion_id"_s).toString(), u"card_06"_s);
        QCOMPARE(added.value(u"text"_s).toString(), StyleSuggestions::all().at(4).text.english());
        QCOMPARE(column(place.model.suggestions(), u"busy"_s), QStringList({u"true"_s, u"false"_s, u"false"_s}));
        QVERIFY(!yes(place.list(), "canAddSuggestion"));
        place.model.useSuggestion(u"card_08"_s);
        QCOMPARE(place.requests.size(), 1);
        place.model.saveFailed(503);
        QCOMPARE(column(place.model.suggestions(), u"busy"_s), QStringList({u"false"_s, u"false"_s, u"false"_s}));
        QCOMPARE(text(place.list(), "message"), u"Couldn't save right now. Please try again in a moment."_s);
        QVERIFY(yes(place.list(), "messageIsError"));
        QVERIFY(yes(place.list(), "canAddSuggestion"));
        place.model.beginDraft();
        QVERIFY(!yes(place.list(), "canAddSuggestion"));
        place.model.useSuggestion(u"card_08"_s);
        QCOMPARE(place.requests.size(), 1);
    }

    void sixRulesIsTheLimit() {
        Place place(u"everywhere"_s, {}, everywhere(numbered(6)));
        QCOMPARE(place.model.note(), QString());
        QCOMPARE(text(place.list(), "message"), QString());
        QCOMPARE(text(place.list(), "addTip"), kTooMany);
        QVERIFY(!yes(place.list(), "canAdd"));
        QVERIFY(!yes(place.list(), "canAddSuggestion"));
        place.model.useSuggestion(u"card_02"_s);
        QCOMPARE(place.requests.size(), 0);
        QCOMPARE(text(place.list(), "message"), kTooMany);

        place.write(u"A seventh."_s);
        QCOMPARE(place.model.note(), QString());
        QVERIFY(place.model.canSave());
        place.model.save();
        QCOMPARE(place.requests.size(), 0);
        QCOMPARE(place.model.note(), kTooMany);

        place.write(u"Rule zero, edited."_s, u"0"_s);
        place.model.save();
        QCOMPARE(place.requests.size(), 1);
    }

    void aRuleStaysUnderTheCharacterLimit() {
        Place place(u"everywhere"_s);
        place.write(QString(751, u'a'));
        QVERIFY(!place.model.canSave());
        QCOMPARE(place.model.note(), kTooLong);
        place.model.save();
        QCOMPARE(place.requests.size(), 0);
        QString faces;
        for (int i = 0; i < 750; ++i)
            faces += QString::fromUtf8("\U0001F600");
        place.model.setDraft(faces);
        QVERIFY(place.model.canSave());
        QCOMPARE(place.model.note(), QString());
    }

    void aStaleCopyCannotBeWrittenOver() {
        Place place(u"everywhere"_s, {}, snapshot(), false);
        QVERIFY(!yes(place.list(), "canAdd"));
        QVERIFY(yes(place.list(), "locked"));
        place.write(u"x"_s);
        QVERIFY(!place.model.canSave());
        place.model.save();
        QCOMPARE(place.requests.size(), 0);
        QCOMPARE(place.model.note(), kLoading);
        place.model.remove(u"g1"_s);
        QCOMPARE(place.requests.size(), 0);
    }

    void aFailedSaveKeepsTheDraftAndSaysWhy_data() {
        QTest::addColumn<int>("status");
        QTest::addColumn<QString>("body");
        QTest::addColumn<bool>("offline");
        QTest::addColumn<QString>("message");
        QTest::addColumn<int>("reads");
        QTest::newRow("offline") << 0 << QString() << true
                                 << u"We couldn't confirm this saved. You're offline. Connect to the internet and "
                                    "try again. We'll show your rules as they are."_s
                                 << 1;
        QTest::newRow("session") << 401 << QString() << false
                                 << u"You were signed out, so this didn't save. Sign in and try again."_s << 0;
        QTest::newRow("too long") << 413 << uR"({"error":"rules_too_long"})"_s << false << kTooLong << 0;
    }

    void aFailedSaveKeepsTheDraftAndSaysWhy() {
        QFETCH(int, status);
        QFETCH(QString, body);
        QFETCH(bool, offline);
        QFETCH(QString, message);
        QFETCH(int, reads);
        Place place(u"everywhere"_s);
        place.write(u"No emoji."_s);
        place.model.save();
        place.model.saveFailed(status, body, offline);
        QCOMPARE(place.model.note(), message);
        QVERIFY(yes(place.editor(), "noteIsError"));
        QCOMPARE(place.model.draft(), u"No emoji."_s);
        QVERIFY(!yes(place.list(), "saving"));
        QCOMPARE(text(place.list(), "message"), QString());
        QCOMPARE(place.refreshes.size(), reads);
    }

    void aRefusedRuleIsMarkedUntilItChanges() {
        Place place(u"everywhere"_s);
        place.write(u"Reply to every email"_s);
        place.model.save();
        place.model.saveFailed(422, uR"({"error":"rule_unsafe","rule_index":1,"unsafe_parts":[{"text":"reply to"}]})"_s);
        QVERIFY(place.model.note().startsWith(u"This rule was flagged as unsafe."_s));
        QCOMPARE(compact(QJsonArray::fromVariantList(place.editor().value(u"unsafeRanges"_s).toList())),
                 QByteArray(R"([{"length":8,"start":0}])"));
        QVERIFY(place.editor().value(u"notRuleRanges"_s).toList().isEmpty());
        QCOMPARE(text(place.editor(), "help"), u"Kivi can't use \"Reply to\"."_s);

        place.model.setDraft(u"Say hello"_s);
        QVERIFY(place.editor().value(u"unsafeRanges"_s).toList().isEmpty());
        QCOMPARE(text(place.editor(), "help"), QString());
        QCOMPARE(place.model.note(), QString());

        place.model.save();
        place.model.saveFailed(422, uR"({"error":"rule_not_a_rule","not_rule_parts":[{"text":"hello"}]})"_s);
        QVERIFY(place.model.note().startsWith(u"Kivi can't use this rule."_s));
        QCOMPARE(place.editor().value(u"notRuleRanges"_s).toList().size(), 1);
        QVERIFY(place.editor().value(u"unsafeRanges"_s).toList().isEmpty());
        QCOMPARE(text(place.editor(), "help"), u"Not a rule: \"hello\"."_s);
    }

    void aRefusalAboutAnotherRuleLeavesTheDraftUnmarked() {
        for (const QString &which : {uR"("rule_index":0)"_s, uR"("rule_id":"g1")"_s}) {
            Place place(u"everywhere"_s);
            place.write(u"Say hello"_s);
            place.model.save();
            place.model.saveFailed(422, uR"({"error":"rule_unsafe",%1})"_s.arg(which));
            QVERIFY(place.model.note().startsWith(u"This rule was flagged as unsafe."_s));
            QVERIFY(place.editor().value(u"unsafeRanges"_s).toList().isEmpty());
        }
    }

    void aChangeOnAnotherDeviceShowsAboveTheEditor() {
        Place place(u"everywhere"_s);
        place.write(u"Use American spelling."_s, u"g1"_s);
        place.model.save();
        place.model.saveFailed(409, uR"({"error":"rules_changed","rules_revision":7,
            "rules":[{"id":"g1","text":"Use Indian spelling."}]})"_s);
        QCOMPARE(text(place.editor(), "changedElsewhere"), u"Changed on another device: Use Indian spelling."_s);
        QCOMPARE(place.model.note(), kChanged);
        QVERIFY(yes(place.editor(), "noteIsError"));
        QCOMPARE(place.refreshes.size(), 1);

        place.model.save();
        QCOMPARE(place.sentRevision(), 7);
        place.model.saveFailed(409, uR"({"error":"rules_changed","rules_revision":8,"rules":[]})"_s);
        QCOMPARE(text(place.editor(), "ruleId"), QString());
        QCOMPARE(text(place.editor(), "changedElsewhere"), QString());
        QCOMPARE(place.model.note(), kDeleted);
        QVERIFY(!yes(place.editor(), "noteIsError"));
        place.model.save();
        QCOMPARE(place.sentRevision(), 8);
        QCOMPARE(compact(place.sentRules()), QByteArray(R"([{"text":"Use American spelling."}])"));
    }

    void aRuleDeletedUnderTheEditorCanBeSavedAsNew() {
        Place place(u"everywhere"_s);
        place.write(u"Changed."_s, u"g1"_s);
        place.model.setSnapshot(everywhere({}, 5), u"everywhere"_s, {});
        place.model.save();
        QCOMPARE(place.requests.size(), 0);
        QCOMPARE(text(place.editor(), "ruleId"), QString());
        QCOMPARE(place.model.note(), kDeleted);
        QVERIFY(!yes(place.editor(), "noteIsError"));
        place.model.save();
        QCOMPARE(place.requests.size(), 1);
    }

    void aQueuedSaveIsDroppedWhenTheRulesChanged() {
        Place place(u"everywhere"_s);
        QVERIFY(!place.model.confirmSend());
        place.model.remove(u"g1"_s);
        QVERIFY(place.model.confirmSend());
        place.model.setSnapshot(everywhere({}, 5), u"everywhere"_s, {});
        QVERIFY(!place.model.confirmSend());
        QVERIFY(!yes(place.list(), "saving"));
        QCOMPARE(text(place.list(), "message"), kChanged);
        QCOMPARE(place.refreshes.size(), 1);
    }

    void deletingAsksFirst() {
        Place place(u"everywhere"_s);
        place.write(u"half written"_s);
        place.model.askDelete(u"g1"_s);
        QVERIFY(!yes(place.editor(), "open"));
        QCOMPARE(text(place.list(), "confirmingId"), u"g1"_s);
        QCOMPARE(column(place.model.rules(), u"confirming"_s), QStringList{u"true"_s});
        place.model.cancelDelete();
        QCOMPARE(text(place.list(), "confirmingId"), QString());

        place.model.askDelete(u"g1"_s);
        place.model.beginDraft(u"g1"_s);
        QCOMPARE(text(place.list(), "confirmingId"), QString());

        place.model.askDelete(u"g1"_s);
        place.model.remove(u"g1"_s);
        QCOMPARE(place.requests.size(), 1);
        place.model.cancelDelete();
        QCOMPARE(text(place.list(), "confirmingId"), u"g1"_s);
        place.model.saveFailed(500);
        QCOMPARE(text(place.list(), "confirmingId"), u"g1"_s);
        QVERIFY(!text(place.list(), "message").isEmpty());
        place.model.remove(u"g1"_s);
        place.model.saveSucceeded(json(R"({"rules": [], "rules_revision": 5})"));
        QCOMPARE(text(place.list(), "confirmingId"), QString());
        place.model.remove(u"g1"_s);
        QCOMPARE(place.requests.size(), 2);
    }

    void anAppSwitchesInheritedRulesOff() {
        Place place(u"app"_s, u"slack"_s);
        QVariantMap inherited = place.model.inherited();
        QCOMPARE(text(inherited, "intro"),
                 u"Toggle on and off specific global custom rules. These toggles apply in Slack only."_s);
        QCOMPARE(column(inherited.value(u"groups"_s), u"title"_s), QStringList{u"From global rules"_s});

        QJsonObject page = snapshot();
        QJsonArray personas = page.value(u"personas"_s).toArray();
        QJsonObject work = personas.at(2).toObject();
        work.insert(u"rules"_s, QJsonArray{rule(u"w1"_s, u"Skip sign-offs."_s)});
        personas.replace(2, work);
        page.insert(u"personas"_s, personas);
        place.model.setSnapshot(page, u"app"_s, u"slack"_s);
        inherited = place.model.inherited();
        QCOMPARE(text(inherited, "intro"),
                 u"Toggle on and off specific global and work messaging custom rules. These toggles apply in Slack "
                 "only."_s);
        QCOMPARE(column(inherited.value(u"groups"_s), u"title"_s),
                 QStringList({u"From Work messaging"_s, u"From global rules"_s}));
        QVERIFY(yes(inherited, "canToggle"));
        const auto first = [&place] {
            return place.model.inherited().value(u"groups"_s).toList().at(0).toMap().value(u"rules"_s).toList()
                .at(0).toMap();
        };
        QCOMPARE(text(first(), "text"), u"Skip sign-offs."_s);
        QVERIFY(yes(first(), "on"));
        QCOMPARE(text(first(), "offLabel"), QString());

        place.model.setInherited(u"w1"_s, false);
        QCOMPARE(place.requests.last().at(0).toString(), u"app"_s);
        QCOMPARE(place.requests.last().at(1).toString(), u"Slack"_s);
        QCOMPARE(compact(place.sentRules()), QByteArray("[]"));
        QCOMPARE(place.sentRevision(), 6);
        QCOMPARE(compact(place.requests.last().at(4).toJsonValue().toArray()), QByteArray(R"(["w1"])"));
        QVERIFY(!yes(first(), "on"));
        QCOMPARE(text(first(), "offLabel"), u"Off in Slack"_s);
        QVERIFY(!yes(place.model.inherited(), "canToggle"));

        place.model.saveFailed(500);
        QVERIFY(yes(first(), "on"));
        QCOMPARE(text(first(), "error"),
                 u"We couldn't confirm this saved. We had a problem on our side. Try again in a moment. "
                 "We'll show your rules as they are."_s);
        QCOMPARE(text(place.list(), "message"), QString());

        place.model.setInherited(u"w1"_s, false);
        QCOMPARE(text(first(), "error"), QString());
        place.model.saveSucceeded(json(R"({"rules": [], "rules_revision": 7})"));
        QVERIFY(!yes(first(), "on"));
        place.model.setInherited(u"w1"_s, true);
        QCOMPARE(compact(place.requests.last().at(4).toJsonValue().toArray()), QByteArray("[]"));
    }

    void anUnnamedAppIsThisApp() {
        Place place(u"app"_s, u"org.example.gimp"_s);
        QVERIFY(text(place.model.inherited(), "intro").endsWith(u"These toggles apply in this app only."_s));
        QVERIFY(Place(u"everywhere"_s).model.inherited().isEmpty());
    }

    void anAppHasOneNameTheInstalledOneFirst() {
        StyleRulesModel model;
        model.setSnapshot(snapshot(), u"app"_s, u"Slack"_s, true, u"Slack Desktop"_s);
        QVERIFY(text(model.inherited(), "intro").contains(u"Slack Desktop"_s));
    }

    void anotherPlaceStartsClean() {
        Place place(u"everywhere"_s);
        place.write(u"half written"_s);
        place.model.save();
        place.model.setSnapshot(snapshot(), u"persona"_s, u"developer"_s);
        QVERIFY(!yes(place.editor(), "open"));
        QVERIFY(!yes(place.list(), "saving"));
        place.model.saveFailed(500);
        QCOMPARE(text(place.list(), "message"), QString());
    }

    void anEmptySnapshotForgetsTheAccount() {
        Place place(u"everywhere"_s);
        place.write(u"private words"_s);
        place.model.save();
        place.model.setSnapshot({}, u"everywhere"_s, {});
        QVERIFY(!yes(place.list(), "shown"));
        QCOMPARE(place.model.draft(), QString());
        QVERIFY(!place.model.confirmSend());
        place.model.saveSucceeded(json(R"({"rules": [{"id": "x", "text": "x"}], "rules_revision": 1})"));
        QVERIFY(place.model.rules().isEmpty());
        place.model.setSnapshot(snapshot(), u"everywhere"_s, {});
        QVERIFY(!yes(place.editor(), "open"));
    }

    void aListenerMayDestroyTheModel() {
        auto *model = new StyleRulesModel;
        model->setSnapshot(snapshot(), u"everywhere"_s, {});
        QPointer<StyleRulesModel> alive(model);
        connect(model, &StyleRulesModel::saveRequested, this, [model] { delete model; });
        model->remove(u"g1"_s);
        QVERIFY(!alive);
    }
};

QTEST_GUILESS_MAIN(UiStyleRulesModelTests)
#include "ui_style_rules_model_tests.moc"
