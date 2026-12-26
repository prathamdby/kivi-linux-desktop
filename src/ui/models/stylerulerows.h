#pragma once

#include "core/types.h"
#include "ui/models/styleplace.h"
#include "ui/models/styleruleeditor.h"
#include "ui/models/stylesuggestions.h"

#include <QHash>
#include <QVariantList>
#include <QVariantMap>

namespace kivi::ui {

// A line of feedback under the editor or under the list.
struct RuleLine {
    Message text;
    bool isError = true;
};

struct RuleListState {
    bool saving = false;
    bool locked = false;
    bool drafting = false;
    bool canAdd = false;
    bool canAddSuggestion = false;
    QString confirmingId;
    RuleLine line;
};

struct RuleEditorState {
    bool open = false;
    QString ruleId;
    StyleRuleDraft draft;
    bool noteIsError = true;
    std::optional<QString> changedElsewhere;
};

QVariantList styleRuleRows(const QVector<StyleRule> &rules, const QString &editingId, const QString &confirmingId);
QVariantList styleSuggestionRows(const QVector<StyleSuggestion> &cards, const QString &addingId);
QVariantMap styleRuleListMap(const StylePlace &place, const RuleListState &state);
QVariantMap styleRuleEditorMap(const StylePlace &place, const RuleEditorState &state);
// Empty unless the place is an app with rules to inherit.
QVariantMap inheritedRuleMap(const StylePlace &place, const QStringList &excluded,
                             const QHash<QString, Message> &errors, bool canToggle);

} // namespace kivi::ui
