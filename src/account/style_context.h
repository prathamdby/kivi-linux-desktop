#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <QString>

namespace Kivi {

// The style fields of the dictation "context" and "end_of_speech" frames, as
// Windows 1.9.9 builds them (WireEncoder.BuildContext and BuildEndOfSpeech,
// StyleCatalog.ApplyRefresh, ClientFormatPrefsWire).
//
// snapshot: the GET v2/persona-styles body (or its v3 rewrite). Its personas
// have no app_bundle_ids. Snapshot apps do not feed these fields. It carries
// no format presets.
// personas: GET v1/personas bodies. An empty format row takes app_bundle_ids
// from the persona with the same slug. Snapshot personas are not that list.
// formatRows: GET v1/format-preferences bodies, one per style. Windows builds
// client_format_prefs from these alone, so a style without a row is left out
// and "global" keeps the Windows seed.
struct StyleContext {
    QJsonObject snapshot;
    QJsonArray formatRows;
    QString generalAppStylePreset;
    bool stylesV3 = false;
    QJsonArray personas = {};

    // general_app_style_preset (when valid), user_app_assignments (when not
    // empty), client_format_prefs, and custom_rules_mode (only when stylesV3).
    // selected_persona_slug is never sent: Windows 1.9.9 never fills it.
    QJsonObject contextFields() const;

    // general_app_style_preset (when valid). The caller adds language_hint.
    QJsonObject endOfSpeechFields() const;
};

bool isValidGeneralAppStylePreset(const QString &value);

} // namespace Kivi
