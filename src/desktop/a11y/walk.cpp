#include "desktop/a11y/walk.h"

#include "desktop/a11y/decode.h"

#include <QPair>
#include <QSet>

namespace kivi::desktop {
namespace {

struct Walk {
    Budget *budget = nullptr;
    Target target;
    Kivi::ScreenContext *context = nullptr;
    QSet<QString> visited;
    int visitedCount = 0;
    bool stopped() const { return !budget || budget->timedOut() || budget->left() <= 0; }
};

QString textRange(Walk &walk, const Ref &ref, int start, int end) {
    if (end <= start || walk.stopped())
        return {};
    return readText(*walk.budget, ref, start, end);
}

void captureCursor(Walk &walk, const Ref &ref, int count) {
    if (count <= 0 || walk.context->hasCursorContext || walk.stopped())
        return;
    int start = -1;
    int end = -1;
    bool haveSelection = false;
    const std::optional<int> selections = integer(walk.budget->call(ref, kText, QStringLiteral("GetNSelections")));
    if (selections && *selections > 0)
        haveSelection = selectionOf(walk.budget->call(ref, kText, QStringLiteral("GetSelection"), {0}), &start, &end);
    if (!haveSelection) {
        const std::optional<int> caret = numberProperty(*walk.budget, ref, kText, QStringLiteral("CaretOffset"));
        if (!caret)
            return;
        start = *caret;
        end = *caret;
    }
    start = qBound(0, start, count);
    end = qBound(0, end, count);
    if (end < start)
        std::swap(start, end);
    if (haveSelection && end > start)
        walk.context->selectedText = cap(textRange(walk, ref, start, end), kMaxSelectedChars);
    QString before = textRange(walk, ref, qMax(0, start - kMaxCursorChars), start);
    if (before.size() > kMaxCursorChars)
        before = before.right(kMaxCursorChars);
    if (!before.isEmpty() && before.front().isLowSurrogate())
        before.remove(0, 1);
    if (!before.isEmpty() && before.back().isHighSurrogate())
        before.chop(1);
    QString after = cap(textRange(walk, ref, end, qMin(count, end + kMaxCursorChars)), kMaxCursorChars);
    if (!before.isEmpty() || !after.isEmpty()) {
        walk.context->cursorContext.textBefore = before;
        walk.context->cursorContext.textAfter = after;
        walk.context->hasCursorContext = true;
    }
}

void captureField(Walk &walk, const Ref &ref, const QString &role, const QList<uint> &bits, const QString &title,
                  const QString &description, const QString &identifier, const QString &text, int textCount) {
    if (walk.context->hasFocusedField)
        return;
    Kivi::FocusedField field;
    field.appPid = walk.target.pid;
    field.appBundleId = walk.target.bundleId;
    field.appLocalizedName = walk.target.appName.isEmpty() ? walk.target.bundleId : walk.target.appName;
    field.role = axRole(role, bits);
    field.title = title;
    field.description = description;
    field.identifier = identifier;
    field.value = cap(text, kMaxFocusedValueChars);
    if (field.value.isEmpty() && !secureRole(role))
        field.value = cap(valueNumber(*walk.budget, ref), kMaxFocusedValueChars);
    walk.context->focusedField = field;
    walk.context->hasFocusedField = true;
    if (textCount > 0)
        captureCursor(walk, ref, textCount);
}

struct NodeText {
    int count = -1;
    QString text;
};

NodeText readNodeText(Walk &walk, const Ref &ref, const QString &role, bool focused, bool addNodes) {
    NodeText out;
    if (!textRole(role) && !focused)
        return out;
    const std::optional<int> count = numberProperty(*walk.budget, ref, kText, QStringLiteral("CharacterCount"));
    if (!count || *count <= 0)
        return out;
    out.count = *count;
    const int wanted = addNodes ? kMaxNodeValueChars : kMaxFocusedValueChars;
    out.text = textRange(walk, ref, 0, qMin(out.count, wanted));
    return out;
}

void appendNode(Walk &walk, const Ref &ref, const QString &role, const QList<uint> &bits, int depth, bool focused,
                bool selected, const QString &title, const QString &description, const QString &identifier,
                const QString &text) {
    Kivi::ScreenNode node;
    node.bundleId = walk.target.bundleId;
    node.appName = walk.target.appName;
    node.role = axRole(role, bits);
    if (depth == 0 && node.role == QLatin1String("AXGroup"))
        node.role = QStringLiteral("AXWindow");
    node.title = title;
    node.value = cap(text, kMaxNodeValueChars);
    node.description = description;
    node.identifier = identifier;
    node.depth = depth;
    const CallReply extents = walk.budget->call(ref, kComponent, QStringLiteral("GetExtents"), {quint32(0)});
    node.hasFrame = extentsOf(extents, &node.frame);
    node.hasIsFocused = true;
    node.isFocused = focused;
    node.hasIsSelected = stateBit(bits, kStateSelectable) || selectableRole(role);
    node.isSelected = node.hasIsSelected && selected;
    if (!node.title.isEmpty() || !node.value.isEmpty() || !node.description.isEmpty() || !node.identifier.isEmpty())
        walk.context->screenNodes.append(node);
}

bool visitNode(Walk &walk, const Ref &ref, int depth, bool addNodes, QList<QPair<Ref, int>> *queue) {
    const QString key = ref.service + QLatin1Char('|') + ref.path;
    if (walk.visited.contains(key))
        return true;
    walk.visited.insert(key);
    if (++walk.visitedCount > kMaxVisited)
        return false;
    const QString role = roleOf(*walk.budget, ref).toLower();
    if (role.isEmpty() || skipRole(role))
        return true;
    if (secureRole(role)) {
        if (stateBit(states(*walk.budget, ref), kStateFocused))
            walk.context->sensitiveFocus = true;
        return true;
    }
    const QList<uint> bits = states(*walk.budget, ref);
    const bool focused = stateBit(bits, kStateFocused);
    const bool selected = stateBit(bits, kStateSelected);
    const bool visible = bits.isEmpty() || stateBit(bits, kStateShowing) || stateBit(bits, kStateVisible);
    const QString title = trimmed(property(*walk.budget, ref, kAccessible, QStringLiteral("Name")));
    const QString description = trimmed(property(*walk.budget, ref, kAccessible, QStringLiteral("Description")));
    const QString identifier = trimmed(property(*walk.budget, ref, kAccessible, QStringLiteral("AccessibleId")));
    const NodeText text = readNodeText(walk, ref, role, focused, addNodes);
    if (focused)
        captureField(walk, ref, role, bits, title, description, identifier, text.text, text.count);
    if (addNodes && visible && walk.context->screenNodes.size() < kMaxNodes)
        appendNode(walk, ref, role, bits, depth, focused, selected, title, description, identifier, text.text);
    if (depth < kMaxDepth && walk.context->screenNodes.size() < kMaxNodes) {
        for (const Ref &child : children(*walk.budget, ref))
            queue->append({child, depth + 1});
    }
    return true;
}

void walkTree(Walk &walk, const Ref &root, bool addNodes) {
    QList<QPair<Ref, int>> queue;
    queue.append({root, 0});
    int head = 0;
    while (head < queue.size() && !walk.stopped()) {
        const auto current = queue.at(head++);
        if (!visitNode(walk, current.first, current.second, addNodes, &queue))
            return;
    }
}

bool appMatches(Budget &budget, const Ref &app, const FocusedWindow &window, QString *name, qint64 *pid) {
    *name = trimmed(property(budget, app, kAccessible, QStringLiteral("Name")));
    *pid = processId(budget, app.service);
    if (budget.timedOut())
        return false;
    return (window.pid > 0 && *pid == window.pid) || namesMatch(normalized(window.appId), normalized(*name));
}

Ref windowByTitle(Budget &budget, const QList<Ref> &windows, const QString &title) {
    if (windows.isEmpty())
        return {};
    const QString wanted = normalized(title);
    if (!wanted.isEmpty()) {
        for (const Ref &window : windows) {
            const QString have = normalized(property(budget, window, kAccessible, QStringLiteral("Name")));
            if (titleMatches(wanted, have))
                return window;
        }
        return {};
    }
    return windows.first();
}

Target fromApp(Budget &budget, const Ref &app, const QString &name, qint64 pid, const QString &title,
               const QString &bundle) {
    Target target;
    target.app = app;
    // The compositor's class is the name apps and the service know.
    target.appName = bundle.isEmpty() ? name : bundle;
    target.pid = pid;
    target.bundleId = target.appName;
    const QList<Ref> windows = directChildren(budget, app);
    target.frame = windowByTitle(budget, windows, title);
    target.found = target.frame.valid() && !budget.timedOut();
    target.titleMissed = !windows.isEmpty() && !target.frame.valid();
    if (target.found)
        target.title = trimmed(property(budget, target.frame, kAccessible, QStringLiteral("Name")));
    return target;
}

} // namespace

Target activeTarget(Budget &budget) {
    const QList<Ref> apps = directChildren(budget, Ref{kRegistry, kDesktop});
    for (const Ref &app : apps) {
        if (budget.timedOut())
            break;
        const QString name = trimmed(property(budget, app, kAccessible, QStringLiteral("Name")));
        const qint64 pid = processId(budget, app.service);
        const QList<Ref> windows = directChildren(budget, app);
        for (const Ref &window : windows) {
            if (stateBit(states(budget, window), kStateActive)) {
                Target target;
                target.app = app;
                target.frame = window;
                target.appName = name;
                target.pid = pid;
                target.bundleId = name;
                target.title = trimmed(property(budget, window, kAccessible, QStringLiteral("Name")));
                target.found = !budget.timedOut();
                return target;
            }
        }
        if (stateBit(states(budget, app), kStateActive) && !windows.isEmpty()) {
            Target target;
            target.app = app;
            target.frame = windows.first();
            target.appName = name;
            target.pid = pid;
            target.bundleId = name;
            target.title = trimmed(property(budget, target.frame, kAccessible, QStringLiteral("Name")));
            target.found = !budget.timedOut();
            return target;
        }
    }
    return {};
}

Target resolve(Budget &budget, const std::optional<FocusedWindow> &window) {
    if (!window)
        return activeTarget(budget);
    const QList<Ref> apps = directChildren(budget, Ref{kRegistry, kDesktop});
    std::optional<Target> missedOwn;
    std::optional<Target> foundOther;
    std::optional<Target> missedOther;
    for (const Ref &app : apps) {
        if (budget.timedOut())
            break;
        QString name;
        qint64 pid = 0;
        if (!appMatches(budget, app, *window, &name, &pid))
            continue;
        Target target = fromApp(budget, app, name, window->pid > 0 ? window->pid : pid, window->title, window->appId);
        // The window's own process outranks another one that has its name and title.
        if (window->pid <= 0 || pid == window->pid) {
            if (target.found) {
                const bool passwordPassedOver =
                    missedOwn && probe(budget, *missedOwn) == Kivi::SensitiveFocus::Sensitive;
                return passwordPassedOver ? *missedOwn : target;
            }
            if (target.titleMissed && !missedOwn)
                missedOwn = target;
        } else if (target.found && !foundOther) {
            foundOther = target;
        } else if (target.titleMissed && !missedOther) {
            missedOther = target;
        }
    }
    if (missedOwn)
        return *missedOwn;
    return foundOther ? *foundOther : missedOther.value_or(Target{});
}

Kivi::SensitiveFocus probe(Budget &budget, const Target &target) {
    QList<Ref> queue;
    queue.append(target.frame.valid() ? target.frame : target.app);
    if (target.frame.path != target.app.path)
        queue.append(target.app);
    QSet<QString> seen;
    int visited = 0;
    int head = 0;
    while (head < queue.size() && visited < kMaxProbeVisited) {
        if (budget.timedOut() || budget.left() <= 0)
            return Kivi::SensitiveFocus::Unknown;
        const Ref ref = queue.at(head++);
        const QString key = ref.service + QLatin1Char('|') + ref.path;
        if (seen.contains(key))
            continue;
        seen.insert(key);
        ++visited;
        const QString role = roleOf(budget, ref);
        if (role.isEmpty())
            continue;
        const QList<uint> bits = states(budget, ref);
        if (stateBit(bits, kStateFocused)) {
            if (secureRole(role))
                return Kivi::SensitiveFocus::Sensitive;
            return target.titleMissed ? Kivi::SensitiveFocus::Unknown : Kivi::SensitiveFocus::Clear;
        }
        if (secureRole(role))
            continue;
        for (const Ref &child : directChildren(budget, ref))
            queue.append(child);
    }
    return Kivi::SensitiveFocus::Unknown;
}

Kivi::ScreenContext readScreen(Budget &budget, const Target &target) {
    Kivi::ScreenContext context;
    Walk walk;
    walk.budget = &budget;
    walk.target = target;
    walk.context = &context;
    walkTree(walk, target.frame.valid() ? target.frame : target.app, true);
    if (!context.hasFocusedField && !walk.stopped())
        walkTree(walk, target.app, false);
    return context;
}

} // namespace kivi::desktop
