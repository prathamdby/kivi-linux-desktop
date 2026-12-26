#pragma once

#include "core/types.h"
#include "ui/models/stylevoices.h"

#include <QString>
#include <QVector>

#include <optional>

namespace kivi::ui {

struct StyleSuggestion {
    QString id;
    Message title;
    Message shortTitle;
    Message text;   // the rule as it is saved, never translated
    Message before; // the changed words stand in braces
    Message after;
};

// The suggestion table, once. The rules list and the editor both read this.
class StyleSuggestions {
public:
    static QVector<StyleSuggestion> all();
    // The one card a saved rule came from: by its suggestion id, else by identical text.
    static std::optional<StyleSuggestion> source(const QString &suggestionId, const QString &ruleText);
    static QVector<StyleSuggestion> offered(const QVector<StyleSuggestion> &pool,
                                            const QVector<StyleSuggestion> &added, int limit);

private:
    StyleSuggestions() = delete;
};

// The cards of one place: everywhere, or a voice. An app has none.
QVector<StyleSuggestion> suggestionsForPlace(const QString &scope, StyleVoice voice);

} // namespace kivi::ui
