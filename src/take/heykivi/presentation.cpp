#include "take/heykivi/presentation.h"

#include "take/heykivi/rules.h"

#include <QVariantMap>

namespace kivi::take::heykivi {

namespace {

void add(QVariantList &list, const char *role, const QString &text, const QString &action = {},
         const QString &detail = {}, const QString &turnId = {}, const QString &id = {},
         const QString &tooltip = {}) {
    QVariantMap map{{"role", QLatin1String(role)},
                    {"text", text},
                    {"action", action},
                    {"detail", detail},
                    {"turnId", turnId}};
    if (!id.isEmpty())
        map.insert(QStringLiteral("id"), id);
    if (!tooltip.isEmpty())
        map.insert(QStringLiteral("tooltip"), tooltip);
    list.append(map);
}

int openingEvents(const Conversation &conversation) {
    return conversation.openingShown && !conversation.openingPasted.isEmpty() ? 2 : 0;
}

void addUndo(QVariantList &list, const UndoOffer &undo, const QString &turnId, bool busy) {
    switch (undo.state) {
    case UndoOffer::Ready:
        add(list, "receipt", "✓ " + Words::tr("Changed in %1").arg(undo.appName));
        add(list, "button", Words::tr("Undo"), busy ? QString() : QStringLiteral("undo"),
            Words::tr("Puts your text back in %1").arg(undo.appName), turnId);
        break;
    case UndoOffer::Working:
        add(list, "receipt", Words::tr("Putting it back"));
        break;
    case UndoOffer::PutBack:
        add(list, "receipt", "↩ " + Words::tr("Put back"));
        break;
    case UndoOffer::LeftAlone:
        add(list, "reason", undo.reason);
        add(list, "button", Words::tr("Copy original"), "copyOriginal",
            Words::tr("Copies your text from before the change"), turnId);
        break;
    case UndoOffer::None:
        break;
    }
}

} // namespace

int eventCount(const Conversation &conversation) {
    return openingEvents(conversation) + int(conversation.turns.size());
}

QString outputText(const Conversation &conversation, int event) {
    const int opening = openingEvents(conversation);
    if (event < 0 || event >= eventCount(conversation))
        return QString();
    if (event < opening)
        return event == 0 ? conversation.openingRaw : conversation.openingPasted;
    const Turn &turn = conversation.turns.at(event - opening);
    return turn.text;
}

QVariantList sections(const Conversation &conversation, const Presentation &presentation) {
    QVariantList list;
    const int opening = openingEvents(conversation);
    const int count = eventCount(conversation);
    const int selected = qBound(0, presentation.selected < 0 ? count - 1 : presentation.selected, qMax(0, count - 1));
    if (presentation.expanded && conversation.totalTurns > conversation.turns.size())
        add(list, "notice", Words::tr("Earlier messages aren’t available"));

    for (int event = 0; event < count; ++event) {
        if (!presentation.expanded && event != selected)
            continue;
        if (event < opening) {
            const bool raw = event == 0;
            add(list, raw ? "instruction" : "answer", raw ? conversation.openingRaw : conversation.openingPasted,
                !raw && presentation.expanded ? QStringLiteral("copy") : QString());
            continue;
        }
        const Turn &turn = conversation.turns.at(event - opening);
        const bool pending = &turn == conversation.pendingTurn();
        if (presentation.expanded) {
            add(list, "instruction", turn.instruction);
            if (!turn.source.isEmpty())
                add(list, "source", sourcePreview(turn), {},
                    turn.sourceCut ? Words::tr("Showing part of your selection") : QString());
            for (const Clarification &clarification : turn.clarifications) {
                if (!clarification.answered())
                    continue;
                add(list, "question", clarification.question, "copy", {}, {}, {},
                    Words::tr("Kivi asked before writing"));
                add(list, "reply", clarification.answerText);
            }
        }
        if (turn.kind == OutcomeKind::Clarify && !turn.clarifications.isEmpty()) {
            const Clarification &open = turn.clarifications.constLast();
            add(list, "question", open.question, presentation.expanded ? "copy" : QString(), {}, {}, {},
                Words::tr("Kivi asked before writing"));
            if (pending && turn.clarifications.size() > Conversation::kQuestions) {
                add(list, "reason", Words::tr("This conversation is full. Start a new one."));
            } else if (pending) {
                add(list, "input", Words::tr("Reply…"), presentation.busy ? QString() : QStringLiteral("answer"),
                    Words::tr("Enter to send · or answer by voice"), turn.turnId,
                    open.exchangeId + QLatin1Char(':') + open.stepId);
            }
            continue;
        }
        add(list, "answer", turn.text, presentation.expanded ? QStringLiteral("copy") : QString());
        if (presentation.undo.state != UndoOffer::None && presentation.undo.turnId == turn.turnId)
            addUndo(list, presentation.undo, turn.turnId, presentation.busy);
        else if (!turn.notPasted.isEmpty())
            add(list, "receipt", Words::tr("Not pasted"), {}, {}, {}, {}, turn.notPasted);
    }
    if (!presentation.error.isEmpty())
        add(list, "error", presentation.error);
    return list;
}

} // namespace kivi::take::heykivi
