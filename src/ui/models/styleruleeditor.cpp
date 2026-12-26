#include "ui/models/styleruleeditor.h"

namespace kivi::ui {

namespace {

constexpr int kTextLimit = 750;
constexpr int kRuleLimit = 6;

// Code points, so one emoji counts once.
qsizetype length(const QString &text) {
    return text.toUcs4().size();
}

} // namespace

StyleRuleGate StyleRuleEditor::gate(const StyleRuleDraft &draft) {
    const QString text = draft.text.trimmed();
    const bool over = tooLong(text, draft.isNew ? std::nullopt : std::optional(draft.original));
    StyleRuleGate gate;
    gate.canSave = !text.isEmpty() && !over && text != draft.original;
    if (over)
        gate.note = tooLongNote();
    gate.refusal = RuleMarks::refusal(draft.refusal);
    gate.marks = RuleMarks::refused(draft.text, draft.refusal);
    gate.help = RuleMarks::help(draft.text, draft.refusal);
    return gate;
}

bool StyleRuleEditor::tooLong(const QString &text, const std::optional<QString> &saved) {
    const qsizetype size = length(text);
    return size > kTextLimit && (!saved || size > length(*saved));
}

int StyleRuleEditor::ruleLimit() {
    return kRuleLimit;
}

Message StyleRuleEditor::tooLongNote() {
    return {QT_TRANSLATE_NOOP("Kivi", "This rule is too long. Keep each rule under 750 characters.")};
}

Message StyleRuleEditor::tooManyNote() {
    return {QT_TRANSLATE_NOOP("Kivi", "You can have up to 6 custom rules here. Remove one to add another.")};
}

} // namespace kivi::ui
