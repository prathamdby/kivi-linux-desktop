#include "account/style_context.h"
#include "account/style_rules_model.h"
#include "account/style_suggestions.h"
#include "core/style_failure.h"
#include "core/style_voice.h"
#include "desktop/style_apps.h"
#include "ui/style_apps_model.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QtTest>

using namespace Kivi;

namespace {

QJsonObject json(const char *text) {
    QJsonParseError error;
    const QJsonDocument document = QJsonDocument::fromJson(text, &error);
    if (error.error != QJsonParseError::NoError)
        qFatal("bad test JSON: %s", qPrintable(error.errorString()));
    return document.object();
}

QByteArray compact(const QJsonObject &object) {
    return QJsonDocument(object).toJson(QJsonDocument::Compact);
}

// A v3 styles snapshot: five voices, apps and rules.
const char *kSnapshot = R"({
  "romanize": true,
  "everywhere": {"rules_revision": 4, "rules": [
    {"id": "g1", "text": "Use British spelling."}]},
  "personas": [
    {"slug": "global", "display_name": "Other Apps", "is_global": true, "active_card": "standard",
     "rules": [], "rules_revision": 0},
    {"slug": "developer", "display_name": "Developer", "active_card": "standard", "rules_revision": 2,
     "rules": [{"id": "d1", "text": "Keep file names exact."}]},
    {"slug": "work", "display_name": "Work Messaging", "active_card": "formal",
     "rules": [], "rules_revision": 0},
    {"slug": "email", "display_name": "Email", "active_card": "standard", "rules": []}
  ],
  "apps": [
    {"bundle_id": "code", "name": "Code", "persona_slug": "developer", "use_count": 9,
     "override": {"card": "formal"}},
    {"bundle_id": "Slack", "name": "Slack", "persona_slug": "work", "use_count": 3},
    {"bundle_id": "com.example.mail", "name": "Mailer", "persona_slug": "email",
     "placement": "suggested"},
    {"bundle_id": "firefox", "name": "Firefox", "persona_slug": "global", "use_count": 5}
  ]
})";

const char *kSeed = R"({
  "base_preset": "casual", "active_cosmetic_style_id": "standard", "preset_id": "casual",
  "preset_name": "Casual", "preset_ids": ["casual"],
  "preset_stack": [{"preset_id": "casual", "name": "Casual", "base_preset": "casual",
    "controls_visible": true, "is_builtin": true,
    "controls": {"noise_cleanup": 2, "formality": 2, "punctuation_caps": 2, "romanize": true},
    "has_custom_rules": false}],
  "preset_conflict_choices": {}, "noise_cleanup": 2, "formality": 2, "punctuation_caps": 2,
  "romanize": true, "stacked_custom_rules": [], "custom_instructions_compiled": ""
})";

void writeFile(const QString &path, const QByteArray &contents, bool executable = false) {
    QDir().mkpath(QFileInfo(path).path());
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly))
        qFatal("cannot write %s", qPrintable(path));
    file.write(contents);
    if (executable)
        file.setPermissions(file.permissions() | QFileDevice::ExeOwner);
}

QByteArray entry(const QByteArray &name, const QByteArray &exec, const QByteArray &extra = {}) {
    return "[Desktop Entry]\nType=Application\nName=" + name + "\nExec=" + exec + "\n" + extra;
}

QList<StyleInstalledApp> fixtureApps() {
    return {{QStringLiteral("claude-desktop"), QStringLiteral("Claude"), {}, QStringLiteral("claude")},
            {QStringLiteral("code"), QStringLiteral("Code"), {}, QStringLiteral("code")},
            {QStringLiteral("gimp"), QStringLiteral("GIMP"), {}, QStringLiteral("gimp")},
            {QStringLiteral("slack"), QStringLiteral("Slack"), {}, QStringLiteral("slack")}};
}

QStringList column(const QVariant &rows, const char *key) {
    QStringList values;
    const QVariantList list = rows.toList();
    for (const QVariant &row : list)
        values.append(row.toMap().value(QLatin1String(key)).toString());
    return values;
}

QJsonObject releasedGimp() {
    return json(R"({
      "personas": [{"slug": "global", "is_global": true, "display_name": "Other Apps"}],
      "apps": [{"bundle_id": "gimp", "name": "GIMP", "persona_slug": "global",
                "placement": "assigned", "use_count": 0}]
    })");
}

struct RestoreCurrentDir {
    QString previous = QDir::currentPath();
    ~RestoreCurrentDir() { QDir::setCurrent(previous); }
};

QVariantMap rowNamed(const QVariant &rows, const QString &name) {
    const QVariantList list = rows.toList();
    for (const QVariant &row : list) {
        if (row.toMap().value(QStringLiteral("name")).toString() == name)
            return row.toMap();
    }
    return {};
}

} // namespace

class StylesFeatureTests : public QObject {
    Q_OBJECT

private slots:
    void initTestCase() {
        qRegisterMetaType<QByteArray>();
    }

    // E2

    void contextWithoutSnapshotSendsOnlyTheSeed() {
        const StyleContext context;
        const QJsonObject expected{{QStringLiteral("client_format_prefs"),
                                    QJsonObject{{QStringLiteral("global"), json(kSeed)}}}};
        QCOMPARE(compact(context.contextFields()), compact(expected));
        QVERIFY(context.endOfSpeechFields().isEmpty());
    }

    void contextSendsAssignmentsFromTheSnapshot() {
        StyleContext context{json(kSnapshot), {}, QStringLiteral("formal"), false};
        QJsonObject expected = json(R"({
          "general_app_style_preset": "formal"
        })");
        expected.insert(QStringLiteral("client_format_prefs"),
                        QJsonObject{{QStringLiteral("global"), json(kSeed)}});
        QCOMPARE(compact(context.contextFields()), compact(expected));
        QCOMPARE(compact(context.endOfSpeechFields()),
                 QByteArray(R"({"general_app_style_preset":"formal"})"));

        context.stylesV3 = true;
        QCOMPARE(context.contextFields().value(QStringLiteral("custom_rules_mode")).toString(),
                 QStringLiteral("stacked"));
        QVERIFY(!context.contextFields().contains(QStringLiteral("selected_persona_slug")));
        QVERIFY(!context.endOfSpeechFields().contains(QStringLiteral("custom_rules_mode")));
    }

    void contextBuildsStylePrefsFromFormatRows() {
        const QJsonObject row = json(R"({
          "persona_slug": "custom_pirate", "base_preset": "formal",
          "selected_preset_id": "p1", "selected_preset_ids": ["p1", "formal"],
          "selected_presets": [
            {"preset_id": "p1", "name": "Pirate", "base_preset": "casual", "controls_visible": false,
             "resolved": {"noise_cleanup": 3, "formality": 1, "punctuation_caps": 2, "romanize": false},
             "custom_instructions_compiled": " Talk like a pirate. "},
            {"preset_id": "formal", "name": "Formal", "base_preset": "formal"}],
          "preset_conflict_choices": {"formality": "p1"}, "selected_learned_rule_ids": ["r1"],
          "resolved": {"noise_cleanup": 4, "formality": 3, "punctuation_caps": 1, "romanize": false},
          "custom_instructions_compiled": "Arr.", "app_bundle_ids": ["Discord"]
        })");
        const QJsonObject builtIn = json(R"({"persona_slug": "developer", "base_preset": "formal",
                                             "app_bundle_ids": ["kitty"]})");
        const StyleContext context{{}, {row, builtIn}, {}, false};
        const QJsonObject fields = context.contextFields();
        const QJsonObject prefs = fields.value(QStringLiteral("client_format_prefs")).toObject();
        QCOMPARE(prefs.keys(), QStringList({QStringLiteral("custom_pirate"), QStringLiteral("global")}));
        const QJsonObject expected = json(R"({
          "base_preset": "formal", "active_cosmetic_style_id": "formal", "preset_id": "p1",
          "preset_name": "Pirate", "preset_ids": ["p1", "formal"],
          "preset_stack": [
            {"preset_id": "p1", "name": "Pirate", "base_preset": "casual", "controls_visible": false,
             "is_builtin": false,
             "controls": {"noise_cleanup": 3, "formality": 1, "punctuation_caps": 2, "romanize": false},
             "has_custom_rules": true},
            {"preset_id": "formal", "name": "Formal", "base_preset": "formal", "controls_visible": true,
             "is_builtin": true,
             "controls": {"noise_cleanup": 4, "formality": 4, "punctuation_caps": 4, "romanize": true},
             "has_custom_rules": false}],
          "preset_conflict_choices": {"formality": "p1"}, "selected_learned_rule_ids": ["r1"],
          "noise_cleanup": 4, "formality": 3, "punctuation_caps": 1, "romanize": false,
          "stacked_custom_rules": [
            {"preset_id": "p1", "preset_name": "Pirate", "compiled": "Talk like a pirate."}],
          "custom_instructions_compiled": "Arr."
        })");
        QCOMPARE(compact(prefs.value(QStringLiteral("custom_pirate")).toObject()), compact(expected));
        QCOMPARE(compact(fields.value(QStringLiteral("user_app_assignments")).toObject()),
                 QByteArray(R"({"discord":"custom_pirate"})"));
    }

    void contextAssignmentsFollowTheLiveRefresh() {
        // Format-row ids win. An empty row falls back to the v1 persona list.
        // Snapshot personas and snapshot apps do not write or delete keys.
        const QJsonObject snapshot = json(R"({
          "personas": [
            {"slug": "custom_work", "app_bundle_ids": ["from-snapshot"]},
            {"persona_slug": "custom_pirate", "app_bundle_ids": ["should-not-win"]}
          ],
          "apps": [
            {"bundle_id": "Discord", "persona_slug": "global"},
            {"bundle_id": "extra", "persona_slug": "custom_other"}
          ]
        })");
        const QJsonObject pirate = json(R"({
          "persona_slug": "custom_pirate", "base_preset": "casual",
          "app_bundle_ids": [" Discord "]
        })");
        const QJsonObject work = json(R"({
          "persona_slug": "custom_work", "base_preset": "casual", "app_bundle_ids": []
        })");
        StyleContext context{snapshot, {pirate, work}, {}, false};
        context.personas = QJsonArray{
            json(R"({"persona_slug": "custom_work", "app_bundle_ids": ["Notes", "  ", "KITTY"]})"),
            json(R"({"persona_slug": "custom_pirate", "app_bundle_ids": ["from-v1"]})")};
        QCOMPARE(compact(context.contextFields().value(QStringLiteral("user_app_assignments")).toObject()),
                 QByteArray(R"({"discord":"custom_pirate","kitty":"custom_work","notes":"custom_work"})"));
    }

    void contextIgnoresBundleIdsThatOnlyTheSnapshotHas() {
        const QJsonObject snapshot = json(R"({
          "personas": [
            {"slug": "custom_work", "app_bundle_ids": ["Notes", "KITTY"]}
          ]
        })");
        const QJsonObject work = json(R"({
          "persona_slug": "custom_work", "base_preset": "casual", "app_bundle_ids": []
        })");
        const StyleContext context{snapshot, {work}, {}, false};
        QVERIFY(!context.contextFields().contains(QStringLiteral("user_app_assignments")));
    }

    void contextAssignsBundleIdsFromTheV1PersonaList() {
        const QJsonObject snapshot = json(R"({
          "personas": [
            {"slug": "custom_work", "app_bundle_ids": ["should-not-win"]}
          ]
        })");
        const QJsonObject work = json(R"({
          "persona_slug": "custom_work", "base_preset": "casual", "app_bundle_ids": []
        })");
        StyleContext context{snapshot, {work}, {}, false};
        context.personas = QJsonArray{
            json(R"({"persona_slug": "custom_work", "app_bundle_ids": ["Notes", "  ", "KITTY"]})")};
        QCOMPARE(compact(context.contextFields().value(QStringLiteral("user_app_assignments")).toObject()),
                 QByteArray(R"({"kitty":"custom_work","notes":"custom_work"})"));
    }

    void contextOmitsAnInvalidPreset() {
        for (const char *preset : {"", "Formal", "standard", "custom"}) {
            const StyleContext context{{}, {}, QLatin1String(preset), false};
            QVERIFY(!context.contextFields().contains(QStringLiteral("general_app_style_preset")));
            QVERIFY(context.endOfSpeechFields().isEmpty());
        }
        for (const char *preset : {"verbatim", "casual", "transliteration", "formal"})
            QVERIFY(isValidGeneralAppStylePreset(QLatin1String(preset)));
    }

    // Suggestions

    void suggestionCatalogueIsComplete() {
        const QList<std::pair<QString, QStringList>> expected{
            {"global", {"card_31", "card_30", "card_02", "card_01"}},
            {"developer", {"card_06", "card_08", "card_07", "card_11"}},
            {"work", {"card_13", "card_12", "card_17"}},
            {"personal", {"card_20", "card_18", "card_22"}},
            {"email", {"card_23", "card_25", "card_27"}}};
        for (const auto &[group, ids] : expected) {
            QStringList found;
            const QList<StyleSuggestion> suggestions = styleSuggestions(group);
            for (const StyleSuggestion &suggestion : suggestions) {
                found.append(suggestion.id);
                QVERIFY(!suggestion.shortName.isEmpty() && !suggestion.text.isEmpty());
                QVERIFY(!suggestion.before.isEmpty() && !suggestion.after.isEmpty());
                for (const QString &fragment : suggestion.beforeChanged)
                    QVERIFY2(suggestion.before.contains(fragment), qPrintable(suggestion.id));
                for (const QString &fragment : suggestion.afterChanged)
                    QVERIFY2(suggestion.after.contains(fragment), qPrintable(suggestion.id));
            }
            QCOMPARE(found, ids);
        }
        QVERIFY(styleSuggestions(QStringLiteral("other")).isEmpty());
        QCOMPARE(styleSuggestionById(QStringLiteral("card_02"))->shortName,
                 QStringLiteral("No em dashes"));
        const QVariantList ranges = styleSuggestionCard(*styleSuggestionById(QStringLiteral("card_31")))
                                        .value(QStringLiteral("beforeRanges"))
                                        .toList();
        QCOMPARE(ranges.size(), 3);
        QCOMPARE(ranges.first().toMap().value(QStringLiteral("start")).toInt(), 2);
    }

    // E8

    void rulesNewDraftSavesWithTheOthers() {
        StyleRulesModel model(QStringLiteral("persona"), QStringLiteral("developer"),
                              QStringLiteral("developer"));
        model.load(json(kSnapshot), true);
        QSignalSpy requests(&model, &StyleRulesModel::saveRequested);
        model.beginDraft();
        QCOMPARE(draft(model).value("canSave").toBool(), false);
        QCOMPARE(model.state().value("canAdd").toBool(), false);
        model.updateDraft(QStringLiteral("  No emoji.  "));
        QCOMPARE(draft(model).value("canSave").toBool(), true);
        model.saveDraft();
        QCOMPARE(requests.size(), 1);
        QCOMPARE(compact(requests.takeFirst().first().toJsonObject()),
                 QByteArray(R"({"base_revision":2,"persona_slug":"developer",)"
                            R"("rules":[{"id":"d1","text":"Keep file names exact."},{"text":"No emoji."}],)"
                            R"("scope":"persona"})"));
        QCOMPARE(model.state().value("saving").toBool(), true);
        model.saveSucceeded(json(R"({"rules_revision": 3, "rules": [
            {"id": "d1", "text": "Keep file names exact."}, {"id": "d2", "text": "No emoji."}]})"));
        QCOMPARE(model.state().value("count").toInt(), 2);
        QVERIFY(draft(model).isEmpty());
        QCOMPARE(model.state().value("listMessage").toString(), QString());
    }

    void rulesDuplicateAndScopesAndSavedAsWritten() {
        StyleRulesModel model(QStringLiteral("everywhere"));
        model.load(json(kSnapshot), true);
        QSignalSpy requests(&model, &StyleRulesModel::saveRequested);
        model.beginDraft();
        model.updateDraft(QStringLiteral("Use British spelling. "));
        model.saveDraft();
        QCOMPARE(requests.size(), 0);
        QVERIFY(draft(model).isEmpty());

        model.deleteRule(QStringLiteral("g1"));
        QCOMPARE(compact(requests.takeFirst().first().toJsonObject()),
                 QByteArray(R"({"base_revision":4,"rules":[],"scope":"everywhere"})"));
        model.saveSucceeded(json(R"({"rules": [], "rules_revision": 5, "saved_as_typed": true})"));
        QCOMPARE(model.state().value("count").toInt(), 0);
        QCOMPARE(model.state().value("listMessage").toString(), QStringLiteral("Saved as you wrote it."));
        QCOMPARE(model.state().value("listMessageIsError").toBool(), false);

        StyleRulesModel app(QStringLiteral("app"), QStringLiteral("code"));
        app.load(json(kSnapshot), true);
        QSignalSpy appRequests(&app, &StyleRulesModel::saveRequested);
        app.beginDraft();
        app.updateDraft(QStringLiteral("Terse."));
        app.saveDraft();
        QCOMPARE(app.state().value("readable").toBool(), false);
        QCOMPARE(appRequests.size(), 0);
    }

    void rulesKeepSuggestionIdOnlyWhileTextMatches() {
        const StyleSuggestion *card = styleSuggestionById(QStringLiteral("card_02"));
        QJsonObject snapshot = json(R"({"everywhere": {"rules_revision": 1, "rules": []}})");
        QJsonObject everywhere = snapshot.value("everywhere").toObject();
        everywhere.insert("rules", QJsonArray{QJsonObject{
            {"id", "s1"}, {"text", card->text}, {"suggestion_id", "card_02"}}});
        snapshot.insert("everywhere", everywhere);
        StyleRulesModel model(QStringLiteral("everywhere"), {}, QStringLiteral("global"), -1);
        model.load(snapshot, true);
        QCOMPARE(column(model.state().value("rules"), "title"), QStringList{card->name});
        QCOMPARE(column(model.state().value("suggestions"), "id"),
                 QStringList({"card_31", "card_30", "card_01"}));

        QSignalSpy requests(&model, &StyleRulesModel::saveRequested);
        model.beginDraft(QStringLiteral("s1"));
        model.updateDraft(card->text + QStringLiteral(" Always."));
        model.saveDraft();
        const QJsonObject sent = requests.takeFirst().first().toJsonObject()
                                     .value("rules").toArray().first().toObject();
        QVERIFY(!sent.contains("suggestion_id"));
        QCOMPARE(sent.value("id").toString(), QStringLiteral("s1"));
    }

    void rulesAddSuggestion() {
        StyleRulesModel model(QStringLiteral("persona"), QStringLiteral("developer"),
                              QStringLiteral("developer"));
        model.load(json(kSnapshot), true);
        QCOMPARE(model.state().value("suggestions").toList().size(), 3);
        QSignalSpy requests(&model, &StyleRulesModel::saveRequested);
        model.addSuggestion(QStringLiteral("card_06"));
        QCOMPARE(model.state().value("addingSuggestion").toString(), QStringLiteral("card_06"));
        QCOMPARE(model.state().value("canAddSuggestion").toBool(), false);
        const QJsonArray rules = requests.takeFirst().first().toJsonObject().value("rules").toArray();
        QCOMPARE(rules.last().toObject().value("suggestion_id").toString(), QStringLiteral("card_06"));
        model.saveFailed(503);
        QCOMPARE(model.state().value("addingSuggestion").toString(), QString());
        QCOMPARE(model.state().value("listMessage").toString(),
                 QStringLiteral("Couldn't save right now. Please try again in a moment."));
    }

    void rulesEnforceLimits() {
        QJsonArray rules;
        for (int i = 0; i < 6; ++i)
            rules.append(QJsonObject{{"id", QString::number(i)}, {"text", QStringLiteral("Rule %1").arg(i)}});
        const QJsonObject snapshot{{"everywhere", QJsonObject{{"rules", rules}, {"rules_revision", 1}}}};
        StyleRulesModel model(QStringLiteral("everywhere"), {}, QStringLiteral("global"), -1);
        model.load(snapshot, true);
        QCOMPARE(model.state().value("atLimit").toBool(), true);
        QCOMPARE(model.state().value("canAdd").toBool(), false);
        QCOMPARE(model.state().value("canAddSuggestion").toBool(), false);
        QSignalSpy requests(&model, &StyleRulesModel::saveRequested);
        model.addSuggestion(QStringLiteral("card_02"));
        QCOMPARE(requests.size(), 0);
        QCOMPARE(model.state().value("listMessage").toString(),
                 QStringLiteral("You can have up to 6 custom rules here. Remove one to add another."));

        model.beginDraft(QStringLiteral("0"));
        model.updateDraft(QString(750, QLatin1Char('a')));
        QCOMPARE(draft(model).value("canSave").toBool(), true);
        model.updateDraft(QString(751, QLatin1Char('a')));
        QCOMPARE(draft(model).value("canSave").toBool(), false);
        QCOMPARE(draft(model).value("message").toString(),
                 QStringLiteral("This rule is too long. Keep each rule under 750 characters."));
        // Characters are code points, as in Windows.
        QString emoji;
        for (int i = 0; i < 750; ++i)
            emoji += QStringLiteral("\U0001F600");
        model.updateDraft(emoji);
        QCOMPARE(draft(model).value("canSave").toBool(), true);
    }

    void rulesStaleSnapshotCannotWrite() {
        StyleRulesModel model(QStringLiteral("everywhere"));
        model.load(json(kSnapshot), false);
        QCOMPARE(model.state().value("canAdd").toBool(), false);
        QCOMPARE(model.state().value("locked").toBool(), true);
        model.beginDraft();
        model.updateDraft(QStringLiteral("x"));
        QSignalSpy requests(&model, &StyleRulesModel::saveRequested);
        model.saveDraft();
        QCOMPARE(requests.size(), 0);
        QCOMPARE(draft(model).value("message").toString(),
                 QStringLiteral("Your styles are still loading. Try again in a moment."));
    }

    void rulesFailureCopy_data() {
        QTest::addColumn<int>("status");
        QTest::addColumn<QByteArray>("body");
        QTest::addColumn<bool>("offline");
        QTest::addColumn<QString>("message");
        QTest::addColumn<bool>("refresh");
        const auto row = [](const char *name, int status, const char *body, const char *message,
                            bool refresh, bool offline = false) {
            QTest::newRow(name) << status << QByteArray(body) << offline
                                << QString::fromUtf8(message) << refresh;
        };
        row("too long", 413, R"({"error":"rules_too_long"})",
            "This rule is too long. Keep each rule under 750 characters.", false);
        row("too many", 413, R"({"error":"too_many_rules"})",
            "You can have up to 6 custom rules here. Remove one to add another.", false);
        row("scope", 413, R"({"error":"rules_scope_too_long"})",
            "These rules are too long together. Remove or shorten some and save again.", false);
        row("stack message", 413, R"({"error":"rules_stack_too_long","message":"Too much."})",
            "Too much.", false);
        row("stack", 413, R"({"error":"rules_stack_too_long"})",
            "These rules are too long together. Shorten this rule or remove another.", false);
        row("validation", 503, R"({"error":"rule_validation_unavailable"})",
            "Couldn't save right now. Please try again in a moment.", false);
        row("request timeout", 408, "", "Couldn't save right now. Please try again in a moment.", false);
        row("offline", 0, "",
            "We couldn't confirm this saved. You're offline. Connect to the internet and try again. "
            "We'll show your rules as they are.", true, true);
        row("unreachable", 0, "",
            "We couldn't confirm this saved. We couldn't connect. Check your internet and try again. "
            "We'll show your rules as they are.", true);
        row("server", 500, "",
            "We couldn't confirm this saved. We had a problem on our side. Try again in a moment. "
            "We'll show your rules as they are.", true);
        row("session", 401, "", "You were signed out, so this didn't save. Sign in and try again.", false);
        row("route", 404, "", "Styles aren't available yet. Try again later.", false);
        row("gone", 404, R"({"error":"persona_not_found"})",
            "That style was removed, so we refreshed your styles. Pick another one.", true);
        row("refused", 422, R"({"error":"rule_rejected"})",
            "We couldn't save your rules. Your saved rules haven't changed. We refreshed your styles, "
            "so try again.", true);
    }

    void rulesFailureCopy() {
        QFETCH(int, status);
        QFETCH(QByteArray, body);
        QFETCH(bool, offline);
        QFETCH(QString, message);
        QFETCH(bool, refresh);
        StyleRulesModel model(QStringLiteral("everywhere"));
        model.load(json(kSnapshot), true);
        QSignalSpy refreshes(&model, &StyleRulesModel::refreshNeeded);
        model.beginDraft();
        model.updateDraft(QStringLiteral("No emoji."));
        model.saveDraft();
        model.saveFailed(status, body, offline);
        QCOMPARE(draft(model).value("message").toString(), message);
        QCOMPARE(draft(model).value("text").toString(), QStringLiteral("No emoji."));
        QCOMPARE(model.state().value("saving").toBool(), false);
        QCOMPARE(refreshes.size(), refresh ? 1 : 0);
    }

    void rulesRefusalMarksTheNamedParts() {
        StyleRulesModel model(QStringLiteral("everywhere"));
        model.load(json(kSnapshot), true);
        model.beginDraft();
        model.updateDraft(QStringLiteral("Reply to every email"));
        model.saveDraft();
        model.saveFailed(422, R"({"error":"rule_unsafe","rule_index":1,"unsafe_parts":[{"text":"reply to"}]})");
        QCOMPARE(draft(model).value("message").toString(),
                 QStringLiteral("This rule was flagged as unsafe. Rules can only describe how your text "
                                "should look, not ask Kivi to do something. Edit and try saving again."));
        const QVariantMap range = draft(model).value("unsafeRanges").toList().value(0).toMap();
        QCOMPARE(range.value("start").toInt(), 0);
        QCOMPARE(range.value("length").toInt(), 8);
        QCOMPARE(draft(model).value("help").toString(), QStringLiteral("Kivi can't use \"Reply to\"."));

        model.updateDraft(QStringLiteral("Say hello"));
        QVERIFY(draft(model).value("unsafeRanges").toList().isEmpty());
        QCOMPARE(draft(model).value("message").toString(), QString());

        model.saveDraft();
        model.saveFailed(422, R"({"error":"rule_not_a_rule","not_rule_parts":[{"text":"absent"}]})");
        QCOMPARE(draft(model).value("message").toString(),
                 QStringLiteral("Kivi can't use this rule. A custom rule should tell Kivi how your text "
                                "should look in specific scenarios."));
        QCOMPARE(draft(model).value("notRuleRanges").toList().value(0).toMap().value("length").toInt(), 9);
        QCOMPARE(draft(model).value("help").toString(), QStringLiteral("Not a rule: \"Say hello\"."));
    }

    void rulesChangedOnAnotherDevice() {
        StyleRulesModel model(QStringLiteral("everywhere"));
        model.load(json(kSnapshot), true);
        model.beginDraft(QStringLiteral("g1"));
        model.updateDraft(QStringLiteral("Use American spelling."));
        model.saveDraft();
        model.saveFailed(409, R"({"error":"rules_changed","rules_revision":7,
            "rules":[{"id":"g1","text":"Use Indian spelling."}]})");
        QCOMPARE(draft(model).value("changedElsewhere").toString(), QStringLiteral("Use Indian spelling."));
        QCOMPARE(draft(model).value("message").toString(),
                 QStringLiteral("These rules changed on another device, so this didn't save. Here they "
                                "are now; try again."));
        QSignalSpy requests(&model, &StyleRulesModel::saveRequested);
        model.saveDraft();
        QCOMPARE(requests.takeFirst().first().toJsonObject().value("base_revision").toInt(), 7);
        model.saveFailed(409, R"({"error":"rules_changed","rules_revision":8,"rules":[]})");
        QCOMPARE(draft(model).value("ruleId").toString(), QString());
        QCOMPARE(draft(model).value("message").toString(),
                 QStringLiteral("Deleted on another device. Save to add it as a new rule."));
        QCOMPARE(draft(model).value("messageIsError").toBool(), false);
    }

    void rulesDeletedUnderTheEditor() {
        StyleRulesModel model(QStringLiteral("everywhere"));
        model.load(json(kSnapshot), true);
        model.beginDraft(QStringLiteral("g1"));
        model.updateDraft(QStringLiteral("Changed."));
        model.load(json(R"({"everywhere": {"rules": [], "rules_revision": 5}})"), true);
        QSignalSpy requests(&model, &StyleRulesModel::saveRequested);
        model.saveDraft();
        QCOMPARE(requests.size(), 0);
        QCOMPARE(draft(model).value("ruleId").toString(), QString());
        QCOMPARE(draft(model).value("message").toString(),
                 QStringLiteral("Deleted on another device. Save to add it as a new rule."));
        model.saveDraft();
        QCOMPARE(requests.size(), 1);
    }

    void rulesQueuedRequestIsDroppedAfterAChange() {
        StyleRulesModel model(QStringLiteral("everywhere"));
        model.load(json(kSnapshot), true);
        model.deleteRule(QStringLiteral("g1"));
        QVERIFY(model.confirmSend());
        model.load(json(R"({"everywhere": {"rules": [], "rules_revision": 5}})"), true);
        QVERIFY(!model.confirmSend());
        QCOMPARE(model.state().value("saving").toBool(), false);
        QCOMPARE(model.state().value("listMessage").toString(),
                 QStringLiteral("These rules changed on another device, so this didn't save. Here they "
                                "are now; try again."));
    }

    void rulesWarnings() {
        const QJsonObject snapshot = json(R"({"everywhere": {"rules_revision": 1, "rules": [
          {"id": "a", "text": "a", "dropped": [{"reason": "answer"}]},
          {"id": "b", "text": "b", "dropped": [{"reason": "Internals"}]},
          {"id": "c", "text": "c", "dropped": [{"reason": "wrapper"}]},
          {"id": "d", "text": "d", "dropped": [{"reason": "abuse"}]},
          {"id": "e", "text": "e", "dropped": [{"reason": "new"}]},
          {"id": "f", "text": "f", "origin": "legacy", "dropped": [{"text": "zzz", "reason": "abuse"}]},
          {"id": "g", "text": "g", "not_applied": true},
          {"id": "h", "text": "h", "applied": false}]}})");
        StyleRulesModel model(QStringLiteral("everywhere"));
        model.load(snapshot, true);
        QCOMPARE(column(model.state().value("rules"), "warning"),
                 QStringList({"Kivi won't apply this. It writes down what you say and can't answer it.",
                              "Kivi won't apply this. It can't share or change how it works inside.",
                              "Kivi won't apply this. It pastes only your words, so it can't add code "
                              "blocks, labels or notes.",
                              "Kivi won't apply this. It won't add slurs, threats or abuse aimed at people.",
                              "Kivi won't apply this.", ""}));
    }

    void rulesInheritedToggles() {
        StyleRulesModel model(QStringLiteral("app"), QStringLiteral("code"));
        QJsonObject snapshot = json(kSnapshot);
        QJsonArray apps = snapshot.value("apps").toArray();
        QJsonObject code = apps.at(0).toObject();
        code.insert("rules", QJsonArray());
        code.insert("rules_revision", 6);
        apps.replace(0, code);
        snapshot.insert("apps", apps);
        model.load(snapshot, true);
        QCOMPARE(column(model.state().value("voiceRules"), "id"), QStringList{"d1"});
        QCOMPARE(column(model.state().value("globalRules"), "id"), QStringList{"g1"});

        QSignalSpy requests(&model, &StyleRulesModel::saveRequested);
        model.setInheritedRule(QStringLiteral("d1"), false);
        QCOMPARE(compact(requests.takeFirst().first().toJsonObject()),
                 QByteArray(R"({"base_revision":6,"bundle_id":"code","excluded_rule_ids":["d1"],)"
                            R"("rules":[],"scope":"app"})"));
        const auto on = [&model] {
            return model.state().value("voiceRules").toList().value(0).toMap().value("on").toBool();
        };
        QVERIFY(!on());
        model.saveFailed(500);
        QVERIFY(on());
        QCOMPARE(column(model.state().value("voiceRules"), "error"),
                 QStringList{"We couldn't confirm this saved. We had a problem on our side. Try again "
                             "in a moment. We'll show your rules as they are."});
        model.setInheritedRule(QStringLiteral("d1"), false);
        model.saveSucceeded(json(R"({"rules": [], "rules_revision": 7})"));
        QVERIFY(!on());
    }

    // E7

    void failureKinds() {
        QCOMPARE(styleFailureKind(404, R"({"error":"Not Found"})", false), StyleFailure::RouteMissing);
        QCOMPARE(styleFailureKind(404, "<html>", false), StyleFailure::RouteMissing);
        QCOMPARE(styleFailureKind(429, {}, false), StyleFailure::Server);
        QCOMPARE(styleFailureKind(409, {}, false), StyleFailure::Refused);
        QCOMPARE(styleVoiceTitle(styleVoice("Sales & Support", false)), QStringLiteral("Work messaging"));
        QCOMPARE(styleVoice("Writing", false), QStringLiteral("other"));
        QCOMPARE(styleVoice("Developer", true), QStringLiteral("other"));
    }

    void appKeysFoldAcrossPlatforms() {
        QCOMPARE(styleAppKey("com.slack"), QStringLiteral("slack"));
        QCOMPARE(styleAppKey("Slack.exe"), QStringLiteral("slack"));
        QCOMPARE(styleAppKey("WhatsApp.Root.exe"), QStringLiteral("whatsapp"));
        QCOMPARE(styleAppKey("org.telegram.messenger"), QStringLiteral("telegram"));
        QCOMPARE(styleAppKey("code.desktop"), QStringLiteral("code"));
        QVERIFY(styleAppIsKivi("Kivi"));
        QVERIFY(styleAppIsKivi("ai.sarvam.kivi.linux"));
        QVERIFY(!styleAppIsKivi("kiwi"));
        QCOMPARE(styleAppFallbackName("com.example.notes"), QStringLiteral("Notes"));
    }

    void discoveryReadsDesktopEntries() {
        QTemporaryDir dir;
        const QString user = dir.filePath("user");
        const QString system = dir.filePath("system");
        writeFile(user + "/slack.desktop",
                  entry("Slack", "env BAMF=1 \"/usr/lib/slack/slack\" %U",
                        "StartupWMClass=Slack\nIcon=slack\n[Desktop Action new]\nName=Other\n"));
        writeFile(user + "/masked.desktop", entry("Masked", "masked", "Hidden=true\n"));
        writeFile(system + "/masked.desktop", entry("Masked", "masked"));
        writeFile(system + "/nodisplay.desktop", entry("No Display", "x", "NoDisplay=true\n"));
        writeFile(system + "/link.desktop", "[Desktop Entry]\nType=Link\nName=Link\n");
        writeFile(system + "/kivi.desktop", entry("Kivi", "kivi"));
        writeFile(system + "/pwa.desktop", entry("Web App", "chrome --app-id=abc"));
        writeFile(system + "/un.desktop", entry("Uninstall Thing", "thing"));
        writeFile(system + "/com.slack.Slack.desktop",
                  entry("Slack (Flatpak)", "flatpak run com.slack.Slack", "StartupWMClass=slack\n"));
        writeFile(system + "/kde/okular.desktop", entry("Okular", "okular %f"));

        const QList<StyleInstalledApp> apps = styleInstalledApps({user, system});
        QCOMPARE(apps.size(), 2);
        QCOMPARE(apps[0].name, QStringLiteral("Okular"));
        QCOMPARE(apps[0].id, QStringLiteral("kde-okular"));
        QCOMPARE(apps[1].id, QStringLiteral("slack"));
        QCOMPARE(apps[1].name, QStringLiteral("Slack"));
        QCOMPARE(apps[1].icon, QStringLiteral("slack"));
        QCOMPARE(apps[1].program, QStringLiteral("slack"));
        QCOMPARE(styleRunningApps(apps, {"Slack", "foot"}).size(), 1);

        // Among entries for one app the shorter name wins, wherever it is.
        writeFile(user + "/zed-nightly.desktop",
                  entry("Zed Nightly", "zed", "StartupWMClass=zed\n"));
        writeFile(system + "/zed.desktop", entry("Zed", "zed", "StartupWMClass=zed\n"));
        const QList<StyleInstalledApp> again = styleInstalledApps({user, system});
        QCOMPARE(again.size(), 3);
        QCOMPARE(again.last().name, QStringLiteral("Zed"));
    }

    void discoveryListsADesktopFileThrough1048576Bytes() {
        QTemporaryDir dir;
        writeFile(dir.filePath("empty.desktop"), QByteArray());
        const auto sized = [&dir](const char *name, const char *program, int bytes) {
            const QByteArray body = entry(name, program);
            writeFile(dir.filePath(QString::fromLatin1(name).toLower() + QStringLiteral(".desktop")),
                      body + QByteArray(bytes - body.size(), ' '));
        };
        sized("Ok", "ok", 524288);
        sized("Mid", "mid", 524289);
        sized("Cap", "cap", 1048576);
        sized("Over", "over", 1048577);

        const QList<StyleInstalledApp> apps = styleInstalledApps({dir.path()});
        QStringList names;
        for (const StyleInstalledApp &app : apps)
            names.append(app.name);
        QCOMPARE(names, QStringList({QStringLiteral("Cap"), QStringLiteral("Mid"),
                                     QStringLiteral("Ok")}));
    }

    void chosenFileMustBeAnApp() {
        QTemporaryDir dir;
        writeFile(dir.filePath("slack"), "#!/bin/sh\n", true);
        writeFile(dir.filePath("tool.sh"), "#!/bin/sh\n", true);
        writeFile(dir.filePath("kivi"), "#!/bin/sh\n", true);
        writeFile(dir.filePath("notes.txt"), "text");
        writeFile(dir.filePath("org.example.Draw.desktop"), entry("Draw", "draw"));
        writeFile(dir.filePath("bad.desktop"), "nothing");
        const QList<StyleInstalledApp> installed = fixtureApps();

        QCOMPARE(styleChosenApp(dir.filePath("slack"), installed)->name, QStringLiteral("Slack"));
        QCOMPARE(styleChosenApp(dir.filePath("tool.sh"), installed)->id, QStringLiteral("tool.sh"));
        QCOMPARE(styleChosenApp(dir.filePath("tool.sh"), installed)->name, QStringLiteral("Tool"));
        QCOMPARE(styleChosenApp(dir.filePath("org.example.Draw.desktop"), installed)->name,
                 QStringLiteral("Draw"));
        for (const char *name : {"kivi", "notes.txt", "bad.desktop", "missing"})
            QVERIFY2(!styleChosenApp(dir.filePath(name), installed), name);

        StyleAppsModel model(QStringLiteral("developer"), installed);
        model.load(json(kSnapshot), true);
        QSignalSpy notices(&model, &StyleAppsModel::notice);
        QSignalSpy requests(&model, &StyleAppsModel::assignRequested);
        model.chooseFile(dir.filePath("notes.txt"));
        QCOMPARE(notices.takeFirst().first().toString(), QStringLiteral("We couldn't add Notes."));
        model.chooseFile(dir.filePath("slack"));
        QCOMPARE(requests.takeFirst(),
                 QList<QVariant>({QStringLiteral("Slack"), QStringLiteral("developer"),
                                  QStringLiteral("work")}));
    }

    void appsPanelSplitsAndCaptions() {
        StyleAppsModel model(QStringLiteral("developer"), fixtureApps());
        model.load(json(kSnapshot), true);
        const QVariantMap state = model.state();
        QCOMPARE(state.value("voiceTitle").toString(), QStringLiteral("Developer"));
        QCOMPARE(column(state.value("added"), "name"), QStringList{"Code"});
        QCOMPARE(column(state.value("added"), "action"), QStringList{"Remove"});
        QCOMPARE(column(state.value("added"), "caption"), QStringList{"Has its own tone"});
        QCOMPARE(column(state.value("others"), "name"),
                 QStringList({"Claude", "Firefox", "GIMP", "Mailer", "Slack"}));
        QCOMPARE(rowNamed(state.value("others"), "Slack").value("action").toString(),
                 QStringLiteral("Move here"));
        QCOMPARE(rowNamed(state.value("others"), "Slack").value("caption").toString(),
                 QStringLiteral("In Work messaging"));
        // A suggested placement and an app on Other apps are plain additions.
        for (const char *name : {"Mailer", "Firefox", "GIMP"}) {
            QCOMPARE(rowNamed(state.value("others"), name).value("action").toString(), QStringLiteral("Add"));
            QCOMPARE(rowNamed(state.value("others"), name).value("caption").toString(), QString());
        }

        StyleAppsModel other(QStringLiteral("global"), fixtureApps());
        other.load(json(kSnapshot), true);
        QCOMPARE(column(other.state().value("added"), "action"), QStringList{""});
    }

    void appsPanelSearches() {
        StyleAppsModel model(QStringLiteral("developer"), fixtureApps());
        model.load(json(kSnapshot), true);
        QVariantMap state = model.state();
        QCOMPARE(state.value("addedTitle").toString(), QStringLiteral("In Developer"));
        QCOMPARE(state.value("othersTitle").toString(), QStringLiteral("On this PC"));
        QCOMPARE(state.value("chooseTitle").toString(), QStringLiteral("Add to Developer"));
        QCOMPARE(state.value("addedCount").toInt(), 1);
        QCOMPARE(state.value("othersCount").toInt(), 5);
        QCOMPARE(state.value("noMatch").toString(), QString());

        QSignalSpy changes(&model, &StyleAppsModel::changed);
        model.setSearch(QStringLiteral("  GIM "));
        state = model.state();
        QCOMPARE(changes.size(), 1);
        QCOMPARE(state.value("othersTitle").toString(), QStringLiteral("Add from this PC"));
        QCOMPARE(state.value("addedCount").toInt(), 0);
        QCOMPARE(column(state.value("others"), "name"), QStringList{"GIMP"});

        model.setSearch(QStringLiteral("zzz"));
        QCOMPARE(model.state().value("noMatch").toString(), QStringLiteral("No apps match “zzz”."));
    }

    void appsPanelMatchesRecordsByExactId() {
        // As on Windows, an app the server knows under another id is assigned
        // under the installed id, as a new record.
        const QJsonObject snapshot = json(R"({
          "everywhere": {"rules": []},
          "personas": [{"slug": "global", "is_global": true},
                       {"slug": "developer", "display_name": "Developer"},
                       {"slug": "work", "display_name": "Work Messaging"}],
          "apps": [{"bundle_id": "slack.exe", "persona_slug": "work"},
                   {"bundle_id": "low", "name": "Alpha", "persona_slug": "developer", "use_count": 1},
                   {"bundle_id": "high", "name": "Zulu", "persona_slug": "developer", "use_count": 8}]
        })");
        StyleAppsModel model(QStringLiteral("developer"), fixtureApps());
        model.load(snapshot, true);
        QCOMPARE(column(model.state().value("added"), "name"), QStringList({"Zulu", "Alpha"}));
        QCOMPARE(rowNamed(model.state().value("others"), "Slack").value("action").toString(),
                 QStringLiteral("Move here"));
        QSignalSpy requests(&model, &StyleAppsModel::assignRequested);
        QSignalSpy refreshes(&model, &StyleAppsModel::refreshNeeded);
        model.add(QStringLiteral("slack"));
        QCOMPARE(requests.takeFirst(), QList<QVariant>({"slack", "developer", "global"}));
        model.assigned(QStringLiteral("slack"), QStringLiteral("developer"));
        QCOMPARE(refreshes.size(), 1);
    }

    void appsPanelAssigns() {
        StyleAppsModel model(QStringLiteral("developer"), fixtureApps());
        model.load(json(kSnapshot), true);
        QSignalSpy requests(&model, &StyleAppsModel::assignRequested);
        QSignalSpy refreshes(&model, &StyleAppsModel::refreshNeeded);

        model.add(QStringLiteral("Slack"));
        QCOMPARE(requests.takeFirst(),
                 QList<QVariant>({"Slack", "developer", "work"}));
        QVERIFY(rowNamed(model.state().value("others"), "Slack").value("assigning").toBool());
        model.assignFailed(QStringLiteral("Slack"), 409,
                           R"({"error":"app_assignment_changed","owner_slug":"email"})");
        QCOMPARE(rowNamed(model.state().value("others"), "Slack").value("error").toString(),
                 QStringLiteral("We couldn't move Slack because it was moved to \"email\" on another "
                                "device. We refreshed your styles, so try again."));
        QCOMPARE(refreshes.size(), 1);

        model.add(QStringLiteral("gimp"));
        QCOMPARE(requests.takeFirst(), QList<QVariant>({"gimp", "developer", "global"}));
        QCOMPARE(rowNamed(model.state().value("others"), "Slack").value("error").toString(), QString());
        model.assignFailed(QStringLiteral("gimp"), 500);
        QCOMPARE(rowNamed(model.state().value("others"), "GIMP").value("error").toString(),
                 QStringLiteral("We couldn't add GIMP. We had a problem on our side. Try again in a moment."));

        model.clearError();
        QCOMPARE(rowNamed(model.state().value("others"), "GIMP").value("error").toString(), QString());

        model.add(QStringLiteral("gimp"));
        model.assigned(QStringLiteral("gimp"), QStringLiteral("developer"));
        QCOMPARE(column(model.state().value("added"), "name"), QStringList({"Code", "GIMP"}));
        requests.clear();

        model.remove(QStringLiteral("code"));
        QCOMPARE(requests.takeFirst(), QList<QVariant>({"code", "global", "developer"}));
        model.assigned(QStringLiteral("code"), QStringLiteral("global"));
        QCOMPARE(column(model.state().value("added"), "name"), QStringList{"GIMP"});

        model.load(json(kSnapshot), false);
        model.add(QStringLiteral("gimp"));
        QCOMPARE(requests.size(), 0);
    }

    void removedAppLeavesThePickerUnlessPinned() {
        const QJsonObject snapshot = json(R"({
          "personas": [
            {"slug": "global", "display_name": "Other Apps", "is_global": true},
            {"slug": "developer", "display_name": "Developer"}
          ],
          "apps": [
            {"bundle_id": "idle", "name": "Idle", "persona_slug": "global",
             "placement": "assigned", "use_count": 0},
            {"bundle_id": "kept", "name": "Kept", "persona_slug": "global", "use_count": 0,
             "override": {"card": "formal"}},
            {"bundle_id": "used", "name": "Used", "persona_slug": "global", "use_count": 1},
            {"bundle_id": "hint", "name": "Hint", "persona_slug": "global",
             "placement": "suggested", "use_count": 0},
            {"bundle_id": "fresh", "name": "Fresh", "persona_slug": "developer",
             "placement": "assigned", "use_count": 0}
          ]
        })");
        StyleAppsModel developer(QStringLiteral("developer"), fixtureApps());
        developer.load(snapshot, true);
        const QStringList shown = column(developer.state().value("added"), "name")
                                  + column(developer.state().value("others"), "name");
        QVERIFY(!shown.contains(QStringLiteral("Idle")));
        QVERIFY(shown.contains(QStringLiteral("Kept")));
        QVERIFY(shown.contains(QStringLiteral("Used")));
        QVERIFY(shown.contains(QStringLiteral("Hint")));
        QVERIFY(shown.contains(QStringLiteral("Fresh")));

        developer.remove(QStringLiteral("fresh"));
        developer.assigned(QStringLiteral("fresh"), QStringLiteral("global"));
        const QStringList afterRemove = column(developer.state().value("added"), "name")
                                        + column(developer.state().value("others"), "name");
        QVERIFY(!afterRemove.contains(QStringLiteral("Fresh")));

        StyleAppsModel global(QStringLiteral("global"), fixtureApps());
        global.load(snapshot, true);
        global.add(QStringLiteral("gimp"));
        global.assigned(QStringLiteral("gimp"), QStringLiteral("global"));
        const QJsonObject released = json(R"({
          "personas": [{"slug": "global", "is_global": true, "display_name": "Other Apps"}],
          "apps": [{"bundle_id": "gimp", "name": "GIMP", "persona_slug": "global",
                    "placement": "assigned", "use_count": 0}]
        })");
        global.load(released, true);
        QCOMPARE(column(global.state().value("added"), "name"), QStringList{QStringLiteral("GIMP")});
    }

    void pinsAreSharedByModelsWithTheSameCachePath() {
        QTemporaryDir dir;
        const QString cache = dir.filePath(QStringLiteral("cache"));
        const QJsonObject voices = json(R"({
          "personas": [
            {"slug": "global", "display_name": "Other Apps", "is_global": true},
            {"slug": "developer", "display_name": "Developer"}
          ]
        })");
        StyleAppsModel first(QStringLiteral("global"), fixtureApps(), cache);
        first.load(voices, true);
        first.add(QStringLiteral("gimp"));
        first.assigned(QStringLiteral("gimp"), QStringLiteral("global"));

        QFile written(cache + QStringLiteral(".pinned"));
        QVERIFY(written.open(QIODevice::ReadOnly));
        const QJsonDocument document = QJsonDocument::fromJson(written.readAll());
        QVERIFY(document.isArray());
        QCOMPARE(document.array().first().toString(), QStringLiteral("gimp"));
        QVERIFY(!QFile::exists(cache + QStringLiteral(".pinned.tmp")));

        const QJsonObject released = json(R"({
          "personas": [{"slug": "global", "is_global": true, "display_name": "Other Apps"}],
          "apps": [{"bundle_id": "gimp", "name": "GIMP", "persona_slug": "global",
                    "placement": "assigned", "use_count": 0}]
        })");
        StyleAppsModel second(QStringLiteral("developer"), fixtureApps(), cache);
        second.load(released, true);
        const QStringList shown = column(second.state().value("added"), "name")
                                  + column(second.state().value("others"), "name");
        QVERIFY(shown.contains(QStringLiteral("GIMP")));
    }

    void aPinFileUnder65536BytesIsRead() {
        QTemporaryDir dir;
        const QString cache = dir.filePath(QStringLiteral("cache"));
        const QByteArray body = QByteArrayLiteral("[\"gimp\"]");
        writeFile(cache + QStringLiteral(".pinned"), body + QByteArray(65535 - body.size(), ' '));
        QCOMPARE(QFileInfo(cache + QStringLiteral(".pinned")).size(), 65535);

        StyleAppsModel model(QStringLiteral("global"), fixtureApps(), cache);
        model.load(releasedGimp(), true);
        QCOMPARE(column(model.state().value("added"), "name"), QStringList{QStringLiteral("GIMP")});
    }

    void aPinFileOf65536BytesIsNotRead() {
        QTemporaryDir dir;
        const QString cache = dir.filePath(QStringLiteral("cache"));
        const QByteArray body = QByteArrayLiteral("[\"gimp\"]");
        writeFile(cache + QStringLiteral(".pinned"), body + QByteArray(65536 - body.size(), ' '));
        QCOMPARE(QFileInfo(cache + QStringLiteral(".pinned")).size(), 65536);

        StyleAppsModel model(QStringLiteral("global"), fixtureApps(), cache);
        model.load(releasedGimp(), true);
        QCOMPARE(column(model.state().value("added"), "name"), QStringList());
    }

    void aFailedPinReadLeavesTheSetEmpty() {
        QTemporaryDir dir;
        const QString cache = dir.filePath(QStringLiteral("cache"));
        writeFile(cache + QStringLiteral(".pinned"), "not-json");
        StyleAppsModel model(QStringLiteral("global"), fixtureApps(), cache);
        model.load(releasedGimp(), true);
        QCOMPARE(column(model.state().value("added"), "name"), QStringList());
    }

    void aFailedPinWriteLeavesTheMemorySet() {
        QTemporaryDir dir;
        const QString cache = dir.filePath(QStringLiteral("cache"));
        QVERIFY(QDir().mkpath(cache + QStringLiteral(".pinned")));
        StyleAppsModel model(QStringLiteral("global"), fixtureApps(), cache);
        model.load(json(R"({
          "personas": [{"slug": "global", "display_name": "Other Apps", "is_global": true}]
        })"), true);
        model.add(QStringLiteral("gimp"));
        model.assigned(QStringLiteral("gimp"), QStringLiteral("global"));
        QCOMPARE(column(model.state().value("added"), "name"), QStringList{QStringLiteral("GIMP")});
    }

    void anEmptyCachePathWritesNoPinFile() {
        QTemporaryDir dir;
        const RestoreCurrentDir restore;
        QVERIFY(QDir::setCurrent(dir.path()));
        StyleAppsModel model(QStringLiteral("global"), fixtureApps());
        model.load(json(R"({
          "personas": [{"slug": "global", "display_name": "Other Apps", "is_global": true}]
        })"), true);
        model.add(QStringLiteral("gimp"));
        model.assigned(QStringLiteral("gimp"), QStringLiteral("global"));
        QCOMPARE(QDir(dir.path()).entryList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden),
                 QStringList());
        model.load(releasedGimp(), true);
        QCOMPARE(column(model.state().value("added"), "name"), QStringList{QStringLiteral("GIMP")});
        Q_UNUSED(restore);
    }

private:
    static QVariantMap draft(const StyleRulesModel &model) {
        return model.state().value(QStringLiteral("draft")).toMap();
    }
};

QTEST_GUILESS_MAIN(StylesFeatureTests)
#include "styles_feature_tests.moc"
