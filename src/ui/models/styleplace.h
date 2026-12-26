#pragma once

#include "core/types.h"
#include "ui/models/stylevoices.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QJsonValue>
#include <QString>
#include <QStringList>
#include <QVector>

#include <optional>

namespace kivi::ui {

// A rule the server applies; the others are not listed anywhere.
struct StyleRule {
    QString id;
    QString text;
    QString suggestionId;
    Message warning;
};

// What the styles snapshot says about one place: everywhere, a voice or an app.
struct StylePlace {
    QString scope;
    QString scopeId;
    bool hasRecords = false;                 // the snapshot carries rule records at all
    std::optional<QVector<StyleRule>> rules; // unset when they can't be read
    int revision = 0;
    StyleVoice voice = StyleVoice::Other;
    QString appName;
    bool appNamed = false; // a saved or installed name, not one made from the id
    QStringList excluded;
    QVector<StyleRule> voiceRules;
    QVector<StyleRule> globalRules;
};

StylePlace readStylePlace(const QJsonObject &snapshot, const QString &scope, const QString &scopeId,
                          const QString &installedName);
// Unset when the list or one of its rules is malformed, or an id repeats.
std::optional<QVector<StyleRule>> readStyleRules(const QJsonValue &rules);
QStringList readExcludedRules(const QJsonValue &ids);
QJsonObject styleRuleInput(const QString &id, const QString &text, const QString &suggestionId);
QJsonArray styleRuleInputs(const QVector<StyleRule> &rules);
const StyleRule *findStyleRule(const QVector<StyleRule> &rules, const QString &id);
// The list with one rule reworded. A reworded suggestion is the person's own rule from then on.
QJsonArray editedStyleRuleInputs(const QVector<StyleRule> &rules, const QString &id, const QString &text);
// Takes the rules a save answered with. False when the answer lacks them and the place must be read again.
bool applySavedStyleRules(StylePlace &place, const QJsonObject &response,
                          const std::optional<QStringList> &sentExcluded);

} // namespace kivi::ui
