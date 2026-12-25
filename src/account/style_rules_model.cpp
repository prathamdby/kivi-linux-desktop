#include "account/style_rules_model.h"

#include "account/style_suggestions.h"
#include "core/style_failure.h"

#include <QJsonDocument>
#include <QRegularExpression>
#include <QSet>

#include <algorithm>

namespace Kivi {

namespace {

constexpr int kMaxRuleCharacters = 750;
constexpr int kMaxRules = 6;

const QString kNotLoaded = QStringLiteral("Your styles are still loading. Try again in a moment.");
const QString kTooLong = QStringLiteral("This rule is too long. Keep each rule under 750 characters.");
const QString kTooMany =
    QStringLiteral("You can have up to 6 custom rules here. Remove one to add another.");
const QString kChanged = QStringLiteral(
    "These rules changed on another device, so this didn't save. Here they are now; try again.");
const QString kDeletedElsewhere =
    QStringLiteral("Deleted on another device. Save to add it as a new rule.");
const QString kSavedAsWritten = QStringLiteral("Saved as you wrote it.");
const QString kUnsafe = QStringLiteral(
    "This rule was flagged as unsafe. Rules can only describe how your text should look, not ask "
    "Kivi to do something. Edit and try saving again.");
const QString kNotARule = QStringLiteral(
    "Kivi can't use this rule. A custom rule should tell Kivi how your text should look in "
    "specific scenarios.");
const QString kScopeTooLong =
    QStringLiteral("These rules are too long together. Remove or shorten some and save again.");
const QString kStackTooLong =
    QStringLiteral("These rules are too long together. Shorten this rule or remove another.");
const QString kUnavailable =
    QStringLiteral("Couldn't save right now. Please try again in a moment.");
const QString kNotSaved =
    QStringLiteral("We couldn't save your rules. Your saved rules haven't changed.");
const QString kToggleFailed = QStringLiteral(
    "We couldn't change this rule. We had a problem on our side. Try again in a moment.");

QString personaSlug(const QString &raw) {
    const QString slug = raw.trimmed();
    return slug.isEmpty() || slug == QLatin1String("default") ? QStringLiteral("global") : slug;
}

// Windows rejects the whole list when one rule is malformed or an id repeats.
std::optional<QList<StyleRule>> decodeRules(const QJsonValue &value) {
    if (!value.isArray())
        return std::nullopt;
    QList<StyleRule> rules;
    QSet<QString> ids;
    const QJsonArray array = value.toArray();
    for (const QJsonValue &entry : array) {
        const QJsonObject object = entry.toObject();
        const QJsonValue id = object.value(QStringLiteral("id"));
        if (!id.isString() || ids.contains(id.toString()))
            return std::nullopt;
        ids.insert(id.toString());
        StyleRule rule;
        rule.id = id.toString();
        rule.text = object.value(QStringLiteral("text")).toString();
        rule.suggestionId = object.value(QStringLiteral("suggestion_id")).toString().trimmed();
        rule.origin = object.value(QStringLiteral("origin")).toString(QStringLiteral("typed"));
        rule.listed = object.value(QStringLiteral("applied")).toBool(true)
                      && !object.value(QStringLiteral("not_applied")).toBool(false);
        rule.dropped = object.value(QStringLiteral("dropped")).toArray();
        rules.append(rule);
    }
    return rules;
}

QList<StyleRule> listedOf(const std::optional<QList<StyleRule>> &rules) {
    QList<StyleRule> listed;
    if (rules) {
        for (const StyleRule &rule : *rules) {
            if (rule.listed)
                listed.append(rule);
        }
    }
    return listed;
}

QJsonObject ruleInput(const QString &id, const QString &text, const QString &suggestionId) {
    QJsonObject input{{QStringLiteral("text"), text}};
    if (!id.isEmpty())
        input.insert(QStringLiteral("id"), id);
    if (!suggestionId.isEmpty())
        input.insert(QStringLiteral("suggestion_id"), suggestionId);
    return input;
}

QJsonArray ruleInputs(const QList<StyleRule> &rules) {
    QJsonArray inputs;
    for (const StyleRule &rule : rules)
        inputs.append(ruleInput(rule.id, rule.text, rule.suggestionId));
    return inputs;
}

const StyleRule *findRule(const QList<StyleRule> &rules, const QString &id) {
    for (const StyleRule &rule : rules) {
        if (rule.id == id)
            return &rule;
    }
    return nullptr;
}

int characters(const QString &text) {
    return int(text.toUcs4().size());
}

// A rule saved before the limit may stay long, but not grow.
bool isTooLong(const QString &text, const QString &was = QString()) {
    const int length = characters(text);
    return length > kMaxRuleCharacters && (was.isNull() || length > characters(was));
}

// The warning under a rule row. Rows here are listed rules, so only the
// dropped reasons apply.
QString ruleWarning(const StyleRule &rule) {
    for (const QJsonValue &entry : rule.dropped) {
        const QJsonObject dropped = entry.toObject();
        const QString text = dropped.value(QStringLiteral("text")).toString().trimmed();
        if (rule.origin == QLatin1String("legacy")
            && (text.isEmpty() || !rule.text.contains(text, Qt::CaseInsensitive)))
            continue;
        const QString reason =
            dropped.value(QStringLiteral("reason")).toString().trimmed().toLower();
        if (reason == QLatin1String("answer"))
            return QStringLiteral(
                "Kivi won't apply this. It writes down what you say and can't answer it.");
        if (reason == QLatin1String("internals"))
            return QStringLiteral(
                "Kivi won't apply this. It can't share or change how it works inside.");
        if (reason == QLatin1String("wrapper"))
            return QStringLiteral("Kivi won't apply this. It pastes only your words, so it can't "
                                  "add code blocks, labels or notes.");
        if (reason == QLatin1String("abuse"))
            return QStringLiteral(
                "Kivi won't apply this. It won't add slurs, threats or abuse aimed at people.");
        return QStringLiteral("Kivi won't apply this.");
    }
    return QString();
}

using Range = std::pair<int, int>; // start, length

// StylesUnsafePart.List: parts without text are dropped.
QJsonArray namedParts(const QJsonValue &value) {
    QJsonArray parts;
    const QJsonArray array = value.toArray();
    for (const QJsonValue &part : array) {
        if (!part.toObject().value(QStringLiteral("text")).toString().trimmed().isEmpty())
            parts.append(part);
    }
    return parts;
}

bool isWordStart(char32_t c) {
    return QChar::isLetter(c) || QChar::isMark(c) || QChar::isNumber(c);
}

// StylesUnsafeMarks: whole-word, case-insensitive, any run of spaces.
QList<Range> matches(const QString &part, const QString &text) {
    QStringList words = part.split(QRegularExpression(QStringLiteral("\\s+")), Qt::SkipEmptyParts);
    QList<Range> found;
    if (words.isEmpty())
        return found;
    for (QString &word : words)
        word = QRegularExpression::escape(word);
    QString pattern = words.join(QStringLiteral("\\s+"));
    const auto points = part.toUcs4();
    if (isWordStart(points.first()))
        pattern.prepend(QStringLiteral("(?<![\\p{L}\\p{N}\\p{M}])"));
    if (isWordStart(points.last()))
        pattern.append(QStringLiteral("(?![\\p{L}\\p{N}\\p{M}])"));
    const QRegularExpression expression(pattern, QRegularExpression::CaseInsensitiveOption
                                                     | QRegularExpression::UseUnicodePropertiesOption);
    for (auto it = expression.globalMatch(text); it.hasNext();) {
        const QRegularExpressionMatch match = it.next();
        if (match.capturedLength() > 0)
            found.append({int(match.capturedStart()), int(match.capturedLength())});
    }
    return found;
}

QList<Range> partRanges(const QString &part, const QString &text) {
    const QString trimmed = part.trimmed();
    QList<Range> found = matches(trimmed, text);
    if (!found.isEmpty())
        return found;
    int start = 0;
    int end = int(trimmed.size());
    const auto skipped = [](QChar c) { return c.isSpace() || c.isPunct(); };
    while (start < end && skipped(trimmed.at(start)))
        ++start;
    while (end > start && skipped(trimmed.at(end - 1)))
        --end;
    return matches(trimmed.mid(start, end - start), text);
}

// Every place the server's parts occur, else the whole rule.
QList<Range> refusalRanges(const QJsonArray &parts, const QString &text) {
    QList<Range> ranges;
    for (const QJsonValue &part : parts) {
        for (const Range &range : partRanges(part.toObject().value(QStringLiteral("text")).toString(), text)) {
            if (!ranges.contains(range))
                ranges.append(range);
        }
    }
    std::sort(ranges.begin(), ranges.end());
    if (ranges.isEmpty() && !text.trimmed().isEmpty()) {
        int start = 0;
        while (text.at(start).isSpace())
            ++start;
        ranges.append({start, int(text.trimmed().size())});
    }
    return ranges;
}

QVariantList rangeList(const QList<Range> &ranges) {
    QVariantList list;
    for (const auto &[start, length] : ranges)
        list.append(QVariantMap{{QStringLiteral("start"), start}, {QStringLiteral("length"), length}});
    return list;
}

// SXRuleMarks.AccessibilityHelp
QString marksHelp(const QString &lead, const QList<Range> &ranges, const QString &text) {
    QStringList quoted;
    for (const auto &[start, length] : ranges)
        quoted.append(QLatin1Char('"') + text.mid(start, length) + QLatin1Char('"'));
    return quoted.isEmpty() ? QString() : lead + quoted.join(QStringLiteral(", ")) + QLatin1Char('.');
}

} // namespace

StyleRulesModel::StyleRulesModel(const QString &scope, const QString &target,
                                 const QString &suggestionGroup, int suggestionLimit,
                                 QObject *parent)
    : QObject(parent), m_scope(scope),
      m_target(scope == QLatin1String("persona") ? personaSlug(target) : target),
      m_group(suggestionGroup), m_suggestionLimit(suggestionLimit) {}

void StyleRulesModel::load(const QJsonObject &snapshot, bool fresh) {
    m_fresh = fresh;
    m_hasRuleRecords = snapshot.contains(QStringLiteral("everywhere"));
    const QJsonObject everywhere = snapshot.value(QStringLiteral("everywhere")).toObject();
    const auto persona = [&snapshot](const QString &slug) {
        const QJsonArray personas = snapshot.value(QStringLiteral("personas")).toArray();
        for (const QJsonValue &entry : personas) {
            const QJsonObject object = entry.toObject();
            if (personaSlug(object.value(QStringLiteral("slug")).toString()) == slug)
                return object;
        }
        return QJsonObject();
    };

    QJsonObject own = everywhere;
    m_excluded.clear();
    m_voiceRules.clear();
    m_globalRules.clear();
    if (m_scope == QLatin1String("persona")) {
        own = persona(m_target);
    } else if (m_scope == QLatin1String("app")) {
        own = QJsonObject();
        const QJsonArray apps = snapshot.value(QStringLiteral("apps")).toArray();
        for (const QJsonValue &entry : apps) {
            const QJsonObject app = entry.toObject();
            if (app.value(QStringLiteral("bundle_id")).toString().compare(m_target, Qt::CaseInsensitive) != 0)
                continue;
            own = app;
            const QJsonArray excluded = app.value(QStringLiteral("excluded_rule_ids")).toArray();
            for (const QJsonValue &id : excluded)
                m_excluded.append(id.toString());
            const QString voice = personaSlug(app.value(QStringLiteral("persona_slug")).toString());
            m_voiceRules = listedOf(decodeRules(persona(voice).value(QStringLiteral("rules"))));
            m_globalRules = listedOf(decodeRules(everywhere.value(QStringLiteral("rules"))));
            break;
        }
    }
    m_rules = decodeRules(own.value(QStringLiteral("rules")));
    m_revision = own.value(QStringLiteral("rules_revision")).toInteger();
    emit changed();
}

QList<StyleRule> StyleRulesModel::listedRules() const {
    return listedOf(m_rules);
}

bool StyleRulesModel::canWrite() const {
    return m_fresh && m_hasRuleRecords && m_rules.has_value();
}

bool StyleRulesModel::tooLong(const Draft &draft) const {
    return isTooLong(draft.text.trimmed(), draft.ruleId.isEmpty() ? QString() : draft.originalText);
}

bool StyleRulesModel::canSave(const Draft &draft) const {
    const QString text = draft.text.trimmed();
    return !text.isEmpty() && !tooLong(draft) && !m_pending && canWrite() && text != draft.originalText;
}

bool StyleRulesModel::isAdded(const QString &suggestionId) const {
    const QList<StyleRule> rules = listedRules();
    return std::any_of(rules.begin(), rules.end(), [&suggestionId](const StyleRule &rule) {
        const StyleSuggestion *source = styleSuggestionSource(rule.suggestionId, rule.text);
        return source && source->id == suggestionId;
    });
}

QVariantMap StyleRulesModel::state() const {
    const QList<StyleRule> rules = listedRules();
    const bool atLimit = rules.size() >= kMaxRules;
    const bool saving = m_pending.has_value();

    QVariantList rows;
    for (const StyleRule &rule : rules) {
        const StyleSuggestion *source = styleSuggestionSource(rule.suggestionId, rule.text);
        rows.append(QVariantMap{{QStringLiteral("id"), rule.id},
                                {QStringLiteral("text"), rule.text},
                                {QStringLiteral("title"), source ? source->name : rule.text},
                                {QStringLiteral("warning"), ruleWarning(rule)}});
    }

    QVariantMap draft;
    if (m_draft) {
        const QList<Range> ranges =
            m_draft->refusal.isEmpty() ? QList<Range>() : refusalRanges(m_draft->parts, m_draft->text);
        const bool unsafe = m_draft->refusal == QLatin1String("unsafe");
        const QString message = tooLong(*m_draft) ? kTooLong : m_editorMessage;
        draft = {{QStringLiteral("ruleId"), m_draft->ruleId},
                 {QStringLiteral("text"), m_draft->text},
                 {QStringLiteral("canSave"), canSave(*m_draft)},
                 {QStringLiteral("message"), message},
                 {QStringLiteral("messageIsError"), message != kDeletedElsewhere},
                 {QStringLiteral("changedElsewhere"),
                  m_draft->changedElsewhere ? QVariant(*m_draft->changedElsewhere) : QVariant()},
                 {QStringLiteral("unsafeRanges"), rangeList(unsafe ? ranges : QList<Range>())},
                 {QStringLiteral("notRuleRanges"), rangeList(unsafe ? QList<Range>() : ranges)},
                 {QStringLiteral("help"),
                  marksHelp(unsafe ? QStringLiteral("Kivi can't use ") : QStringLiteral("Not a rule: "),
                            ranges, m_draft->text)}};
    }

    QVariantList suggestions;
    const QList<StyleSuggestion> group = styleSuggestions(m_group);
    for (const StyleSuggestion &suggestion : group) {
        if (m_suggestionLimit >= 0 && suggestions.size() >= m_suggestionLimit)
            break;
        if (!isAdded(suggestion.id))
            suggestions.append(styleSuggestionCard(suggestion));
    }

    const QStringList excluded = m_pending && m_pending->excluded ? *m_pending->excluded : m_excluded;
    const auto inherited = [this, &excluded](const QList<StyleRule> &source) {
        QVariantList list;
        for (const StyleRule &rule : source) {
            list.append(QVariantMap{{QStringLiteral("id"), rule.id},
                                    {QStringLiteral("text"), rule.text},
                                    {QStringLiteral("on"), !excluded.contains(rule.id)},
                                    {QStringLiteral("error"), m_toggleErrors.value(rule.id)}});
        }
        return list;
    };

    return {{QStringLiteral("count"), int(rules.size())},
            {QStringLiteral("readable"), m_hasRuleRecords && m_rules.has_value()},
            {QStringLiteral("rules"), rows},
            {QStringLiteral("draft"), draft},
            {QStringLiteral("saving"), saving},
            {QStringLiteral("locked"), saving || !canWrite()},
            {QStringLiteral("atLimit"), atLimit},
            {QStringLiteral("canAdd"),
             canWrite() && !saving && !atLimit && !(m_draft && m_draft->ruleId.isEmpty())},
            {QStringLiteral("listMessage"), m_listMessage},
            {QStringLiteral("listMessageIsError"), m_listMessage != kSavedAsWritten},
            {QStringLiteral("suggestions"), suggestions},
            {QStringLiteral("addingSuggestion"), m_addingSuggestion},
            {QStringLiteral("canAddSuggestion"),
             canWrite() && !saving && !m_draft && !atLimit && m_addingSuggestion.isEmpty()},
            {QStringLiteral("voiceRules"), inherited(m_voiceRules)},
            {QStringLiteral("globalRules"), inherited(m_globalRules)},
            {QStringLiteral("canToggleInherited"), canWrite() && !saving}};
}

void StyleRulesModel::beginDraft(const QString &ruleId) {
    if (m_draft && m_draft->ruleId == ruleId)
        return;
    const QList<StyleRule> rules = listedRules();
    Draft draft;
    if (const StyleRule *rule = findRule(rules, ruleId)) {
        draft.ruleId = rule->id;
        draft.text = rule->text;
        draft.originalText = rule->text;
    }
    draft.openedRevision = m_revision;
    m_draft = draft;
    m_editorMessage.clear();
    m_listMessage.clear();
    emit changed();
}

void StyleRulesModel::updateDraft(const QString &text) {
    if (!m_draft || m_draft->text == text)
        return;
    if (!m_draft->refusal.isEmpty())
        m_editorMessage.clear();
    m_draft->text = text;
    m_draft->refusal.clear();
    m_draft->parts = QJsonArray();
    emit changed();
}

void StyleRulesModel::discardDraft() {
    if (!m_draft && m_editorMessage.isEmpty())
        return;
    m_draft.reset();
    m_editorMessage.clear();
    emit changed();
}

void StyleRulesModel::saveDraft() {
    if (!m_draft || m_pending || m_draft->text.trimmed().isEmpty())
        return;
    m_draft->refusal.clear();
    m_draft->parts = QJsonArray();
    const QString text = m_draft->text.trimmed();
    const QList<StyleRule> rules = listedRules();

    Pending pending;
    pending.fromDraft = true;
    pending.sent = *m_draft;
    if (m_draft->ruleId.isEmpty()) {
        const bool duplicate = std::any_of(rules.begin(), rules.end(), [&text](const StyleRule &rule) {
            return rule.text.trimmed() == text;
        });
        if (duplicate) {
            m_draft.reset();
            emit changed();
            return;
        }
        pending.inputs = ruleInputs(rules);
        pending.inputs.append(ruleInput(QString(), text, QString()));
    } else {
        if (!findRule(rules, m_draft->ruleId)) {
            m_draft->ruleId.clear();
            m_draft->originalText.clear();
            m_draft->changedElsewhere.reset();
            m_editorMessage = kDeletedElsewhere;
            emit changed();
            return;
        }
        for (const StyleRule &rule : rules) {
            if (rule.id != m_draft->ruleId) {
                pending.inputs.append(ruleInput(rule.id, rule.text, rule.suggestionId));
                continue;
            }
            // SXSuggestions.KeptId: an edit drops the suggestion it came from.
            const StyleSuggestion *source = styleSuggestionById(rule.suggestionId);
            const bool kept = !rule.suggestionId.isEmpty()
                              && (source ? source->text : rule.text).trimmed() == text;
            pending.inputs.append(ruleInput(rule.id, text, kept ? rule.suggestionId : QString()));
        }
    }
    send(pending, m_draft->openedRevision);
}

void StyleRulesModel::addSuggestion(const QString &suggestionId) {
    const StyleSuggestion *suggestion = styleSuggestionById(suggestionId);
    if (!suggestion || isAdded(suggestionId) || !m_addingSuggestion.isEmpty() || m_draft || m_pending)
        return;
    Pending pending;
    pending.inputs = ruleInputs(listedRules());
    pending.inputs.append(ruleInput(QString(), suggestion->text, suggestion->id));
    m_addingSuggestion = suggestion->id;
    if (!send(pending, m_revision)) {
        m_addingSuggestion.clear();
        emit changed();
    }
}

void StyleRulesModel::deleteRule(const QString &ruleId) {
    const QList<StyleRule> rules = listedRules();
    if (!findRule(rules, ruleId) || m_pending)
        return;
    Pending pending;
    pending.deletedRuleId = ruleId;
    for (const StyleRule &rule : rules) {
        if (rule.id != ruleId)
            pending.inputs.append(ruleInput(rule.id, rule.text, rule.suggestionId));
    }
    send(pending, m_revision);
}

void StyleRulesModel::setInheritedRule(const QString &ruleId, bool on) {
    if (m_scope != QLatin1String("app") || m_pending || !canWrite())
        return;
    QStringList excluded = m_excluded;
    excluded.removeAll(ruleId);
    if (!on)
        excluded.append(ruleId);
    m_toggleErrors.remove(ruleId);
    Pending pending;
    pending.inputs = ruleInputs(listedRules());
    pending.toggledRuleId = ruleId;
    pending.excluded = excluded;
    if (!send(pending, m_revision)) {
        m_toggleErrors.insert(ruleId, m_listMessage.isEmpty() ? kToggleFailed : m_listMessage);
        m_listMessage.clear();
        emit changed();
    }
}

void StyleRulesModel::setLine(const QString &message, bool editorOpen) {
    if (editorOpen && m_draft)
        m_editorMessage = message;
    else
        m_listMessage = message;
}

// SaveRuleRecordsAsync: the local checks, then the request.
bool StyleRulesModel::send(Pending pending, qint64 baseRevision) {
    pending.saved = listedRules();
    QString refused;
    if (!canWrite())
        refused = kNotLoaded;
    for (const QJsonValue &value : std::as_const(pending.inputs)) {
        const QJsonObject input = value.toObject();
        const StyleRule *was = findRule(pending.saved, input.value(QStringLiteral("id")).toString());
        if (refused.isEmpty()
            && isTooLong(input.value(QStringLiteral("text")).toString(), was ? was->text : QString()))
            refused = kTooLong;
    }
    if (refused.isEmpty() && pending.inputs.size() > kMaxRules
        && pending.inputs.size() > pending.saved.size())
        refused = kTooMany;
    if (!refused.isEmpty()) {
        setLine(refused, pending.fromDraft);
        emit changed();
        return false;
    }

    QJsonObject body{{QStringLiteral("scope"), m_scope},
                     {QStringLiteral("rules"), pending.inputs},
                     {QStringLiteral("base_revision"), baseRevision}};
    if (m_scope == QLatin1String("persona"))
        body.insert(QStringLiteral("persona_slug"), m_target);
    else if (m_scope == QLatin1String("app"))
        body.insert(QStringLiteral("bundle_id"), m_target);
    if (pending.excluded)
        body.insert(QStringLiteral("excluded_rule_ids"), QJsonArray::fromStringList(*pending.excluded));

    m_editorMessage.clear();
    m_listMessage.clear();
    m_pending = pending;
    emit changed();
    emit saveRequested(body);
    return true;
}

bool StyleRulesModel::confirmSend() {
    if (!m_pending)
        return false;
    if (ruleInputs(listedRules()) == ruleInputs(m_pending->saved))
        return true;
    setLine(kChanged, m_pending->fromDraft);
    finishPending(false);
    emit refreshNeeded();
    return false;
}

void StyleRulesModel::applyRules(const std::optional<QList<StyleRule>> &rules, qint64 revision) {
    m_rules = rules;
    m_revision = revision;
    if (!rules)
        emit refreshNeeded();
}

void StyleRulesModel::finishPending(bool saved) {
    const Pending pending = *m_pending;
    m_pending.reset();
    m_addingSuggestion.clear();
    if (saved && m_draft) {
        const bool sentDraft = pending.fromDraft && m_draft->ruleId == pending.sent.ruleId
                               && m_draft->text == pending.sent.text;
        const bool deletedDraft =
            !pending.deletedRuleId.isEmpty() && m_draft->ruleId == pending.deletedRuleId;
        if (sentDraft || deletedDraft)
            m_draft.reset();
    }
    if (!saved && !pending.toggledRuleId.isEmpty()) {
        m_toggleErrors.insert(pending.toggledRuleId,
                              m_listMessage.isEmpty() ? kToggleFailed : m_listMessage);
        m_listMessage.clear();
    }
    emit changed();
}

void StyleRulesModel::saveSucceeded(const QJsonObject &response) {
    if (!m_pending)
        return;
    const QJsonValue page = response.value(QStringLiteral("page"));
    const bool complete = !(response.contains(QStringLiteral("page")) && page.isNull())
                          && (!response.value(QStringLiteral("saved")).toBool()
                              || (response.contains(QStringLiteral("rules"))
                                  && response.contains(QStringLiteral("rules_revision"))));
    if (!complete) {
        emit refreshNeeded();
    } else {
        applyRules(decodeRules(response.value(QStringLiteral("rules"))),
                   response.value(QStringLiteral("rules_revision")).toInteger());
        const QString key = m_scope == QLatin1String("persona") ? QStringLiteral("persona")
                            : m_scope == QLatin1String("app")   ? QStringLiteral("app")
                                                                : QString();
        const QJsonObject place = response.value(key).toObject();
        if (const auto rules = decodeRules(place.value(QStringLiteral("rules")))) {
            m_rules = rules;
            m_revision = place.value(QStringLiteral("rules_revision")).toInteger();
        }
        if (m_scope == QLatin1String("app")) {
            if (place.contains(QStringLiteral("excluded_rule_ids"))) {
                m_excluded.clear();
                const QJsonArray ids = place.value(QStringLiteral("excluded_rule_ids")).toArray();
                for (const QJsonValue &id : ids)
                    m_excluded.append(id.toString());
            } else if (m_pending->excluded) {
                m_excluded = *m_pending->excluded;
            }
        }
        if (response.value(QStringLiteral("saved_as_typed")).toBool())
            m_listMessage = kSavedAsWritten;
    }
    finishPending(true);
}

// HandleRuleSaveFailure and FailureMessage: the line for a failed save.
QString StyleRulesModel::failureLine(int status, const QByteArray &body, bool offline) {
    const QJsonObject object = QJsonDocument::fromJson(body).object();
    const QString code = object.value(QStringLiteral("error")).toString();
    const auto is = [status, &code](int expected, const char *name) {
        return status == expected && code == QLatin1String(name);
    };

    if (is(409, "rules_changed")) {
        const auto current = decodeRules(object.value(QStringLiteral("rules")));
        const qint64 revision = object.value(QStringLiteral("rules_revision")).toInteger();
        m_rules = current;
        m_revision = revision;
        QString line = kChanged;
        if (m_draft) {
            m_draft->openedRevision = revision;
            if (!m_draft->ruleId.isEmpty()) {
                const QList<StyleRule> rules = current.value_or(QList<StyleRule>());
                if (const StyleRule *rule = findRule(rules, m_draft->ruleId)) {
                    m_draft->changedElsewhere = rule->text == m_draft->originalText
                                                    ? std::nullopt
                                                    : std::optional<QString>(rule->text);
                    m_draft->originalText = rule->text;
                } else {
                    m_draft->ruleId.clear();
                    m_draft->originalText.clear();
                    line = kDeletedElsewhere;
                }
            }
        }
        emit refreshNeeded();
        return line;
    }

    if (is(422, "rule_unsafe") || is(422, "rule_not_a_rule")) {
        const QJsonArray unsafeParts = namedParts(object.value(QStringLiteral("unsafe_parts")));
        const bool unsafe = code == QLatin1String("rule_unsafe") || !unsafeParts.isEmpty();
        if (m_draft) {
            const QJsonValue index = object.value(QStringLiteral("rule_index"));
            const int position = index.isDouble() ? index.toInt(-1) : -1;
            QJsonObject rejected;
            if (position >= 0 && position < m_pending->inputs.size()) {
                rejected = m_pending->inputs.at(position).toObject();
            } else {
                const QString id = object.value(QStringLiteral("rule_id")).toString().trimmed();
                for (const QJsonValue &input : std::as_const(m_pending->inputs)) {
                    if (!id.isEmpty() && input.toObject().value(QStringLiteral("id")).toString() == id)
                        rejected = input.toObject();
                }
            }
            const QString text = rejected.value(QStringLiteral("text")).toString();
            if (rejected.isEmpty() || text.trimmed() == m_draft->text.trimmed()) {
                m_draft->refusal = unsafe ? QStringLiteral("unsafe") : QStringLiteral("not_a_rule");
                m_draft->parts =
                    unsafe ? unsafeParts
                           : namedParts(object.value(QStringLiteral("not_rule_parts")));
            }
        }
        return unsafe ? kUnsafe : kNotARule;
    }

    if (is(413, "rules_too_long"))
        return kTooLong;
    if (is(413, "too_many_rules"))
        return kTooMany;
    if (is(413, "rules_scope_too_long"))
        return kScopeTooLong;
    if (is(413, "rules_stack_too_long"))
        return object.value(QStringLiteral("message")).toString(kStackTooLong);
    if (status == 408 || status == 503)
        return kUnavailable;

    const StyleFailure failure = styleFailureKind(status, body, offline);
    if (failure == StyleFailure::Offline || failure == StyleFailure::Unreachable
        || failure == StyleFailure::Server) {
        emit refreshNeeded();
        return QStringLiteral("We couldn't confirm this saved. ") + styleFailureCause(failure)
               + QStringLiteral(" We'll show your rules as they are.");
    }
    if (styleFailureOwesRead(failure))
        emit refreshNeeded();
    return styleFailureMessage(failure, kNotSaved);
}

void StyleRulesModel::saveFailed(int status, const QByteArray &body, bool offline) {
    if (!m_pending)
        return;
    setLine(failureLine(status, body, offline), m_pending->fromDraft);
    finishPending(false);
}

} // namespace Kivi
