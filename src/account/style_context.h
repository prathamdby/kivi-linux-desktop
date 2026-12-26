#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <QString>

namespace kivi::account {

// The style fields a dictation sends. selected_persona_slug is never sent.
struct StyleContext {
    QJsonObject snapshot;
    QJsonArray formatRows;
    QString generalAppStylePreset;
    bool stylesV3 = false;
    QJsonArray personas;

    QJsonObject contextFields() const;
    QJsonObject endOfSpeechFields() const;
};

bool isValidGeneralAppStylePreset(const QString &value);

} // namespace kivi::account
