#include "account/style_context.h"

#include <QLocale>
#include <QMap>
#include <QStringList>

namespace Kivi {

namespace {

bool isUserVisibleStyleScope(const QString &slug) {
    return slug == QLatin1String("global") || slug.startsWith(QLatin1String("custom_"));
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
    const QJsonArray array = value.toArray();
    for (const QJsonValue &entry : array) {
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
        return {{QStringLiteral("noise_cleanup"), noiseCleanup},
                {QStringLiteral("formality"), formality},
                {QStringLiteral("punctuation_caps"), punctuationCaps},
                {QStringLiteral("romanize"), romanize}};
    }
};

Controls defaultControls(const QString &basePreset) {
    if (basePreset == QLatin1String("verbatim"))
        return {1, 1, 1, false};
    if (basePreset == QLatin1String("formal"))
        return {4, 4, 4, true};
    if (basePreset == QLatin1String("free_flowing"))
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

bool readPreset(const QJsonValue &value, Preset *preset) {
    const QJsonObject object = value.toObject();
    preset->id = stringOr(object, "preset_id", QString());
    if (preset->id.isEmpty())
        return false;
    preset->basePreset = stringOr(object, "base_preset", QStringLiteral("casual"));
    preset->name = stringOr(object, "name", preset->basePreset);
    const QJsonObject resolved = object.value(QStringLiteral("resolved")).isObject()
        ? object.value(QStringLiteral("resolved")).toObject()
        : object;
    preset->controls = readControls(resolved, defaultControls(preset->basePreset));
    preset->controlsVisible = boolOr(object, "controls_visible", true);
    preset->builtin = boolOr(object, "is_builtin",
                             preset->id == QLatin1String("casual")
                                 || preset->id == QLatin1String("formal"));
    preset->compiled = stringOr(object, "custom_instructions_compiled", QString());
    return true;
}

QList<Preset> selectedPresets(const QJsonObject &row) {
    QList<Preset> presets;
    const QJsonArray list = row.value(QStringLiteral("selected_presets")).toArray();
    for (const QJsonValue &entry : list) {
        Preset preset;
        if (readPreset(entry, &preset))
            presets.append(preset);
    }
    Preset single;
    if (presets.isEmpty() && readPreset(row.value(QStringLiteral("selected_preset")), &single))
        presets.append(single);
    return presets;
}

QJsonObject stackItem(const QString &id, const QString &name, const QString &basePreset,
                      bool controlsVisible, bool builtin, const Controls &controls,
                      bool hasCustomRules) {
    return {{QStringLiteral("preset_id"), id},
            {QStringLiteral("name"), name},
            {QStringLiteral("base_preset"), basePreset},
            {QStringLiteral("controls_visible"), controlsVisible},
            {QStringLiteral("is_builtin"), builtin},
            {QStringLiteral("controls"), controls.toJson()},
            {QStringLiteral("has_custom_rules"), hasCustomRules}};
}

QString cosmeticStyleForBasePreset(const QString &basePreset) {
    const QString value = basePreset.trimmed().toLower();
    if (value == QLatin1String("casual") || value == QLatin1String("standard"))
        return QStringLiteral("standard");
    if (value == QLatin1String("formal"))
        return value;
    if (value == QLatin1String("custom") || value == QLatin1String("free_flowing"))
        return QStringLiteral("custom");
    return QString();
}

QJsonObject prefsForRow(const QJsonObject &row) {
    const QString basePreset = stringOr(row, "base_preset", QStringLiteral("casual"));
    const QList<Preset> presets = selectedPresets(row);
    const Controls controls = readControls(row.value(QStringLiteral("resolved")).toObject(), {});
    const QString compiled = stringOr(row, "custom_instructions_compiled", QString());

    Preset selected;
    const bool hasSelected = readPreset(row.value(QStringLiteral("selected_preset")), &selected);
    QString presetId = stringOr(row, "selected_preset_id",
                                hasSelected ? selected.id : basePreset).trimmed();
    if (presetId.isEmpty())
        presetId = basePreset;

    QString presetName = hasSelected ? selected.name.trimmed() : QString();
    if (presetName.isEmpty() && !presets.isEmpty())
        presetName = presets.first().name.trimmed();
    if (presetName.isEmpty())
        presetName = presetId;

    QStringList presetIds = strings(row.value(QStringLiteral("selected_preset_ids")));
    if (presetIds.isEmpty())
        presetIds.append(presetId);

    QString cosmeticStyle = stringOr(row, "active_cosmetic_style_id", QString()).trimmed();
    if (cosmeticStyle.isEmpty())
        cosmeticStyle = cosmeticStyleForBasePreset(basePreset);

    QJsonArray stack;
    QJsonArray customRules;
    for (const Preset &preset : presets) {
        const bool hasRules = !preset.compiled.trimmed().isEmpty();
        stack.append(stackItem(preset.id, preset.name, preset.basePreset, preset.controlsVisible,
                               preset.builtin, preset.controls, hasRules));
        if (hasRules) {
            customRules.append(QJsonObject{{QStringLiteral("preset_id"), preset.id},
                                           {QStringLiteral("preset_name"), preset.name},
                                           {QStringLiteral("compiled"), preset.compiled.trimmed()}});
        }
    }
    if (stack.isEmpty()) {
        stack.append(stackItem(presetId, presetName, basePreset, true,
                               presetId == QLatin1String("casual")
                                   || presetId == QLatin1String("formal"),
                               controls, !compiled.trimmed().isEmpty()));
    }

    QJsonObject conflictChoices;
    const QJsonObject choices = row.value(QStringLiteral("preset_conflict_choices")).toObject();
    for (auto it = choices.begin(); it != choices.end(); ++it) {
        if (it.value().isString())
            conflictChoices.insert(it.key(), it.value());
    }

    QJsonObject prefs = controls.toJson();
    prefs.insert(QStringLiteral("base_preset"), basePreset);
    prefs.insert(QStringLiteral("active_cosmetic_style_id"), cosmeticStyle);
    prefs.insert(QStringLiteral("preset_id"), presetId);
    prefs.insert(QStringLiteral("preset_name"), presetName);
    prefs.insert(QStringLiteral("preset_ids"), QJsonArray::fromStringList(presetIds));
    prefs.insert(QStringLiteral("preset_stack"), stack);
    prefs.insert(QStringLiteral("preset_conflict_choices"), conflictChoices);
    const QJsonValue learned = row.value(QStringLiteral("selected_learned_rule_ids"));
    if (learned.isArray())
        prefs.insert(QStringLiteral("selected_learned_rule_ids"),
                     QJsonArray::fromStringList(strings(learned)));
    prefs.insert(QStringLiteral("stacked_custom_rules"), customRules);
    prefs.insert(QStringLiteral("custom_instructions_compiled"), compiled);
    return prefs;
}

QJsonObject seededGlobalPrefs() {
    return prefsForRow(
        {{QStringLiteral("base_preset"), QStringLiteral("casual")},
         {QStringLiteral("selected_preset"),
          QJsonObject{{QStringLiteral("preset_id"), QStringLiteral("casual")},
                      {QStringLiteral("name"), QStringLiteral("Casual")}}}});
}

QString personaSlug(const QJsonObject &object) {
    QString slug = stringOr(object, "persona_slug", QString());
    if (slug.isEmpty())
        slug = stringOr(object, "slug", QString());
    return slug == QLatin1String("default") ? QStringLiteral("global") : slug;
}

QString foldedAssignmentKey(const QString &value) {
    const QString text = value.trimmed();
    if (text.isEmpty())
        return {};
    return QLocale::c().toLower(text);
}

QStringList personaBundleIds(const QJsonObject &snapshot, const QString &slug) {
    for (const QJsonValue &entry : snapshot.value(QStringLiteral("personas")).toArray()) {
        const QJsonObject persona = entry.toObject();
        if (personaSlug(persona) == slug)
            return strings(persona.value(QStringLiteral("app_bundle_ids")));
    }
    return {};
}

} // namespace

bool isValidGeneralAppStylePreset(const QString &value) {
    return value == QLatin1String("verbatim") || value == QLatin1String("casual")
        || value == QLatin1String("transliteration") || value == QLatin1String("formal");
}

QJsonObject StyleContext::contextFields() const {
    QJsonObject assignments;
    QJsonObject prefs{{QStringLiteral("global"), seededGlobalPrefs()}};

    for (const QJsonValue &entry : formatRows) {
        const QJsonObject row = entry.toObject();
        const QString slug = personaSlug(row);
        if (!isUserVisibleStyleScope(slug))
            continue;
        prefs.insert(slug, prefsForRow(row));
        if (slug == QLatin1String("global"))
            continue;
        const QJsonArray listed = row.value(QStringLiteral("app_bundle_ids")).toArray();
        const QStringList bundleIds = listed.isEmpty() ? personaBundleIds(snapshot, slug)
                                                       : strings(listed);
        for (const QString &bundleId : bundleIds) {
            const QString key = foldedAssignmentKey(bundleId);
            if (!key.isEmpty())
                assignments.insert(key, slug);
        }
    }

    QJsonObject fields = endOfSpeechFields();
    if (!assignments.isEmpty())
        fields.insert(QStringLiteral("user_app_assignments"), assignments);
    fields.insert(QStringLiteral("client_format_prefs"), prefs);
    if (stylesV3)
        fields.insert(QStringLiteral("custom_rules_mode"), QStringLiteral("stacked"));
    return fields;
}

QJsonObject StyleContext::endOfSpeechFields() const {
    QJsonObject fields;
    if (isValidGeneralAppStylePreset(generalAppStylePreset))
        fields.insert(QStringLiteral("general_app_style_preset"), generalAppStylePreset);
    return fields;
}

} // namespace Kivi
