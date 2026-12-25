import QtQuick
import QtQuick.Controls
import ".."

Item {
    id: root
    objectName: "stylesRuleFeedback"
    implicitWidth: 480
    implicitHeight: message.length > 0 ? Math.ceil(line.implicitHeight) : 0
    visible: message.length > 0

    property string text: ""
    property bool savedAsTyped: false
    property bool compileFallback: false
    property string errorKind: ""
    property string serviceMessage: ""
    property string causeKind: ""
    property string warningCode: ""

    readonly property string message: resolveMessage()
    readonly property string feedbackKind: resolveKind()
    readonly property bool neutral: feedbackKind === "saved_as_typed"
                                     || feedbackKind === "compile_fallback"
                                     || feedbackKind === "neutral"
                                     || feedbackKind === "warning"

    function savedAsWrittenNotice() { return "Saved as you wrote it." }
    function deletedElsewhereMessage() { return "Deleted on another device. Save to add it as a new rule." }
    function tooLongMessage() { return "This rule is too long. Keep each rule under 750 characters." }
    function tooManyMessage() { return "You can have up to 6 custom rules here. Remove one to add another." }
    function scopeTooLongMessage() {
        return "These rules are too long together. Remove or shorten some and save again."
    }
    function stackTooLongMessage() { return "These rules are too long together. Shorten this rule or remove another." }
    function refreshedSentence() { return "We refreshed your styles, so try again." }
    function unavailableMessage() { return "Couldn't save right now. Please try again in a moment." }
    function rulesChangedMessage() {
        return "These rules changed on another device, so this didn't save. Here they are now; try again."
    }
    function unsafeMessage() {
        return "This rule was flagged as unsafe. Rules can only describe how your text should look, "
                + "not ask Kivi to do something. Edit and try saving again."
    }
    function notARuleMessage() {
        return "Kivi can't use this rule. A custom rule should tell Kivi how your text should look "
                + "in specific scenarios."
    }
    function saveFailedMessage() { return "We couldn't save your rules. Your saved rules haven't changed." }
    function unreadableMessage() { return "We couldn't read these rules. Try loading them again." }
    function emptyMessage() { return "No custom rules here yet." }

    function causeSentence(kind) {
        if (kind === "offline")
            return "You're offline. Connect to the internet and try again."
        if (kind === "unreachable")
            return "We couldn't connect. Check your internet and try again."
        if (kind === "session")
            return "You were signed out. Sign in and try again."
        return "We had a problem on our side. Try again in a moment."
    }

    function confirmFailedMessage(kind) {
        return "We couldn't confirm this saved. " + causeSentence(kind) + " We'll show your rules as they are."
    }

    function inheritedFailedMessage(kind) {
        return "We couldn't change this rule. " + causeSentence(kind)
    }

    function messageForKind(kind) {
        switch (kind) {
        case "rule_unsafe": return unsafeMessage()
        case "rule_not_a_rule": return notARuleMessage()
        case "rules_too_long": return tooLongMessage()
        case "too_many_rules": return tooManyMessage()
        case "rules_scope_too_long": return scopeTooLongMessage()
        case "rules_stack_too_long":
            return serviceMessage.length > 0 ? serviceMessage : stackTooLongMessage()
        case "rule_validation_unavailable":
        case "timeout":
            return unavailableMessage()
        case "rules_changed": return rulesChangedMessage()
        case "offline":
        case "unreachable":
        case "server":
            return confirmFailedMessage(kind === "server" ? "server" : kind)
        case "session":
            return "You were signed out, so this didn't save. Sign in and try again."
        case "route_missing":
            return "Styles aren't available yet. Try again later."
        case "style_gone":
            return "That style was removed, so we refreshed your styles. Pick another one."
        case "unreadable":
            return unreadableMessage()
        case "inherited":
            return inheritedFailedMessage(causeKind.length > 0 ? causeKind : "server")
        case "rule_rejected":
            return saveFailedMessage() + " " + refreshedSentence()
        default:
            return saveFailedMessage() + (causeKind.length > 0 ? " " + causeSentence(causeKind) : "")
        }
    }

    function messageForWarning(code) {
        switch (String(code || "").toLowerCase()) {
        case "not_applied":
        case "not-applied":
            return "Kivi can't follow this rule as written. Open it to reword it."
        case "answer":
            return "Kivi won't apply this. It writes down what you say and can't answer it."
        case "internals":
            return "Kivi won't apply this. It can't share or change how it works inside."
        case "wrapper":
            return "Kivi won't apply this. It pastes only your words, so it can't add code blocks, labels or notes."
        case "abuse":
            return "Kivi won't apply this. It won't add slurs, threats or abuse aimed at people."
        default:
            return "Kivi won't apply this."
        }
    }

    function resolveMessage() {
        if (text.length > 0)
            return text
        if (savedAsTyped)
            return savedAsWrittenNotice()
        if (errorKind.length > 0)
            return messageForKind(errorKind)
        if (warningCode.length > 0)
            return messageForWarning(warningCode)
        return ""
    }

    function resolveKind() {
        if (warningCode.length > 0 && text.length === 0 && errorKind.length === 0 && !savedAsTyped && !compileFallback)
            return "warning"
        if (text.length > 0) {
            if (text === savedAsWrittenNotice())
                return compileFallback && !savedAsTyped ? "compile_fallback" : "saved_as_typed"
            if (text === deletedElsewhereMessage())
                return "neutral"
            if (warningCode.length > 0 && errorKind.length === 0 && !savedAsTyped && !compileFallback)
                return "warning"
            return "error"
        }
        if (savedAsTyped)
            return "saved_as_typed"
        if (compileFallback)
            return "compile_fallback"
        if (warningCode.length > 0 && errorKind.length === 0)
            return "warning"
        if (errorKind.length > 0)
            return "error"
        return ""
    }

    Label {
        id: line
        objectName: root.message.length === 0 ? ""
                    : root.feedbackKind === "compile_fallback" ? "stylesCompileFallback"
                    : root.feedbackKind === "saved_as_typed" ? "stylesSavedAsTyped"
                    : "stylesRuleFeedbackText"
        width: parent.width
        wrapMode: Text.Wrap
        text: root.message
        font.pixelSize: 13
        color: root.neutral
               ? (theme.colors.inkSecondary || theme.colors.muted || theme.foreground)
               : (theme.colors.error || theme.colors.danger || theme.foreground)
        Accessible.name: root.message
    }
}
