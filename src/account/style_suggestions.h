#pragma once

#include <QList>
#include <QString>
#include <QStringList>
#include <QVariantMap>

namespace Kivi {

// The suggested custom rules of Windows SXSuggestions, copied verbatim.
struct StyleSuggestion {
    QString id;
    QString name;
    QString shortName;
    QString text;
    QString before;
    QString after;
    QStringList beforeChanged;
    QStringList afterChanged;
};

// group is "global", "developer", "work", "personal" or "email". Any other
// value, "other" included, has no suggestions.
QList<StyleSuggestion> styleSuggestions(const QString &group);

// The suggestion a rule came from: by id when known, else by identical text.
const StyleSuggestion *styleSuggestionSource(const QString &suggestionId, const QString &ruleText);

const StyleSuggestion *styleSuggestionById(const QString &id);

// A suggestion as the data a card shows: id, name, shortName, before, after,
// and beforeRanges / afterRanges of {start, length} for the changed fragments.
QVariantMap styleSuggestionCard(const StyleSuggestion &suggestion);

} // namespace Kivi
