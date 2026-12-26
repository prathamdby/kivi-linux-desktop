#include "desktop/a11y/field.h"

#include "core/screen.h"
#include "core/timings.h"
#include "desktop/a11y/decode.h"
#include "desktop/targets.h"

#include <QSet>

#include <algorithm>

namespace kivi::desktop {
namespace {

void fillCaret(Budget &budget, FieldState &field, const Ref &ref, const QString &text) {
    const std::optional<int> caret = numberProperty(budget, ref, kText, QStringLiteral("CaretOffset"));
    if (caret && *caret >= 0)
        field.caret = utf16At(text, *caret);
    const std::optional<int> selections = integer(budget.call(ref, kText, QStringLiteral("GetNSelections")));
    if (!selections || *selections <= 0)
        return;
    int start = 0;
    int end = 0;
    if (!selectionOf(budget.call(ref, kText, QStringLiteral("GetSelection"), {0}), &start, &end))
        return;
    if (end < start)
        std::swap(start, end);
    field.selectionStart = utf16At(text, start);
    const QString selected = readText(budget, ref, start, qMin(end, start + kMaxFieldSelectionChars + 8));
    field.selection = cap(selected, kMaxFieldSelectionChars);
}

bool fillValue(Budget &budget, FieldState &field, Kivi::FocusedField &wire, const Ref &ref) {
    const std::optional<int> count = numberProperty(budget, ref, kText, QStringLiteral("CharacterCount"));
    if (budget.timedOut())
        return false;
    if (count && *count >= 0) {
        QString text;
        bool readable = *count == 0;
        if (!readable) {
            const int wanted = qMin(*count, kMaxFieldChars + 8);
            const CallReply textReply = budget.call(ref, kText, QStringLiteral("GetText"), {0, wanted});
            if (budget.timedOut())
                return false;
            if (textReply.ok) {
                text = first(textReply).toString();
                readable = true;
            }
        }
        if (readable) {
            field.value = cap(text, kMaxFieldChars);
            fillCaret(budget, field, ref, text);
            wire.value = cap(*field.value, kMaxFocusedValueChars);
        }
        return true;
    }
    if (!count) {
        const QString number = valueNumber(budget, ref);
        if (!number.isEmpty()) {
            field.value = number;
            wire.value = number;
        }
        return true;
    }
    field.value = QString();
    return true;
}

} // namespace

std::optional<Node> focusedNode(Budget &budget, const Target &target) {
    QList<Ref> queue;
    queue.append(target.frame.valid() ? target.frame : target.app);
    QSet<QString> seen;
    int head = 0;
    while (head < queue.size() && seen.size() < kMaxVisited) {
        if (budget.timedOut() || budget.left() <= 0)
            return std::nullopt;
        const Ref ref = queue.at(head++);
        const QString key = ref.service + QLatin1Char('|') + ref.path;
        if (seen.contains(key))
            continue;
        seen.insert(key);
        const QString role = roleOf(budget, ref);
        if (role.isEmpty())
            continue;
        const QList<uint> bits = states(budget, ref);
        if (stateBit(bits, kStateFocused)) {
            Node node;
            node.ref = ref;
            node.role = role;
            node.states = bits;
            node.secure = secureRole(role);
            node.title = trimmed(property(budget, ref, kAccessible, QStringLiteral("Name")));
            node.description = trimmed(property(budget, ref, kAccessible, QStringLiteral("Description")));
            node.identifier = trimmed(property(budget, ref, kAccessible, QStringLiteral("AccessibleId")));
            if (budget.timedOut())
                return std::nullopt;
            return node;
        }
        if (secureRole(role))
            continue;
        for (const Ref &child : directChildren(budget, ref))
            queue.append(child);
    }
    return std::nullopt;
}

FieldState readField(Budget &budget, const Target &target, const Node &node) {
    FieldState field;
    field.answered = true;
    field.secure = node.secure;
    if (node.secure)
        field.value = QString();
    field.editable = stateBit(node.states, kStateEditable);
    field.terminal = terminalRole(node.role) || isTerminalApp(target.bundleId) || isTerminalApp(target.appName);
    field.id = node.id();
    Kivi::FocusedField wire;
    wire.appPid = target.pid;
    wire.appBundleId = target.bundleId;
    wire.appLocalizedName = target.appName.isEmpty() ? target.bundleId : target.appName;
    wire.role = axRole(node.role, node.states);
    wire.title = node.title;
    wire.description = node.description;
    wire.identifier = node.identifier;
    if (!node.secure && !fillValue(budget, field, wire, node.ref))
        return {};
    if (budget.timedOut())
        return {};
    Kivi::ScreenContext context;
    context.hasFocusedField = true;
    context.focusedField = wire;
    field.wire = Kivi::screenContextJson(context).value(QStringLiteral("focused_field")).toObject();
    return field;
}

bool selectInField(Budget &budget, const std::optional<FocusedWindow> &window, const QString &fieldId, int start,
                   int length) {
    const Target target = resolve(budget, window);
    if (!target.found)
        return false;
    const std::optional<Node> node = focusedNode(budget, target);
    if (!node || node->id() != fieldId || budget.timedOut())
        return false;
    const int remaining = budget.left();
    if (callTimeout(remaining) <= 0)
        return false;
    int startPoint = start;
    int endPoint = start + length;
    if (!node->secure && length > 0) {
        const QString text = readText(budget, node->ref, 0, qMax(endPoint, 1));
        if (!budget.timedOut() && !text.isNull()) {
            startPoint = codePointAt(text, start);
            endPoint = codePointAt(text, start + length);
        }
    } else if (!node->secure && length == 0) {
        const QString text = readText(budget, node->ref, 0, qMax(start, 1));
        if (!budget.timedOut() && !text.isNull())
            startPoint = codePointAt(text, start);
    }
    if (budget.timedOut() || budget.left() <= Kivi::kTimings.desktop.accessibilityCallSlack)
        return false;
    if (!stateBit(states(budget, node->ref), kStateFocused) || budget.timedOut())
        return false;
    if (length == 0) {
        const CallReply reply = budget.call(node->ref, kText, QStringLiteral("SetCaretOffset"), {startPoint});
        return reply.ok && !reply.args.isEmpty() && reply.args.constFirst().toBool();
    }
    // A field with nothing selected has no selection to set: one is added.
    const std::optional<int> selections = integer(budget.call(node->ref, kText, QStringLiteral("GetNSelections")));
    const CallReply reply =
        selections && *selections == 0
            ? budget.call(node->ref, kText, QStringLiteral("AddSelection"), {startPoint, endPoint})
            : budget.call(node->ref, kText, QStringLiteral("SetSelection"), {0, startPoint, endPoint});
    return reply.ok && !reply.args.isEmpty() && reply.args.constFirst().toBool();
}

} // namespace kivi::desktop
