#include "ui/models/stylerulerows.h"

#include "ui/models/styleapprecords.h"
#include "ui/models/text.h"

#include <utility>

using namespace Qt::StringLiterals;

namespace kivi::ui {

namespace {

struct Marked {
    QString text;
    QVariantList ranges;
};

// Takes the braces out of an example and keeps where the words between them stand.
Marked unbraced(const QString &braced) {
    Marked out;
    qsizetype start = 0;
    for (const QChar ch : braced) {
        if (ch == u'{')
            start = out.text.size();
        else if (ch == u'}')
            out.ranges.append(QVariantMap{{u"start"_s, start}, {u"length"_s, out.text.size() - start}});
        else
            out.text += ch;
    }
    return out;
}

QVariantList rangeList(const QVector<RuleRange> &ranges) {
    QVariantList list;
    for (const RuleRange &range : ranges)
        list.append(QVariantMap{{u"start"_s, range.start}, {u"length"_s, range.length}});
    return list;
}

QString say(const char *sentence, const QStringList &args = {}) {
    return shown(Message{sentence, args});
}

QString infoFor(const StylePlace &place) {
    if (place.scope == u"everywhere"_s)
        return say(QT_TRANSLATE_NOOP("Kivi",
                                     "Custom rules that apply in every app on top of each style’s own rules."));
    const QString where = place.scope == u"app"_s ? place.appName
                                                  : shown(StyleVoices::copy(place.voice).appsPhrase);
    return say(QT_TRANSLATE_NOOP("Kivi", "Specific instructions for Kivi’s writing style in %1.\n"
                                         "For example, “Never use exclamation marks.”"),
               {where});
}

QString inheritedIntro(const StylePlace &place) {
    const QString app = place.appNamed ? place.appName : shown(styleUnnamedApp());
    const QString voice = shown(StyleVoices::copy(place.voice).title).toLower();
    if (place.voiceRules.isEmpty())
        return say(QT_TRANSLATE_NOOP(
                       "Kivi", "Toggle on and off specific global custom rules. These toggles apply in %1 only."),
                   {app});
    if (place.globalRules.isEmpty())
        return say(QT_TRANSLATE_NOOP("Kivi", "Toggle on and off specific %1 custom rules. These toggles apply in "
                                             "%2 only."),
                   {voice, app});
    return say(QT_TRANSLATE_NOOP("Kivi", "Toggle on and off specific global and %1 custom rules. These toggles "
                                         "apply in %2 only."),
               {voice, app});
}

} // namespace

QVariantList styleRuleRows(const QVector<StyleRule> &rules, const QString &editingId, const QString &confirmingId) {
    QVariantList rows;
    for (const StyleRule &rule : rules) {
        const std::optional<StyleSuggestion> source = StyleSuggestions::source(rule.suggestionId, rule.text);
        const QString title = source ? shown(source->title) : rule.text;
        const QString warning = shown(rule.warning);
        rows.append(QVariantMap{{u"id"_s, rule.id},
                                {u"text"_s, rule.text},
                                {u"title"_s, title},
                                {u"warning"_s, warning},
                                {u"accessibleName"_s, warning.isEmpty() ? title : title + u". "_s + warning},
                                {u"editing"_s, rule.id == editingId},
                                {u"confirming"_s, rule.id == confirmingId}});
    }
    return rows;
}

QVariantList styleSuggestionRows(const QVector<StyleSuggestion> &cards, const QString &addingId) {
    QVariantList rows;
    for (const StyleSuggestion &card : cards) {
        const Marked before = unbraced(shown(card.before));
        const Marked after = unbraced(shown(card.after));
        rows.append(QVariantMap{
            {u"id"_s, card.id},
            {u"title"_s, shown(card.shortTitle)},
            {u"before"_s, before.text},
            {u"beforeRanges"_s, before.ranges},
            {u"after"_s, after.text},
            {u"afterRanges"_s, after.ranges},
            {u"accessibleName"_s,
             say(QT_TRANSLATE_NOOP("Kivi", "Add suggested custom rule: %1. For example, %2 becomes %3"),
                 {shown(card.title), before.text, after.text})},
            {u"busy"_s, card.id == addingId}});
    }
    return rows;
}

QVariantMap styleRuleListMap(const StylePlace &place, const RuleListState &state) {
    const bool everywhere = place.scope == u"everywhere"_s;
    const bool readable = place.rules.has_value();
    const qsizetype count = readable ? place.rules->size() : 0;
    const QString limit = QString::number(StyleRuleEditor::ruleLimit());
    const bool full = count >= StyleRuleEditor::ruleLimit();
    return {
        // The global list has no card around it, so unreadable rules hide it.
        {u"shown"_s, place.hasRecords && (readable || !everywhere)},
        {u"readable"_s, readable},
        {u"unreadable"_s,
         readable ? QString()
                  : say(QT_TRANSLATE_NOOP("Kivi", "We couldn't read these rules. Try loading them again."))},
        {u"label"_s, everywhere ? say(QT_TRANSLATE_NOOP("Kivi", "Global custom rules"))
                                : say(QT_TRANSLATE_NOOP("Kivi", "Custom rules"))},
        {u"count"_s, u"(%1/%2)"_s.arg(QString::number(count), limit)},
        {u"countAccessible"_s,
         say(QT_TRANSLATE_NOOP("Kivi", "%1 of %2 rules"), {QString::number(count), limit})},
        {u"info"_s, infoFor(place)},
        {u"suggestionsLabel"_s, everywhere ? say(QT_TRANSLATE_NOOP("Kivi", "Suggested custom rules"))
                                           : say(QT_TRANSLATE_NOOP("Kivi", "Suggested rules"))},
        {u"empty"_s, readable && count == 0 && !state.drafting
                         ? say(QT_TRANSLATE_NOOP("Kivi", "No custom rules here yet."))
                         : QString()},
        {u"message"_s, shown(state.line.text)},
        {u"messageIsError"_s, state.line.isError},
        {u"saving"_s, state.saving},
        {u"locked"_s, state.locked},
        {u"canAdd"_s, state.canAdd},
        {u"addTip"_s, full ? shown(StyleRuleEditor::tooManyNote()) : QString()},
        {u"canAddSuggestion"_s, state.canAddSuggestion},
        {u"confirmingId"_s, state.confirmingId}};
}

QVariantMap styleRuleEditorMap(const StylePlace &place, const RuleEditorState &state) {
    const StyleRuleGate gate = StyleRuleEditor::gate(state.draft);
    const bool unsafe = gate.refusal == RuleRefusal::Unsafe;
    QString placeholder = say(QT_TRANSLATE_NOOP("Kivi", "Rule"));
    if (state.draft.isNew)
        placeholder = place.scope == u"everywhere"_s
                          ? say(QT_TRANSLATE_NOOP("Kivi", "e.g. never use exclamation marks"))
                          : say(QT_TRANSLATE_NOOP("Kivi", "e.g. keep messages short, skip sign-offs"));
    return {{u"open"_s, state.open},
            {u"ruleId"_s, state.ruleId},
            {u"placeholder"_s, placeholder},
            {u"noteIsError"_s, state.noteIsError},
            {u"changedElsewhere"_s,
             state.changedElsewhere
                 ? say(QT_TRANSLATE_NOOP("Kivi", "Changed on another device: %1"), {*state.changedElsewhere})
                 : QString()},
            {u"unsafeRanges"_s, unsafe ? rangeList(gate.marks) : QVariantList()},
            {u"notRuleRanges"_s, unsafe ? QVariantList() : rangeList(gate.marks)},
            {u"help"_s, shown(gate.help)}};
}

QVariantMap inheritedRuleMap(const StylePlace &place, const QStringList &excluded,
                             const QHash<QString, Message> &errors, bool canToggle) {
    if (place.scope != u"app"_s || !place.rules || (place.voiceRules.isEmpty() && place.globalRules.isEmpty()))
        return {};
    const QString off = say(QT_TRANSLATE_NOOP("Kivi", "Off in %1"),
                            {place.appNamed ? place.appName : shown(styleUnnamedApp())});
    QVariantList groups;
    const std::pair<QString, const QVector<StyleRule> &> sources[] = {
        {say(QT_TRANSLATE_NOOP("Kivi", "From %1"), {shown(StyleVoices::copy(place.voice).title)}),
         place.voiceRules},
        {say(QT_TRANSLATE_NOOP("Kivi", "From global rules")), place.globalRules}};
    for (const auto &[title, rules] : sources) {
        if (rules.isEmpty())
            continue;
        QVariantList rows;
        for (const StyleRule &rule : rules) {
            const bool on = !excluded.contains(rule.id);
            rows.append(QVariantMap{{u"id"_s, rule.id},
                                    {u"text"_s, rule.text},
                                    {u"on"_s, on},
                                    {u"offLabel"_s, on ? QString() : off},
                                    {u"error"_s, shown(errors.value(rule.id))}});
        }
        groups.append(QVariantMap{{u"title"_s, title}, {u"rules"_s, rows}});
    }
    return {{u"intro"_s, inheritedIntro(place)}, {u"groups"_s, groups}, {u"canToggle"_s, canToggle}};
}

} // namespace kivi::ui
