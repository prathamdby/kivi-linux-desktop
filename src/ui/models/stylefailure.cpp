#include "ui/models/stylefailure.h"

#include "ui/models/rulemarks.h"
#include "ui/models/styleruleeditor.h"
#include "ui/models/text.h"

#include <QJsonDocument>
#include <QJsonObject>

#include <optional>

using namespace Qt::StringLiterals;

namespace kivi::ui {

namespace {

enum class Kind { Offline, Unreachable, Server, Session, RouteMissing, StyleGone, Refused };

QJsonObject bodyOf(const QString &serverText) {
    return QJsonDocument::fromJson(serverText.toUtf8()).object();
}

Kind kindOf(int status, const QString &serverText, bool offline) {
    if (status <= 0)
        return offline ? Kind::Offline : Kind::Unreachable;
    if (status == 401)
        return Kind::Session;
    if (status == 404) {
        const QString code = bodyOf(serverText).value(u"error"_s).toString().toLower();
        if (code.isEmpty() || code == u"not found"_s || code == u"not_found"_s)
            return Kind::RouteMissing;
        return Kind::StyleGone;
    }
    if (status == 408)
        return Kind::Unreachable;
    if (status >= 400 && status < 500 && status != 429)
        return Kind::Refused;
    return Kind::Server;
}

// The answers only a save of rules has a sentence of its own for.
std::optional<Message> rulesAnswer(int status, const QString &serverText) {
    const QJsonObject body = bodyOf(serverText);
    const QString code = body.value(u"error"_s).toString();
    if (status == 422) {
        const RuleRefusal refusal = RuleMarks::refusal(serverText);
        if (refusal == RuleRefusal::Unsafe)
            return Message{QT_TRANSLATE_NOOP(
                "Kivi", "This rule was flagged as unsafe. Rules can only describe how your text should look, not "
                        "ask Kivi to do something. Edit and try saving again.")};
        if (refusal == RuleRefusal::NotARule)
            return Message{QT_TRANSLATE_NOOP(
                "Kivi", "Kivi can't use this rule. A custom rule should tell Kivi how your text should look in "
                        "specific scenarios.")};
    }
    if (status == 409 && code == u"rules_changed"_s)
        return StyleFailure::rulesChanged();
    if (status == 413 && code == u"rules_too_long"_s)
        return StyleRuleEditor::tooLongNote();
    if (status == 413 && code == u"too_many_rules"_s)
        return StyleRuleEditor::tooManyNote();
    if (status == 413 && code == u"rules_scope_too_long"_s)
        return Message{QT_TRANSLATE_NOOP(
            "Kivi", "These rules are too long together. Remove or shorten some and save again.")};
    if (status == 413 && code == u"rules_stack_too_long"_s) {
        const QString message = body.value(u"message"_s).toString();
        if (!message.trimmed().isEmpty())
            return Message::text(message);
        return Message{QT_TRANSLATE_NOOP(
            "Kivi", "These rules are too long together. Shorten this rule or remove another.")};
    }
    if (status == 408 || status == 503)
        return Message{QT_TRANSLATE_NOOP("Kivi", "Couldn't save right now. Please try again in a moment.")};
    return std::nullopt;
}

Message cause(Kind kind) {
    if (kind == Kind::Offline)
        return {QT_TRANSLATE_NOOP("Kivi", "You're offline. Connect to the internet and try again.")};
    if (kind == Kind::Unreachable)
        return {QT_TRANSLATE_NOOP("Kivi", "We couldn't connect. Check your internet and try again.")};
    if (kind == Kind::Refused)
        return {QT_TRANSLATE_NOOP("Kivi", "We refreshed your styles, so try again.")};
    return {QT_TRANSLATE_NOOP("Kivi", "We had a problem on our side. Try again in a moment.")};
}

Message joined(const Message &first, const Message &second) {
    return Message::text(shown(first) + u' ' + shown(second));
}

} // namespace

Message StyleFailure::from(int status, const QString &serverText, bool offline, const Message &action) {
    const bool savingRules = action.isEmpty();
    if (savingRules) {
        if (const std::optional<Message> answer = rulesAnswer(status, serverText))
            return *answer;
    }
    const Kind kind = kindOf(status, serverText, offline);
    switch (kind) {
    case Kind::Session:
        return {QT_TRANSLATE_NOOP("Kivi", "You were signed out, so this didn't save. Sign in and try again.")};
    case Kind::RouteMissing:
        return {QT_TRANSLATE_NOOP("Kivi", "Styles aren't available yet. Try again later.")};
    case Kind::StyleGone:
        return {QT_TRANSLATE_NOOP("Kivi",
                                  "That style was removed, so we refreshed your styles. Pick another one.")};
    case Kind::Refused:
        return joined(savingRules ? Message{QT_TRANSLATE_NOOP(
                                        "Kivi", "We couldn't save your rules. Your saved rules haven't changed.")}
                                  : action,
                      cause(kind));
    case Kind::Offline:
    case Kind::Unreachable:
    case Kind::Server:
        break;
    }
    if (!savingRules)
        return joined(action, cause(kind));
    return {QT_TRANSLATE_NOOP("Kivi", "We couldn't confirm this saved. %1 We'll show your rules as they are."),
            {shown(cause(kind))}};
}

bool StyleFailure::rulesOweRead(int status, const QString &serverText) {
    if (status == 409 && bodyOf(serverText).value(u"error"_s).toString() == u"rules_changed"_s)
        return true;
    if (rulesAnswer(status, serverText))
        return false;
    const Kind kind = kindOf(status, serverText, false);
    return kind != Kind::Session && kind != Kind::RouteMissing;
}

Message StyleFailure::rulesChanged() {
    return {QT_TRANSLATE_NOOP(
        "Kivi", "These rules changed on another device, so this didn't save. Here they are now; try again.")};
}

} // namespace kivi::ui
