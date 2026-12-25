#include "take/heykivi/conversation.h"

#include "take/heykivi/turn_row.h"

#include <QJsonArray>
#include <QSet>
#include <QStringList>

namespace kivi::take::heykivi {

namespace {

QString bounded(const QJsonObject &object, const char *key, int limit, bool *bad) {
    const QJsonValue value = object.value(QLatin1String(key));
    if (value.isNull() || value.isUndefined())
        return QString();
    const QString string = value.toString();
    if (!value.isString() || string.trimmed().isEmpty() || characters(string) > limit)
        *bad = true;
    return string;
}

bool hasKeys(const QJsonObject &object, const QStringList &required, const QStringList &optional) {
    for (const QString &key : object.keys()) {
        if (!required.contains(key) && !optional.contains(key))
            return false;
    }
    for (const QString &key : required) {
        if (!object.contains(key))
            return false;
    }
    return true;
}

bool knownVerdict(const QString &session) {
    static const QStringList verdicts{"new",           "continue",         "candidate", "replace_candidate",
                                      "cancel_candidate", "cancel_committed", "reset"};
    return session.isEmpty() || verdicts.contains(session);
}

bool authorStep(const QJsonObject &object, Reply::Step &step, const Reply &reply, bool *bad) {
    if (!hasKeys(object, {"step_id", "kind", "target_id", "text", "regime", "placement"}, {"mode"}))
        return false;
    step.stepId = bounded(object, "step_id", 160, bad);
    step.text = bounded(object, "text", kTextLimit, bad);
    step.targetId = object.value("target_id").toString();
    step.regime = object.value("regime").toString();
    step.placement = object.value("placement").toString();
    return !step.text.isEmpty() && !reply.session.isEmpty() && reply.reason.isEmpty()
           && QStringList{"current_target", "last_kivi_paste"}.contains(step.targetId)
           && QStringList{"edit", "generate", "mixed"}.contains(step.regime)
           && QStringList{"replace_target", "insert_at_caret", "orb"}.contains(step.placement)
           && (!object.contains("mode")
               || QStringList{"edit", "author", "normal"}.contains(object.value("mode").toString()));
}

bool clarifyStep(const QJsonObject &object, Reply::Step &step, const Reply &reply, bool *bad) {
    if (!hasKeys(object, {"step_id", "kind", "question", "waiting_for"}, {}))
        return false;
    step.stepId = bounded(object, "step_id", 160, bad);
    step.question = bounded(object, "question", 500, bad);
    step.waitingFor = object.value("waiting_for").toString();
    return !step.question.isEmpty() && reply.reason.isEmpty() && !reply.exchangeId.isEmpty()
           && QStringList{"target", "details", "choice"}.contains(step.waitingFor);
}

bool verdictAllowed(const QString &verdict, const Conversation &from) {
    static const QSet<QString> fresh{"new", "reset"};
    static const QSet<QString> committed{"continue", "candidate", "cancel_committed", "reset"};
    static const QSet<QString> sided{"continue", "replace_candidate", "new", "cancel_candidate", "reset"};
    if (from.sessionId.isEmpty())
        return fresh.contains(verdict);
    return (onSideTopic(from.turns.constLast()) ? sided : committed).contains(verdict);
}

Question openQuestion(const QList<Turn> &turns, bool sideTopic) {
    for (auto it = turns.crbegin(); it != turns.crend(); ++it) {
        if (it->kind == OutcomeKind::Clarify && onSideTopic(*it) == sideTopic)
            return {it->exchangeId, it->stepId};
    }
    return {};
}

QString resolvedVerdict(const Reply &reply, const Conversation &from) {
    if (!reply.session.isEmpty())
        return reply.session;
    return from.sessionId.isEmpty() ? QStringLiteral("new") : QStringLiteral("continue");
}

struct NamedAnswer {
    Question question;
    bool invalid = false;
};

NamedAnswer correlated(const Reply &reply, const Request &request, const Question &main, const Question &side) {
    NamedAnswer named;
    if (!reply.answeredExchangeId.isEmpty() || !reply.answeredStepId.isEmpty()) {
        const Question asked{reply.answeredExchangeId, reply.answeredStepId};
        if (!main.isNull() && main.is(asked))
            named.question = main;
        else if (!side.isNull() && side.is(asked))
            named.question = side;
        else
            named.invalid = true;
    } else if (request.answersQuestion && reply.exchangeId == request.from.pendingExchangeId
               && (!reply.step || reply.step->kind != QLatin1String("clarify"))) {
        named.question = main.exchangeId == request.from.pendingExchangeId ? main : side;
    }
    return named;
}

Question questionLeftOpen(const QString &verdict, const Question &main, const Question &side,
                          const Question &answered) {
    if (verdict == QLatin1String("continue") && !main.is(answered))
        return main;
    if (verdict == QLatin1String("candidate") || verdict == QLatin1String("replace_candidate")
        || verdict == QLatin1String("cancel_candidate"))
        return main;
    if (verdict == QLatin1String("new") && !side.is(answered))
        return side;
    return {};
}

QList<Turn> withoutSideTopic(const QList<Turn> &turns) {
    QList<Turn> kept;
    bool newerTopic = false;
    for (auto it = turns.crbegin(); it != turns.crend(); ++it) {
        if (!onSideTopic(*it) || newerTopic)
            kept.prepend(*it);
        newerTopic = newerTopic || it->relation == QLatin1String("new");
    }
    return kept;
}

Conversation conversationAfter(const Request &request, const QString &verdict, const Question &stillOpen) {
    const Conversation &from = request.from;
    Conversation next = from;
    const bool starts = verdict == QLatin1String("new");
    if (starts && !from.sessionId.isEmpty()) {
        Turn promoted = from.turns.constLast();
        promoted.ordinal = 0;
        next.turns = {promoted};
        next.totalTurns = 1;
        next.openingRaw.clear();
        next.openingPasted.clear();
    } else if (starts) {
        next.turns.clear();
        next.totalTurns = 0;
    } else if (verdict == QLatin1String("continue") || verdict == QLatin1String("replace_candidate")
               || verdict == QLatin1String("cancel_candidate")) {
        next.turns = withoutSideTopic(from.turns);
    }
    if (starts || next.sessionId.isEmpty())
        next.sessionId = request.candidateSessionId;
    next.appId = request.ask.appId;
    next.pendingExchangeId = stillOpen.exchangeId;
    next.pendingStepId = stillOpen.stepId;
    return next;
}

void markAnswered(Turn &turn, const Question &answered, const Request &request) {
    for (Clarification &clarification : turn.clarifications) {
        if (!clarification.answered() && clarification.exchangeId == answered.exchangeId
            && clarification.stepId == answered.stepId) {
            clarification.answerRequestId = request.requestId;
            clarification.answerText = request.ask.instruction;
            clarification.answerInput = request.ask.input;
        }
    }
}

Turn turnFor(const Request &request, const Conversation &next, const Question &answered, const QString &verdict,
             int row) {
    if (row >= 0) {
        Turn turn = next.turns.at(row);
        markAnswered(turn, answered, request);
        return turn;
    }
    Turn turn;
    turn.turnId = newId();
    turn.ordinal = next.totalTurns;
    turn.input = request.ask.input;
    turn.instruction = request.ask.instruction;
    turn.revisesTurnId = request.ask.revisesTurnId;
    turn.targetKind = request.ask.targetKind;
    turn.appId = request.ask.appId;
    turn.relation = verdict;
    return turn;
}

void keepSource(Turn &turn, const Ask &ask, int row) {
    const bool asksTarget = row < 0 || (!turn.clarifications.isEmpty()
                                        && turn.clarifications.constLast().waitingFor == QLatin1String("target"));
    if (!asksTarget || ask.targetKind != QLatin1String("active_host_selection") || ask.text.trimmed().isEmpty()
        || longerThan(ask.text, kSourceLimit))
        return;
    turn.source = ask.text;
    turn.sourceCut = longerThan(ask.text, kSourceShown);
}

void stampTurn(Turn &turn, const Request &request, const Reply &reply, int row) {
    keepSource(turn, request.ask, row);
    turn.requestId = request.requestId;
    turn.stepId = reply.step ? reply.step->stepId : QString();
    turn.exchangeId.clear();
    turn.placementStatus.clear();
    turn.placementReason.clear();
    turn.notPasted.clear();
}

QString placementTaken(const QString &placement, const QString &regime, const QString &targetId,
                       const QString &targetKind) {
    const bool current = targetId == QLatin1String("current_target");
    const bool replaces = current && (targetKind == QLatin1String("active_host_selection")
                                      || targetKind == QLatin1String("last_kivi_paste"));
    if ((regime == QLatin1String("edit") && placement == QLatin1String("insert_at_caret"))
        || (placement == QLatin1String("insert_at_caret") && !current)
        || (placement == QLatin1String("replace_target") && !replaces))
        return QStringLiteral("orb");
    return placement;
}

const char *writeOutcome(Turn &turn, Applied &applied, Conversation &next, const Request &request,
                         const Reply &reply) {
    if (!reply.step) {
        turn.kind = OutcomeKind::Decline;
        turn.text = reply.reason;
        return nullptr;
    }
    if (reply.step->kind == QLatin1String("clarify")) {
        if (turn.clarifications.size() >= Conversation::kQuestions)
            return "HEY_KIVI_CLARIFICATION_LIMIT";
        turn.kind = OutcomeKind::Clarify;
        turn.exchangeId = reply.exchangeId;
        turn.text = reply.step->question;
        turn.clarifications.append({request.requestId, reply.exchangeId, reply.step->stepId, reply.step->question,
                                    reply.step->waitingFor, {}, {}, {}});
        next.pendingExchangeId = reply.exchangeId;
        next.pendingStepId = reply.step->stepId;
        return nullptr;
    }
    turn.kind = OutcomeKind::Author;
    turn.text = reply.step->text;
    applied.targetId = reply.step->targetId;
    applied.regime = reply.step->regime;
    applied.placement = reply.step->placement;
    applied.requested = reply.step->placement;
    applied.placement = placementTaken(applied.placement, applied.regime, applied.targetId, request.ask.targetKind);
    if (applied.placement == QLatin1String("orb"))
        turn.placementStatus = QStringLiteral("kept_in_orb");
    if (applied.placement == QLatin1String("orb"))
        turn.placementReason = QStringLiteral("service_requested_orb");
    return nullptr;
}

void storeTurn(Conversation &next, const Turn &turn, int row, Applied &applied) {
    if (row >= 0)
        next.turns[row] = turn;
    else {
        next.turns.append(turn);
        ++next.totalTurns;
    }
    while (next.turns.size() > Conversation::kTurns)
        next.turns.removeFirst();
    applied.kind = turn.kind;
    applied.turnId = turn.turnId;
    applied.stepId = turn.stepId;
    applied.text = turn.text;
}

} // namespace

std::optional<Reply> parseReply(const QJsonObject &json) {
    const QJsonObject envelope = json.value("envelope").toObject();
    if (!hasKeys(envelope, {"session", "exchange_id", "reason", "steps"},
                 {"answered_exchange_id", "answered_clarify_step_id"}))
        return std::nullopt;

    bool bad = false;
    Reply reply;
    reply.requestId = json.value("requestId").toString();
    reply.session = bounded(envelope, "session", 40, &bad);
    reply.exchangeId = bounded(envelope, "exchange_id", 160, &bad);
    reply.reason = bounded(envelope, "reason", kReasonLimit, &bad);
    reply.answeredExchangeId = envelope.value("answered_exchange_id").toString().trimmed();
    reply.answeredStepId = envelope.value("answered_clarify_step_id").toString().trimmed();

    const QJsonValue steps = envelope.value("steps");
    if (bad || !knownVerdict(reply.session) || !steps.isArray() || steps.toArray().size() > 1)
        return std::nullopt;
    if (steps.toArray().isEmpty()) {
        if (reply.reason.isEmpty())
            return std::nullopt;
        return reply;
    }

    const QJsonObject object = steps.toArray().first().toObject();
    Reply::Step step;
    step.kind = object.value("kind").toString();
    const bool accepted = step.kind == QLatin1String("author")   ? authorStep(object, step, reply, &bad)
                          : step.kind == QLatin1String("clarify") ? clarifyStep(object, step, reply, &bad)
                                                                  : false;
    if (!accepted || bad || step.stepId.isEmpty())
        return std::nullopt;
    reply.step = step;
    return reply;
}

Applied applyReply(const Request &request, const Reply &reply) {
    Applied applied;
    const auto fail = [&applied](const char *code) {
        applied.failure = QLatin1String(code);
        return applied;
    };
    if (reply.requestId.compare(request.requestId, Qt::CaseInsensitive) != 0)
        return fail("HEY_KIVI_REQUEST_ID_MISMATCH");

    const QString verdict = resolvedVerdict(reply, request.from);
    if (!verdictAllowed(verdict, request.from))
        return fail("HEY_KIVI_SESSION_TRANSITION_INVALID");

    const Question main = openQuestion(request.from.turns, false);
    const Question side = openQuestion(request.from.turns, true);
    const NamedAnswer named = correlated(reply, request, main, side);
    if (named.invalid)
        return fail("HEY_KIVI_ANSWER_CORRELATION_INVALID");

    const bool closes = verdict == QLatin1String("cancel_committed") || verdict == QLatin1String("reset");
    if ((closes || verdict == QLatin1String("cancel_candidate")) && reply.step)
        return fail("HEY_KIVI_CANCELLATION_OUTCOME_INVALID");

    applied.conversation = conversationAfter(request, verdict, questionLeftOpen(verdict, main, side, named.question));
    applied.sessionClosed = closes;
    if (!reply.step && reply.reason.isEmpty())
        return fail("HEY_KIVI_DECLINE_REASON_MISSING");

    const int row = named.question.isNull() ? -1 : questionRow(applied.conversation.turns, named.question);
    Turn turn = turnFor(request, applied.conversation, named.question, verdict, row);
    stampTurn(turn, request, reply, row);
    if (const char *code = writeOutcome(turn, applied, applied.conversation, request, reply))
        return fail(code);
    storeTurn(applied.conversation, turn, row, applied);
    return applied;
}

} // namespace kivi::take::heykivi
