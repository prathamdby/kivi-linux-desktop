#include "account/style_context.h"

#include "core/style_names.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QLocale>
#include <QStringList>

#include <optional>

using namespace Qt::StringLiterals;

namespace kivi::account {

namespace {

bool isUserVisibleStyleScope(const QString &slug) {
    return slug == u"global"_s || slug.startsWith(u"custom_"_s);
}

QString stringOr(const QJsonObject &object, const char *key, const QString &fallback) {
    const QJsonValue value = object.value(QLatin1String(key));
    return value.isString() ? value.toString() : fallback;
}

int intOr(const QJsonObject &object, const char *key, int fallback) {
    const QJsonValue value = object.value(QLatin1String(key));
    return value.isDouble() ? static_cast<int>(value.toDouble()) : fallback;
}

bool boolOr(const QJsonObject &object, const char *key, bool fallback) {
    return object.value(QLatin1String(key)).toBool(fallback);
}

QStringList strings(const QJsonValue &value) {
    QStringList result;
    for (const QJsonValue &entry : value.toArray()) {
        if (entry.isString())
            result.append(entry.toString());
    }
    return result;
}

struct Controls {
    int noiseCleanup = 2;
    int formality = 2;
    int punctuationCaps = 2;
    bool romanize = true;

    QJsonObject toJson() const {
        return {{u"noise_cleanup"_s, noiseCleanup},
                {u"formality"_s, formality},
                {u"punctuation_caps"_s, punctuationCaps},
                {u"romanize"_s, romanize}};
    }
};

Controls defaultControls(const QString &basePreset) {
    if (basePreset == u"verbatim"_s)
        return {1, 1, 1, false};
    if (basePreset == u"formal"_s)
        return {4, 4, 4, true};
    if (basePreset == u"free_flowing"_s)
        return {1, 1, 1, true};
    return {};
}

Controls readControls(const QJsonObject &object, const Controls &fallback) {
    return {intOr(object, "noise_cleanup", fallback.noiseCleanup),
            intOr(object, "formality", fallback.formality),
            intOr(object, "punctuation_caps", fallback.punctuationCaps),
            boolOr(object, "romanize", fallback.romanize)};
}

struct Preset {
    QString id;
    QString name;
    QString basePreset;
    Controls controls;
    bool controlsVisible = true;
    bool builtin = false;
    QString compiled;
};

std::optional<Preset> readPreset(const QJsonValue &value) {
    const QJsonObject object = value.toObject();
    Preset preset;
    preset.id = stringOr(object, "preset_id", {});
    if (preset.id.isEmpty())
        return std::nullopt;
    preset.basePreset = stringOr(object, "base_preset", u"casual"_s);
    preset.name = stringOr(object, "name", preset.basePreset);
    const QJsonObject resolved = object.value(u"resolved"_s).isObject()
        ? object.value(u"resolved"_s).toObject()
        : object;
    preset.controls = readControls(resolved, defaultControls(preset.basePreset));
    preset.controlsVisible = boolOr(object, "controls_visible", true);
    preset.builtin = boolOr(object, "is_builtin",
                             preset.id == u"casual"_s || preset.id == u"formal"_s);
    preset.compiled = stringOr(object, "custom_instructions_compiled", {});
    return preset;
}

QList<Preset> selectedPresets(const QJsonObject &row) {
    QList<Preset> presets;
    for (const QJsonValue &entry : row.value(u"selected_presets"_s).toArray()) {
        if (const auto preset = readPreset(entry))
            presets.append(*preset);
    }
    if (presets.isEmpty()) {
        if (const auto single = readPreset(row.value(u"selected_preset"_s)))
            presets.append(*single);
    }
    return presets;
}

QJsonObject stackItem(const QString &id, const QString &name, const QString &basePreset,
                      bool controlsVisible, bool builtin, const Controls &controls,
                      bool hasCustomRules) {
    return {{u"preset_id"_s, id},
            {u"name"_s, name},
            {u"base_preset"_s, basePreset},
            {u"controls_visible"_s, controlsVisible},
            {u"is_builtin"_s, builtin},
            {u"controls"_s, controls.toJson()},
            {u"has_custom_rules"_s, hasCustomRules}};
}

QString cosmeticStyleForBasePreset(const QString &basePreset) {
    const QString value = basePreset.trimmed().toLower();
    if (value == u"casual"_s || value == u"standard"_s)
        return u"standard"_s;
    if (value == u"formal"_s)
        return value;
    if (value == u"custom"_s || value == u"free_flowing"_s)
        return u"custom"_s;
    return {};
}

// The stack of chosen presets, and the written rules of those that have any.
struct PresetStack {
    QJsonArray items;
    QJsonArray customRules;
};

PresetStack stackOf(const QList<Preset> &presets) {
    PresetStack stack;
    for (const Preset &preset : presets) {
        const bool hasRules = !preset.compiled.trimmed().isEmpty();
        stack.items.append(stackItem(preset.id, preset.name, preset.basePreset, preset.controlsVisible,
                                     preset.builtin, preset.controls, hasRules));
        if (hasRules) {
            stack.customRules.append(QJsonObject{{u"preset_id"_s, preset.id},
                                                 {u"preset_name"_s, preset.name},
                                                 {u"compiled"_s, preset.compiled.trimmed()}});
        }
    }
    return stack;
}

QString presetNameOf(const std::optional<Preset> &selected, const QList<Preset> &presets, const QString &presetId) {
    QString name = selected ? selected->name.trimmed() : QString();
    if (name.isEmpty() && !presets.isEmpty())
        name = presets.first().name.trimmed();
    return name.isEmpty() ? presetId : name;
}

QJsonObject stringsOnly(const QJsonObject &object) {
    QJsonObject result;
    for (auto it = object.begin(); it != object.end(); ++it) {
        if (it.value().isString())
            result.insert(it.key(), it.value());
    }
    return result;
}

QJsonObject prefsForRow(const QJsonObject &row) {
    const QString basePreset = stringOr(row, "base_preset", u"casual"_s);
    const QList<Preset> presets = selectedPresets(row);
    const Controls controls = readControls(row.value(u"resolved"_s).toObject(), {});
    const QString compiled = stringOr(row, "custom_instructions_compiled", {});
    const std::optional<Preset> selected = readPreset(row.value(u"selected_preset"_s));

    QString presetId = stringOr(row, "selected_preset_id", selected ? selected->id : basePreset).trimmed();
    if (presetId.isEmpty())
        presetId = basePreset;
    const QString presetName = presetNameOf(selected, presets, presetId);
    QStringList presetIds = strings(row.value(u"selected_preset_ids"_s));
    if (presetIds.isEmpty())
        presetIds.append(presetId);
    QString cosmeticStyle = stringOr(row, "active_cosmetic_style_id", {}).trimmed();
    if (cosmeticStyle.isEmpty())
        cosmeticStyle = cosmeticStyleForBasePreset(basePreset);

    PresetStack stack = stackOf(presets);
    if (stack.items.isEmpty()) {
        stack.items.append(stackItem(presetId, presetName, basePreset, true,
                                     presetId == u"casual"_s || presetId == u"formal"_s, controls,
                                     !compiled.trimmed().isEmpty()));
    }

    QJsonObject prefs = controls.toJson();
    prefs.insert(u"base_preset"_s, basePreset);
    prefs.insert(u"active_cosmetic_style_id"_s, cosmeticStyle);
    prefs.insert(u"preset_id"_s, presetId);
    prefs.insert(u"preset_name"_s, presetName);
    prefs.insert(u"preset_ids"_s, QJsonArray::fromStringList(presetIds));
    prefs.insert(u"preset_stack"_s, stack.items);
    prefs.insert(u"preset_conflict_choices"_s, stringsOnly(row.value(u"preset_conflict_choices"_s).toObject()));
    const QJsonValue learned = row.value(u"selected_learned_rule_ids"_s);
    if (learned.isArray())
        prefs.insert(u"selected_learned_rule_ids"_s, QJsonArray::fromStringList(strings(learned)));
    prefs.insert(u"stacked_custom_rules"_s, stack.customRules);
    prefs.insert(u"custom_instructions_compiled"_s, compiled);
    return prefs;
}

QJsonObject seededGlobalPrefs() {
    return prefsForRow({{u"base_preset"_s, u"casual"_s},
                        {u"selected_preset"_s,
                         QJsonObject{{u"preset_id"_s, u"casual"_s}, {u"name"_s, u"Casual"_s}}}});
}

QString personaSlug(const QJsonObject &object) {
    QString slug = stringOr(object, "persona_slug", {});
    if (slug.isEmpty())
        slug = stringOr(object, "slug", {});
    return Kivi::normalizeStylePersonaSlug(slug);
}

QString foldedAssignmentKey(const QString &value) {
    const QString text = value.trimmed();
    if (text.isEmpty())
        return {};
    return QLocale::c().toLower(text);
}

QStringList personaBundleIds(const QJsonArray &personas, const QString &slug) {
    for (const QJsonValue &entry : personas) {
        const QJsonObject persona = entry.toObject();
        if (personaSlug(persona) == slug)
            return strings(persona.value(u"app_bundle_ids"_s));
    }
    return {};
}

} // namespace

bool isValidGeneralAppStylePreset(const QString &value) {
    return value == u"verbatim"_s || value == u"casual"_s || value == u"transliteration"_s
        || value == u"formal"_s;
}

QJsonObject StyleContext::contextFields() const {
    QJsonObject assignments;
    QJsonObject prefs{{u"global"_s, seededGlobalPrefs()}};

    for (const QJsonValue &entry : formatRows) {
        const QJsonObject row = entry.toObject();
        const QString slug = personaSlug(row);
        if (!isUserVisibleStyleScope(slug))
            continue;
        prefs.insert(slug, prefsForRow(row));
        if (slug == u"global"_s)
            continue;
        const QJsonArray listed = row.value(u"app_bundle_ids"_s).toArray();
        const QStringList bundleIds = listed.isEmpty() ? personaBundleIds(personas, slug)
                                                       : strings(listed);
        for (const QString &bundleId : bundleIds) {
            const QString key = foldedAssignmentKey(bundleId);
            if (!key.isEmpty())
                assignments.insert(key, slug);
        }
    }

    QJsonObject fields = endOfSpeechFields();
    if (!assignments.isEmpty())
        fields.insert(u"user_app_assignments"_s, assignments);
    fields.insert(u"client_format_prefs"_s, prefs);
    if (stylesV3)
        fields.insert(u"custom_rules_mode"_s, u"stacked"_s);
    return fields;
}

QJsonObject StyleContext::endOfSpeechFields() const {
    QJsonObject fields;
    if (isValidGeneralAppStylePreset(generalAppStylePreset))
        fields.insert(u"general_app_style_preset"_s, generalAppStylePreset);
    return fields;
}

} // namespace kivi::account
