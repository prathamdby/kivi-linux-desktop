#include "account/style_context.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QtTest>

using namespace Qt::StringLiterals;
using namespace kivi::account;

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

} // namespace

class AccountStyleContextTests : public QObject {
    Q_OBJECT

private slots:
    void contextWithoutSnapshotSendsOnlyTheSeed() {
        const StyleContext context;
        const QJsonObject expected{{u"client_format_prefs"_s, QJsonObject{{u"global"_s, json(kSeed)}}}};
        QCOMPARE(compact(context.contextFields()), compact(expected));
        QVERIFY(context.endOfSpeechFields().isEmpty());
    }

    void contextSendsAssignmentsFromTheSnapshot() {
        StyleContext context{json(kSnapshot), {}, u"formal"_s, false, {}};
        QJsonObject expected = json(R"({"general_app_style_preset": "formal"})");
        expected.insert(u"client_format_prefs"_s, QJsonObject{{u"global"_s, json(kSeed)}});
        QCOMPARE(compact(context.contextFields()), compact(expected));
        QCOMPARE(compact(context.endOfSpeechFields()),
                 QByteArray(R"({"general_app_style_preset":"formal"})"));

        context.stylesV3 = true;
        QCOMPARE(context.contextFields().value(u"custom_rules_mode"_s).toString(), u"stacked"_s);
        QVERIFY(!context.contextFields().contains(u"selected_persona_slug"_s));
        QVERIFY(!context.endOfSpeechFields().contains(u"custom_rules_mode"_s));
        QVERIFY(!context.endOfSpeechFields().contains(u"selected_persona_slug"_s));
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
        const StyleContext context{{}, {row, builtIn}, {}, false, {}};
        const QJsonObject fields = context.contextFields();
        const QJsonObject prefs = fields.value(u"client_format_prefs"_s).toObject();
        QCOMPARE(prefs.keys(), QStringList({u"custom_pirate"_s, u"global"_s}));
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
        QCOMPARE(compact(prefs.value(u"custom_pirate"_s).toObject()), compact(expected));
        QCOMPARE(compact(fields.value(u"user_app_assignments"_s).toObject()),
                 QByteArray(R"({"discord":"custom_pirate"})"));
    }

    void contextAssignmentsFollowTheLiveRefresh() {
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
        StyleContext context{snapshot, {pirate, work}, {}, false, {}};
        context.personas = QJsonArray{
            json(R"({"persona_slug": "custom_work", "app_bundle_ids": ["Notes", "  ", "KITTY"]})"),
            json(R"({"persona_slug": "custom_pirate", "app_bundle_ids": ["from-v1"]})")};
        QCOMPARE(compact(context.contextFields().value(u"user_app_assignments"_s).toObject()),
                 QByteArray(R"({"discord":"custom_pirate","kitty":"custom_work","notes":"custom_work"})"));
    }

    void contextIgnoresBundleIdsThatOnlyTheSnapshotHas() {
        const QJsonObject snapshot = json(R"({
          "personas": [{"slug": "custom_work", "app_bundle_ids": ["Notes", "KITTY"]}]
        })");
        const QJsonObject work = json(R"({
          "persona_slug": "custom_work", "base_preset": "casual", "app_bundle_ids": []
        })");
        const StyleContext context{snapshot, {work}, {}, false, {}};
        QVERIFY(!context.contextFields().contains(u"user_app_assignments"_s));
    }

    void contextAssignsBundleIdsFromTheV1PersonaList() {
        const QJsonObject snapshot = json(R"({
          "personas": [{"slug": "custom_work", "app_bundle_ids": ["should-not-win"]}]
        })");
        const QJsonObject work = json(R"({
          "persona_slug": "custom_work", "base_preset": "casual", "app_bundle_ids": []
        })");
        StyleContext context{snapshot, {work}, {}, false, {}};
        context.personas = QJsonArray{
            json(R"({"persona_slug": "custom_work", "app_bundle_ids": ["Notes", "  ", "KITTY"]})")};
        QCOMPARE(compact(context.contextFields().value(u"user_app_assignments"_s).toObject()),
                 QByteArray(R"({"kitty":"custom_work","notes":"custom_work"})"));
    }

    void contextOmitsAnInvalidPreset() {
        for (const char *preset : {"", "Formal", "standard", "custom"}) {
            const StyleContext context{{}, {}, QLatin1String(preset), false, {}};
            QVERIFY(!context.contextFields().contains(u"general_app_style_preset"_s));
            QVERIFY(context.endOfSpeechFields().isEmpty());
        }
        for (const char *preset : {"verbatim", "casual", "transliteration", "formal"})
            QVERIFY(isValidGeneralAppStylePreset(QLatin1String(preset)));
    }
};

QTEST_GUILESS_MAIN(AccountStyleContextTests)
#include "account_style_context_tests.moc"
