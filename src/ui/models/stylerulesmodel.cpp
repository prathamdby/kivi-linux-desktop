#include "ui/models/stylerulesmodel.h"

#include "ui/models/stylefailure.h"
#include "ui/models/text.h"

#include <QJsonDocument>
#include <QPointer>

#include <algorithm>

using namespace Qt::StringLiterals;

namespace kivi::ui {

namespace {

constexpr int kVoiceSuggestions = 3;

Message loadingLine() {
    return {QT_TRANSLATE_NOOP("Kivi", "Your styles are still loading. Try again in a moment.")};
}

// Not a failure: the draft is kept and can be saved as a new rule.
RuleLine deletedElsewhere() {
    return {{QT_TRANSLATE_NOOP("Kivi", "Deleted on another device. Save to add it as a new rule.")}, false};
}

} // namespace

StyleRulesModel::StyleRulesModel(QObject *parent) : QObject(parent) {}

QVariantList StyleRulesModel::rules() const {
    return styleRuleRows(listed(), m_draft ? m_draft->ruleId : QString(), m_confirmingId);
}

QVariantList StyleRulesModel::suggestions() const {
    if (!m_place.rules)
        return {};
    QVector<StyleSuggestion> added;
    for (const StyleRule &rule : listed()) {
        if (const std::optional<StyleSuggestion> card = StyleSuggestions::source(rule.suggestionId, rule.text))
            added.append(*card);
    }
    const QVector<StyleSuggestion> pool = suggestionsForPlace(m_place.scope, m_place.voice);
    const int limit = m_place.scope == u"everywhere"_s ? int(pool.size()) : kVoiceSuggestions;
    return styleSuggestionRows(StyleSuggestions::offered(pool, added, limit),
                               m_pending ? m_pending->suggestionId : QString());
}

QVariantMap StyleRulesModel::list() const {
    const bool saving = m_pending.has_value();
    const bool full = listed().size() >= StyleRuleEditor::ruleLimit();
    const bool open = canWrite() && !saving && !full;
    RuleListState state;
    state.saving = saving;
    state.locked = saving || !canWrite();
    state.drafting = m_draft.has_value();
    state.canAdd = open && !(m_draft && m_draft->ruleId.isEmpty());
    state.canAddSuggestion = open && !m_draft;
    state.confirmingId = m_confirmingId;
    state.line = m_listLine;
    return styleRuleListMap(m_place, state);
}

QVariantMap StyleRulesModel::editor() const {
    RuleEditorState state;
    if (m_draft) {
        state.open = true;
        state.ruleId = m_draft->ruleId;
        state.draft = m_draft->rule;
        state.changedElsewhere = m_draft->changedElsewhere;
    }
    state.noteIsError = m_editorLine.isError;
    return styleRuleEditorMap(m_place, state);
}

QVariantMap StyleRulesModel::inherited() const {
    const QStringList excluded = m_pending && m_pending->excluded ? *m_pending->excluded : m_place.excluded;
    return inheritedRuleMap(m_place, excluded, m_toggleErrors, canWrite() && !m_pending);
}

bool StyleRulesModel::canSave() const {
    return m_draft && !m_pending && canWrite() && StyleRuleEditor::gate(m_draft->rule).canSave;
}

QString StyleRulesModel::note() const {
    if (!m_draft)
        return {};
    const Message limit = StyleRuleEditor::gate(m_draft->rule).note;
    return shown(limit.isEmpty() ? m_editorLine.text : limit);
}

void StyleRulesModel::setDraft(const QString &text) {
    if (!m_draft || m_draft->rule.text == text)
        return;
    if (!m_draft->rule.refusal.isEmpty())
        m_editorLine = {};
    m_draft->rule.text = text;
    m_draft->rule.refusal.clear();
    emit changed();
}

void StyleRulesModel::forget() {
    m_draft.reset();
    m_pending.reset();
    m_editorLine = {};
    m_listLine = {};
    m_confirmingId.clear();
    m_toggleErrors.clear();
}

void StyleRulesModel::setSnapshot(const QJsonObject &snapshot, const QString &scope, const QString &scopeId,
                                  bool fresh, const QString &installedName) {
    const StylePlace place = readStylePlace(snapshot, scope, scopeId, installedName);
    const bool elsewhere = place.scope != m_place.scope
                           || place.scopeId.compare(m_place.scopeId, Qt::CaseInsensitive) != 0;
    if (snapshot.isEmpty() || elsewhere)
        forget();
    m_place = place;
    m_fresh = fresh;
    if (!findStyleRule(listed(), m_confirmingId))
        m_confirmingId.clear();
    emit changed();
}

void StyleRulesModel::beginDraft(const QString &ruleId) {
    if (m_pending || (m_draft && m_draft->ruleId == ruleId))
        return;
    Draft draft;
    const QVector<StyleRule> rules = listed();
    if (const StyleRule *rule = findStyleRule(rules, ruleId))
        draft = {rule->id, {rule->text, rule->text, false}, 0, {}};
    else if (!ruleId.isEmpty())
        return;
    draft.openedRevision = m_place.revision;
    m_draft = draft;
    m_editorLine = {};
    m_listLine = {};
    m_confirmingId.clear();
    emit changed();
}

void StyleRulesModel::discardDraft() {
    if (m_pending || !m_draft)
        return;
    m_draft.reset();
    m_editorLine = {};
    emit changed();
}

void StyleRulesModel::save() {
    if (!m_draft || m_pending)
        return;
    const QString text = m_draft->rule.text.trimmed();
    // note() already says why a long draft stays.
    if (text.isEmpty() || !StyleRuleEditor::gate(m_draft->rule).note.isEmpty())
        return;
    m_draft->rule.refusal.clear();
    const QVector<StyleRule> rules = listed();
    Pending pending;
    pending.sent = m_draft;
    if (m_draft->ruleId.isEmpty()) {
        const bool duplicate = std::any_of(rules.begin(), rules.end(),
                                           [&text](const StyleRule &rule) { return rule.text.trimmed() == text; });
        if (duplicate) {
            discardDraft();
            return;
        }
        pending.inputs = styleRuleInputs(rules);
        pending.inputs.append(styleRuleInput({}, text, {}));
    } else {
        if (!findStyleRule(rules, m_draft->ruleId)) {
            m_draft->ruleId.clear();
            m_draft->rule.original.clear();
            m_draft->rule.isNew = true;
            m_draft->changedElsewhere.reset();
            m_editorLine = deletedElsewhere();
            emit changed();
            return;
        }
        pending.inputs = editedStyleRuleInputs(rules, m_draft->ruleId, text);
    }
    send(std::move(pending), m_draft->openedRevision);
}

void StyleRulesModel::askDelete(const QString &id) {
    if (m_pending || !canWrite() || !findStyleRule(listed(), id))
        return;
    discardDraft();
    m_confirmingId = id;
    emit changed();
}

void StyleRulesModel::cancelDelete() {
    if (m_pending || m_confirmingId.isEmpty())
        return;
    m_confirmingId.clear();
    emit changed();
}

void StyleRulesModel::remove(const QString &id) {
    const QVector<StyleRule> rules = listed();
    if (m_pending || !findStyleRule(rules, id))
        return;
    Pending pending;
    pending.deletedId = id;
    for (const StyleRule &rule : rules) {
        if (rule.id != id)
            pending.inputs.append(styleRuleInput(rule.id, rule.text, rule.suggestionId));
    }
    send(std::move(pending), m_place.revision);
}

void StyleRulesModel::useSuggestion(const QString &id) {
    if (m_pending || m_draft)
        return;
    const QVector<StyleSuggestion> pool = suggestionsForPlace(m_place.scope, m_place.voice);
    const auto card = std::find_if(pool.begin(), pool.end(),
                                   [&id](const StyleSuggestion &item) { return item.id == id; });
    const QVector<StyleRule> rules = listed();
    const bool added = std::any_of(rules.begin(), rules.end(), [&id](const StyleRule &rule) {
        const std::optional<StyleSuggestion> source = StyleSuggestions::source(rule.suggestionId, rule.text);
        return source && source->id == id;
    });
    if (card == pool.end() || added)
        return;
    Pending pending;
    pending.inputs = styleRuleInputs(rules);
    pending.inputs.append(styleRuleInput({}, card->text.raw, card->id));
    pending.suggestionId = card->id;
    m_confirmingId.clear();
    send(std::move(pending), m_place.revision);
}

void StyleRulesModel::setInherited(const QString &ruleId, bool on) {
    if (m_place.scope != u"app"_s || m_pending || !canWrite())
        return;
    QStringList excluded = m_place.excluded;
    excluded.removeAll(ruleId);
    if (!on)
        excluded.append(ruleId);
    m_toggleErrors.remove(ruleId);
    Pending pending;
    pending.inputs = styleRuleInputs(listed());
    pending.toggledId = ruleId;
    pending.excluded = excluded;
    send(std::move(pending), m_place.revision);
}

void StyleRulesModel::say(const RuleLine &line, bool toEditor) {
    if (toEditor && m_draft)
        m_editorLine = line;
    else
        m_listLine = line;
}

Message StyleRulesModel::refusal(const Pending &pending) const {
    if (!canWrite())
        return loadingLine();
    const qsizetype count = pending.inputs.size();
    if (count > StyleRuleEditor::ruleLimit() && count > pending.saved.size())
        return StyleRuleEditor::tooManyNote();
    return {};
}

bool StyleRulesModel::send(Pending pending, int revision) {
    pending.saved = listed();
    const Message refused = refusal(pending);
    if (!refused.isEmpty()) {
        say({refused}, pending.sent.has_value());
        emit changed();
        return false;
    }
    m_editorLine = {};
    m_listLine = {};
    const QString scope = m_place.scope;
    const QString scopeId = m_place.scopeId;
    const QJsonArray inputs = pending.inputs;
    const QJsonValue excluded = pending.excluded ? QJsonValue(QJsonArray::fromStringList(*pending.excluded))
                                                 : QJsonValue(QJsonValue::Undefined);
    m_pending = std::move(pending);
    const QPointer<StyleRulesModel> alive(this);
    emit changed();
    if (alive)
        emit saveRequested(scope, scopeId, inputs, revision, excluded);
    return true;
}

bool StyleRulesModel::confirmSend() {
    if (!m_pending)
        return false;
    if (styleRuleInputs(listed()) == styleRuleInputs(m_pending->saved))
        return true;
    say({StyleFailure::rulesChanged()}, m_pending->sent.has_value());
    const QPointer<StyleRulesModel> alive(this);
    finish(false);
    if (alive)
        emit refreshNeeded();
    return false;
}

void StyleRulesModel::finish(bool saved) {
    const Pending pending = *m_pending;
    m_pending.reset();
    if (saved && m_draft) {
        const bool sentIt = pending.sent && m_draft->ruleId == pending.sent->ruleId
                            && m_draft->rule.text == pending.sent->rule.text;
        const bool deletedIt = !pending.deletedId.isEmpty() && m_draft->ruleId == pending.deletedId;
        if (sentIt || deletedIt)
            m_draft.reset();
    }
    // A switch that failed says so under itself, not under the list.
    if (!saved && !pending.toggledId.isEmpty())
        m_toggleErrors.insert(pending.toggledId, std::exchange(m_listLine, {}).text);
    if (!findStyleRule(listed(), m_confirmingId))
        m_confirmingId.clear();
    emit changed();
}

void StyleRulesModel::saveSucceeded(const QJsonObject &response) {
    if (!m_pending)
        return;
    const bool applied = applySavedStyleRules(m_place, response, m_pending->excluded);
    if (applied && response.value(u"saved_as_typed"_s).toBool())
        m_listLine = {{QT_TRANSLATE_NOOP("Kivi", "Saved as you wrote it.")}, false};
    const bool readAgain = !applied || !m_place.rules;
    const QPointer<StyleRulesModel> alive(this);
    finish(true);
    if (alive && readAgain)
        emit refreshNeeded();
}

// The server's rules replace ours, and the open draft is laid over them.
void StyleRulesModel::rebaseDraft(int revision) {
    if (!m_draft)
        return;
    m_draft->openedRevision = revision;
    if (m_draft->ruleId.isEmpty())
        return;
    const QVector<StyleRule> rules = listed();
    if (const StyleRule *rule = findStyleRule(rules, m_draft->ruleId)) {
        m_draft->changedElsewhere = rule->text == m_draft->rule.original ? std::nullopt
                                                                         : std::optional(rule->text);
        m_draft->rule.original = rule->text;
    } else {
        m_draft->ruleId.clear();
        m_draft->rule.original.clear();
        m_draft->rule.isNew = true;
        m_draft->changedElsewhere.reset();
    }
}

// Marks the draft only when the refused rule is the one still in the editor.
void StyleRulesModel::markDraft(const QJsonObject &body, const QString &text) {
    if (!m_draft || RuleMarks::refusal(text) == RuleRefusal::None)
        return;
    const QJsonArray &inputs = m_pending->inputs;
    const int index = body.value(u"rule_index"_s).toInt(-1);
    QJsonObject refused;
    if (index >= 0 && index < inputs.size()) {
        refused = inputs.at(index).toObject();
    } else {
        const QString id = body.value(u"rule_id"_s).toString().trimmed();
        for (const QJsonValue &input : inputs) {
            if (!id.isEmpty() && input.toObject().value(u"id"_s).toString() == id)
                refused = input.toObject();
        }
    }
    if (refused.isEmpty() || refused.value(u"text"_s).toString().trimmed() == m_draft->rule.text.trimmed())
        m_draft->rule.refusal = text;
}

void StyleRulesModel::saveFailed(int status, const QString &body, bool offline) {
    if (!m_pending)
        return;
    const QJsonObject answer = QJsonDocument::fromJson(body.toUtf8()).object();
    const bool editing = m_pending->sent.has_value();
    RuleLine line{StyleFailure::from(status, body, offline)};
    if (status == 409 && answer.value(u"error"_s).toString() == u"rules_changed"_s) {
        m_place.rules = readStyleRules(answer.value(u"rules"_s));
        m_place.revision = answer.value(u"rules_revision"_s).toInt();
        const bool hadRule = m_draft && !m_draft->ruleId.isEmpty();
        rebaseDraft(m_place.revision);
        if (hadRule && m_draft->ruleId.isEmpty())
            line = deletedElsewhere();
    } else if (status == 422) {
        markDraft(answer, body);
    }
    say(line, editing);
    const bool read = StyleFailure::rulesOweRead(status, body);
    const QPointer<StyleRulesModel> alive(this);
    finish(false);
    if (alive && read)
        emit refreshNeeded();
}

} // namespace kivi::ui
