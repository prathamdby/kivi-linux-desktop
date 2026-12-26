#pragma once

#include "core/types.h"
#include "ui/models/rulemarks.h"

#include <QString>

#include <optional>

namespace kivi::ui {

struct StyleRuleDraft {
    QString text;
    QString original;
    bool isNew = true;
    QString refusal = {}; // the body of the save the server refused for this text
};

struct StyleRuleGate {
    bool canSave = false;
    Message note;
    RuleRefusal refusal = RuleRefusal::None;
    QVector<RuleRange> marks;
    Message help;
};

// The draft, the limits, and what may be saved.
class StyleRuleEditor {
public:
    static StyleRuleGate gate(const StyleRuleDraft &draft);
    // A rule saved long may stay long, but not grow. saved is unset for a new rule.
    static bool tooLong(const QString &text, const std::optional<QString> &saved);
    static int ruleLimit();
    static Message tooLongNote();
    static Message tooManyNote();

private:
    StyleRuleEditor() = delete;
};

} // namespace kivi::ui
