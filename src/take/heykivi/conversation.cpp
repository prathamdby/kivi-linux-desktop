#include "take/heykivi/conversation.h"

#include <QJsonArray>
#include <QSet>
#include <QTextBoundaryFinder>
#include <QUuid>

namespace kivi::take::heykivi {

namespace {

constexpr int kReasonLimit = 500;
constexpr int kTextLimit = 40000;
constexpr int kSourceShown = 600;
constexpr int kSourceLimit = 24000;

int characters(const QString &text) {
    return int(text.toUcs4().size());
}

QString prefix(const QString &text, int count) {
    QTextBoundaryFinder finder(QTextBoundaryFinder::Grapheme, text);
    qsizetype end = 0;
    for (int i = 0; i < count && end >= 0 && end < text.size(); ++i)
        end = finder.toNextBoundary();
    return end < 0 ? text : text.left(end);
}

bool longerThan(const QString &text, int count) {
    return prefix(text, count).size() < text.size();
}

QString newId() {
    return QUuid::createUuid().toString(QUuid::WithoutBraces);
}

void put(QJsonObject &object, const char *key, const QString &value) {
    if (!value.isEmpty())
        object.insert(QLatin1String(key), value);
}

bool onSideTopic(const Turn &turn) {
    return turn.relation == QLatin1String("candidate") || turn.relation == QLatin1String("replace_candidate");
}

QString kindName(OutcomeKind kind) {
    switch (kind) {
    case OutcomeKind::Author:
        return QStringLiteral("author");
    case OutcomeKind::Clarify:
        return QStringLiteral("awaiting_clarification");
    case OutcomeKind::Decline:
        break;
    }
    return QStringLiteral("decline");
}

QString statusOf(const Turn &turn) {
    if (turn.kind != OutcomeKind::Author)
        return QString();
    return turn.placementStatus.isEmpty() ? QStringLiteral("pending") : turn.placementStatus;
}

QJsonObject logicalRow(const Turn &turn) {
    QJsonArray clarifications;
    for (const Clarification &clarification : turn.clarifications) {
        QJsonObject item{{"request_id", clarification.requestId},
                         {"exchange_id", clarification.exchangeId},
                         {"step_id", clarification.stepId},
                         {"question", clarification.question},
                         {"waiting_for", clarification.waitingFor}};
        if (clarification.answered())
            item.insert("answer", QJsonObject{{"request_id", clarification.answerRequestId},
                                              {"text", clarification.answerText},
                                              {"input", clarification.answerInput}});
        clarifications.append(item);
    }
    QJsonObject outcome{{"kind", kindName(turn.kind)}, {"request_id", turn.requestId}};
    put(outcome, "step_id", turn.stepId);
    put(outcome, "exchange_id", turn.exchangeId);
    if (turn.kind == OutcomeKind::Author)
        outcome.insert("text", turn.text);
    if (turn.kind == OutcomeKind::Decline)
        outcome.insert("reason", turn.text);
    put(outcome, "placement_status", statusOf(turn));
    put(outcome, "placement_reason", turn.placementReason);
    QJsonObject row{{"turn_id", turn.turnId},
                    {"ordinal", turn.ordinal},
                    {"input", turn.input},
                    {"instruction_text", turn.instruction},
                    {"clarifications", clarifications},
                    {"outcome", outcome}};
    put(row, "app_bundle_id", turn.appId);
    put(row, "session_relation", turn.relation);
    if (!turn.source.isEmpty())
        row.insert("selected_source", QJsonObject{{"text_preview", turn.source}, {"is_truncated", turn.sourceCut}});
    put(row, "revises_turn_id", turn.revisesTurnId);
    return row;
}

QJsonObject legacyRow(const Turn &turn) {
    QJsonObject row{{"turn_id", turn.turnId},
                    {"request_id", turn.requestId},
                    {"ordinal", turn.ordinal},
                    {"input", turn.input},
                    {"instruction_text", prefix(turn.instruction, 2048)},
                    {"created_at", 0}};
    put(row, "revises_turn_id", turn.revisesTurnId);
    switch (turn.kind) {
    case OutcomeKind::Author: {
        row.insert("state", "completed");
        QString text = prefix(turn.text, 2048);
        if (text.trimmed().isEmpty())
            text = prefix(turn.text.trimmed(), 2048);
        row.insert("result", QJsonObject{{"step_id", turn.stepId},
                                         {"text", text},
                                         {"regime", "generate"},
                                         {"semantic_target_id", "current_target"},
                                         {"intended_placement", "orb"},
                                         {"terminal_state", "completed"},
                                         {"created_at", 0}});
        break;
    }
    case OutcomeKind::Clarify:
        row.insert("state", "awaiting_clarification");
        row.insert("exchange_id", turn.exchangeId);
        row.insert("clarify_step_id", turn.stepId);
        for (auto it = turn.clarifications.crbegin(); it != turn.clarifications.crend(); ++it) {
            if (it->answered())
                continue;
            row.insert("clarification_question", prefix(it->question, 480));
            row.insert("clarification_waiting_for", prefix(it->waitingFor, 220));
            break;
        }
        break;
    case OutcomeKind::Decline:
        row.insert("state", "declined");
        put(row, "reason", prefix(turn.text, 480));
        break;
    }
    return row;
}

QJsonObject ledger(const Conversation &conversation, const Ask &ask, bool legacy) {
    QJsonObject object{{"schema_version", legacy ? 1 : 2}, {"app_bundle_id", ask.appId}};
    if (!legacy && !conversation.openingPasted.isEmpty())
        object.insert("opening_dictation", QJsonObject{{"raw_text", conversation.openingRaw},
                                                       {"pasted_text", conversation.openingPasted}});
    if (conversation.sessionId.isEmpty())
        return object;
    QJsonArray rows;
    for (const Turn &turn : conversation.turns)
        rows.append(legacy ? legacyRow(turn) : logicalRow(turn));
    QJsonObject session{{"session_id", conversation.sessionId},
                        {"app_bundle_id", conversation.appId},
                        {legacy ? "total_turn_count" : "total_row_count",
                         qMax(conversation.totalTurns, int(conversation.turns.size()))},
                        {legacy ? "turns" : "rows", rows}};
    put(session, "current_text", conversation.currentText());
    if (!conversation.pendingExchangeId.isEmpty())
        session.insert("pending_exchange", QJsonObject{{"exchange_id", conversation.pendingExchangeId},
                                                       {"clarify_step_id", conversation.pendingStepId}});
    object.insert("session", session);
    return object;
}

struct Question {
    QString exchangeId, stepId;
    bool isNull() const { return exchangeId.isEmpty(); }
    bool is(const Question &other) const { return exchangeId == other.exchangeId && stepId == other.stepId; }
};

Question openQuestion(const QList<Turn> &turns, bool sideTopic) {
    for (auto it = turns.crbegin(); it != turns.crend(); ++it) {
        if (it->kind == OutcomeKind::Clarify && onSideTopic(*it) == sideTopic)
            return {it->exchangeId, it->stepId};
    }
    return {};
}

int questionRow(const QList<Turn> &turns, const Question &question) {
    for (int row = int(turns.size()) - 1; row >= 0; --row) {
        for (const Clarification &clarification : turns.at(row).clarifications) {
            if (!clarification.answered() && clarification.exchangeId == question.exchangeId
                && clarification.stepId == question.stepId)
                return row;
        }
    }
    return -1;
}

bool verdictAllowed(const QString &verdict, const Conversation &from) {
    static const QSet<QString> fresh{"new", "reset"};
    static const QSet<QString> committed{"continue", "candidate", "cancel_committed", "reset"};
    static const QSet<QString> sided{"continue", "replace_candidate", "new", "cancel_candidate", "reset"};
    if (from.sessionId.isEmpty())
        return fresh.contains(verdict);
    return (onSideTopic(from.turns.constLast()) ? sided : committed).contains(verdict);
}

} // namespace

QString sourcePreview(const Turn &turn) {
    return turn.sourceCut ? prefix(turn.source, kSourceShown) + QStringLiteral("…") : turn.source;
}

const Turn *Conversation::pendingTurn() const {
    if (pendingExchangeId.isEmpty())
        return nullptr;
    for (auto it = turns.crbegin(); it != turns.crend(); ++it) {
        if (it->kind == OutcomeKind::Clarify && it->exchangeId == pendingExchangeId && it->stepId == pendingStepId)
            return &*it;
    }
    return nullptr;
}

QString Conversation::currentText() const {
    for (auto it = turns.crbegin(); it != turns.crend(); ++it) {
        if (it->kind == OutcomeKind::Author && it->placementStatus == QLatin1String("verified"))
            return it->text;
    }
    return openingPasted;
}

void Conversation::placed(const QString &turnId, const QString &status, const QString &reason,
                          const QString &line) {
    for (Turn &turn : turns) {
        if (turn.turnId != turnId)
            continue;
        turn.placementStatus = status;
        turn.placementReason = reason;
        turn.notPasted = line;
    }
}

QJsonObject Conversation::toJson() const {
    QJsonArray rows;
    for (const Turn &turn : turns) {
        QJsonObject row = logicalRow(turn);
        put(row, "not_pasted", turn.notPasted);
        put(row, "target_kind", turn.targetKind);
        rows.append(row);
    }
    return {{"session_id", sessionId},
            {"app_bundle_id", appId},
            {"total_row_count", totalTurns},
            {"rows", rows},
            {"pending_exchange_id", pendingExchangeId},
            {"pending_step_id", pendingStepId},
            {"opening_raw", openingRaw},
            {"opening_pasted", openingPasted},
            {"opening_shown", openingShown}};
}

Conversation Conversation::fromJson(const QJsonObject &json) {
    Conversation conversation;
    conversation.sessionId = json.value("session_id").toString();
    conversation.appId = json.value("app_bundle_id").toString();
    conversation.totalTurns = json.value("total_row_count").toInt();
    conversation.pendingExchangeId = json.value("pending_exchange_id").toString();
    conversation.pendingStepId = json.value("pending_step_id").toString();
    conversation.openingRaw = json.value("opening_raw").toString();
    conversation.openingPasted = json.value("opening_pasted").toString();
    conversation.openingShown = json.value("opening_shown").toBool();
    for (const QJsonValue &value : json.value("rows").toArray()) {
        const QJsonObject row = value.toObject();
        const QJsonObject outcome = row.value("outcome").toObject();
        const QJsonObject source = row.value("selected_source").toObject();
        Turn turn;
        turn.turnId = row.value("turn_id").toString();
        turn.ordinal = row.value("ordinal").toInt();
        turn.input = row.value("input").toString();
        turn.instruction = row.value("instruction_text").toString();
        turn.appId = row.value("app_bundle_id").toString();
        turn.relation = row.value("session_relation").toString();
        turn.revisesTurnId = row.value("revises_turn_id").toString();
        turn.source = source.value("text_preview").toString();
        turn.sourceCut = source.value("is_truncated").toBool();
        const QString kind = outcome.value("kind").toString();
        turn.kind = kind == QLatin1String("author") ? OutcomeKind::Author
                    : kind == QLatin1String("decline") ? OutcomeKind::Decline
                                                       : OutcomeKind::Clarify;
        turn.requestId = outcome.value("request_id").toString();
        turn.stepId = outcome.value("step_id").toString();
        turn.exchangeId = outcome.value("exchange_id").toString();
        turn.text = outcome.value(turn.kind == OutcomeKind::Decline ? "reason" : "text").toString();
        turn.placementStatus = outcome.value("placement_status").toString();
        turn.placementReason = outcome.value("placement_reason").toString();
        turn.notPasted = row.value("not_pasted").toString();
        turn.targetKind = row.value("target_kind").toString();
        for (const QJsonValue &entry : row.value("clarifications").toArray()) {
            const QJsonObject item = entry.toObject();
            const QJsonObject answer = item.value("answer").toObject();
            turn.clarifications.append({item.value("request_id").toString(), item.value("exchange_id").toString(),
                                        item.value("step_id").toString(), item.value("question").toString(),
                                        item.value("waiting_for").toString(), answer.value("request_id").toString(),
                                        answer.value("text").toString(), answer.value("input").toString()});
        }
        conversation.turns.append(turn);
    }
    return conversation;
}

Request buildRequest(const Conversation &conversation, const Ask &ask) {
    Request request;
    request.ask = ask;
    request.requestId = newId();
    request.candidateSessionId = newId();
    request.from = conversation;
    Conversation &from = request.from;

    if (!from.isEmpty() && from.turns.constLast().kind == OutcomeKind::Author
        && from.turns.constLast().text.trimmed().isEmpty())
        from = {};
    if (!from.pendingExchangeId.isEmpty()) {
        request.answersQuestion = questionRow(from.turns, {from.pendingExchangeId, from.pendingStepId}) >= 0;
        if (!request.answersQuestion)
            from = {};
    }
    if (from.openingPasted.isEmpty()) {
        from.openingRaw = ask.openingRaw;
        from.openingPasted = ask.openingPasted;
        from.openingShown = ask.openingShown;
    }

    QJsonObject body{{"text", ask.text},
                     {"mode", "text_edit"},
                     {"persona_slug", "global"},
                     {"edit_request_text", ask.instruction},
                     {"app_bundle_id", ask.appId},
                     {"app_name", ask.appName},
                     {"hey_kivi_envelope", true},
                     {"hey_kivi_response_version", 2},
                     {"request_id", request.requestId},
                     {"candidate_session_id", request.candidateSessionId},
                     {"input", ask.input},
                     {"session_ledger", ledger(from, ask, true)},
                     {"logical_session_ledger", ledger(from, ask, false)},
                     {"evidence_capture_enabled", false},
                     {"suppress_persistence", true}};
    put(body, "session_id", from.sessionId);
    if (request.answersQuestion)
        body.insert("pending_exchange", QJsonObject{{"exchange_id", from.pendingExchangeId},
                                                    {"clarify_step_id", from.pendingStepId},
                                                    {"answer", ask.instruction}});
    put(body, "target_kind", ask.targetKind);
    if (ask.targetIsEditable)
        body.insert("target_is_editable", *ask.targetIsEditable);
    if (ask.targetCanReplace)
        body.insert("target_can_replace", *ask.targetCanReplace);
    for (auto it = ask.screen.begin(); it != ask.screen.end(); ++it) {
        if (it.key() == QLatin1String("screen_nodes") || it.key() == QLatin1String("focused_field"))
            body.insert(it.key(), it.value());
    }
    request.body = body;
    return request;
}

std::optional<Reply> parseReply(const QJsonObject &json) {
    const auto text = [](const QJsonObject &object, const char *key, int limit, bool *bad) {
        const QJsonValue value = object.value(QLatin1String(key));
        if (value.isNull() || value.isUndefined())
            return QString();
        const QString string = value.toString();
        if (!value.isString() || string.trimmed().isEmpty() || characters(string) > limit)
            *bad = true;
        return string;
    };
    const auto hasKeys = [](const QJsonObject &object, const QStringList &required, const QStringList &optional) {
        for (const QString &key : object.keys()) {
            if (!required.contains(key) && !optional.contains(key))
                return false;
        }
        for (const QString &key : required) {
            if (!object.contains(key))
                return false;
        }
        return true;
    };

    const QJsonObject envelope = json.value("envelope").toObject();
    if (!hasKeys(envelope, {"session", "exchange_id", "reason", "steps"},
                 {"answered_exchange_id", "answered_clarify_step_id"}))
        return std::nullopt;

    bool bad = false;
    Reply reply;
    reply.requestId = json.value("requestId").toString();
    reply.session = text(envelope, "session", 40, &bad);
    reply.exchangeId = text(envelope, "exchange_id", 160, &bad);
    reply.reason = text(envelope, "reason", kReasonLimit, &bad);
    reply.answeredExchangeId = envelope.value("answered_exchange_id").toString().trimmed();
    reply.answeredStepId = envelope.value("answered_clarify_step_id").toString().trimmed();

    static const QStringList verdicts{"new",           "continue",          "candidate", "replace_candidate",
                                      "cancel_candidate", "cancel_committed", "reset"};
    const QJsonValue steps = envelope.value("steps");
    if (bad || (!reply.session.isEmpty() && !verdicts.contains(reply.session)) || !steps.isArray()
        || steps.toArray().size() > 1)
        return std::nullopt;

    if (steps.toArray().isEmpty()) {
        if (reply.reason.isEmpty())
            return std::nullopt;
        return reply;
    }

    const QJsonObject object = steps.toArray().first().toObject();
    Reply::Step step;
    step.kind = object.value("kind").toString();
    if (step.kind == QLatin1String("author")) {
        if (!hasKeys(object, {"step_id", "kind", "target_id", "text", "regime", "placement"}, {"mode"}))
            return std::nullopt;
        step.stepId = text(object, "step_id", 160, &bad);
        step.text = text(object, "text", kTextLimit, &bad);
        step.targetId = object.value("target_id").toString();
        step.regime = object.value("regime").toString();
        step.placement = object.value("placement").toString();
        if (step.text.isEmpty() || reply.session.isEmpty() || !reply.reason.isEmpty()
            || !QStringList{"current_target", "last_kivi_paste"}.contains(step.targetId)
            || !QStringList{"edit", "generate", "mixed"}.contains(step.regime)
            || !QStringList{"replace_target", "insert_at_caret", "orb"}.contains(step.placement)
            || (object.contains("mode")
                && !QStringList{"edit", "author", "normal"}.contains(object.value("mode").toString())))
            return std::nullopt;
    } else if (step.kind == QLatin1String("clarify")) {
        if (!hasKeys(object, {"step_id", "kind", "question", "waiting_for"}, {}))
            return std::nullopt;
        step.stepId = text(object, "step_id", 160, &bad);
        step.question = text(object, "question", 500, &bad);
        step.waitingFor = object.value("waiting_for").toString();
        if (step.question.isEmpty() || !reply.reason.isEmpty() || reply.exchangeId.isEmpty()
            || !QStringList{"target", "details", "choice"}.contains(step.waitingFor))
            return std::nullopt;
    } else {
        return std::nullopt;
    }
    if (bad || step.stepId.isEmpty())
        return std::nullopt;
    reply.step = step;
    return reply;
}

Applied applyReply(const Request &request, const Reply &reply) {
    Applied applied;
    const Conversation &from = request.from;
    const Ask &ask = request.ask;
    const auto fail = [&applied](const char *code) {
        applied.failure = QLatin1String(code);
        return applied;
    };

    if (reply.requestId.compare(request.requestId, Qt::CaseInsensitive) != 0)
        return fail("HEY_KIVI_REQUEST_ID_MISMATCH");
    QString verdict = reply.session;
    if (verdict.isEmpty())
        verdict = from.sessionId.isEmpty() ? QStringLiteral("new") : QStringLiteral("continue");
    if (!verdictAllowed(verdict, from))
        return fail("HEY_KIVI_SESSION_TRANSITION_INVALID");

    const Question main = openQuestion(from.turns, false);
    const Question side = openQuestion(from.turns, true);
    Question answered;
    if (!reply.answeredExchangeId.isEmpty() || !reply.answeredStepId.isEmpty()) {
        const Question named{reply.answeredExchangeId, reply.answeredStepId};
        if (!main.isNull() && main.is(named))
            answered = main;
        else if (!side.isNull() && side.is(named))
            answered = side;
        else
            return fail("HEY_KIVI_ANSWER_CORRELATION_INVALID");
    } else if (request.answersQuestion && reply.exchangeId == from.pendingExchangeId
               && (!reply.step || reply.step->kind != QLatin1String("clarify"))) {
        answered = main.exchangeId == from.pendingExchangeId ? main : side;
    }

    const bool closes = verdict == QLatin1String("cancel_committed") || verdict == QLatin1String("reset");
    if ((closes || verdict == QLatin1String("cancel_candidate")) && reply.step)
        return fail("HEY_KIVI_CANCELLATION_OUTCOME_INVALID");

    Question stillOpen;
    if (verdict == QLatin1String("continue") && !main.is(answered))
        stillOpen = main;
    else if (verdict == QLatin1String("candidate") || verdict == QLatin1String("replace_candidate")
             || verdict == QLatin1String("cancel_candidate"))
        stillOpen = main;
    else if (verdict == QLatin1String("new") && !side.is(answered))
        stillOpen = side;

    Conversation &next = applied.conversation;
    next = from;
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
        QList<Turn> kept;
        bool newerTopic = false;
        for (auto it = from.turns.crbegin(); it != from.turns.crend(); ++it) {
            if (!onSideTopic(*it) || newerTopic)
                kept.prepend(*it);
            newerTopic = newerTopic || it->relation == QLatin1String("new");
        }
        next.turns = kept;
    }
    if (starts || next.sessionId.isEmpty())
        next.sessionId = request.candidateSessionId;
    next.appId = ask.appId;
    next.pendingExchangeId = stillOpen.exchangeId;
    next.pendingStepId = stillOpen.stepId;
    applied.sessionClosed = closes;

    if (!reply.step && reply.reason.isEmpty())
        return fail("HEY_KIVI_DECLINE_REASON_MISSING");

    Turn turn;
    const int row = answered.isNull() ? -1 : questionRow(next.turns, answered);
    if (row >= 0) {
        turn = next.turns.at(row);
        for (Clarification &clarification : turn.clarifications) {
            if (!clarification.answered() && clarification.exchangeId == answered.exchangeId
                && clarification.stepId == answered.stepId) {
                clarification.answerRequestId = request.requestId;
                clarification.answerText = ask.instruction;
                clarification.answerInput = ask.input;
            }
        }
    } else {
        turn.turnId = newId();
        turn.ordinal = next.totalTurns;
        turn.input = ask.input;
        turn.instruction = ask.instruction;
        turn.revisesTurnId = ask.revisesTurnId;
        turn.targetKind = ask.targetKind;
        turn.appId = ask.appId;
        turn.relation = verdict;
    }
    const bool asksTarget = row < 0 || (!turn.clarifications.isEmpty()
                                        && turn.clarifications.constLast().waitingFor == QLatin1String("target"));
    if (asksTarget && ask.targetKind == QLatin1String("active_host_selection") && !ask.text.trimmed().isEmpty()
        && !longerThan(ask.text, kSourceLimit)) {
        turn.source = ask.text;
        turn.sourceCut = longerThan(ask.text, kSourceShown);
    }
    turn.requestId = request.requestId;
    turn.stepId = reply.step ? reply.step->stepId : QString();
    turn.exchangeId.clear();
    turn.placementStatus.clear();
    turn.placementReason.clear();
    turn.notPasted.clear();

    if (!reply.step) {
        turn.kind = OutcomeKind::Decline;
        turn.text = reply.reason;
    } else if (reply.step->kind == QLatin1String("clarify")) {
        if (turn.clarifications.size() >= Conversation::kQuestions)
            return fail("HEY_KIVI_CLARIFICATION_LIMIT");
        turn.kind = OutcomeKind::Clarify;
        turn.exchangeId = reply.exchangeId;
        turn.text = reply.step->question;
        turn.clarifications.append({request.requestId, reply.exchangeId, reply.step->stepId, reply.step->question,
                                    reply.step->waitingFor, {}, {}, {}});
        next.pendingExchangeId = reply.exchangeId;
        next.pendingStepId = reply.step->stepId;
    } else {
        turn.kind = OutcomeKind::Author;
        turn.text = reply.step->text;
        applied.targetId = reply.step->targetId;
        applied.regime = reply.step->regime;
        applied.placement = reply.step->placement;
        applied.requested = reply.step->placement;
        const bool current = applied.targetId == QLatin1String("current_target");
        const bool replaces = current
                              && (ask.targetKind == QLatin1String("active_host_selection")
                                  || ask.targetKind == QLatin1String("last_kivi_paste"));
        if ((applied.regime == QLatin1String("edit") && applied.placement == QLatin1String("insert_at_caret"))
            || (applied.placement == QLatin1String("insert_at_caret") && !current)
            || (applied.placement == QLatin1String("replace_target") && !replaces))
            applied.placement = QStringLiteral("orb");
        if (applied.placement == QLatin1String("orb"))
            turn.placementStatus = QStringLiteral("kept_in_orb");
        if (applied.placement == QLatin1String("orb"))
            turn.placementReason = QStringLiteral("service_requested_orb");
    }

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
    return applied;
}

bool readySupportsHeyKivi(const QJsonObject &json) {
    const QJsonObject contracts = json.value("contracts").toObject();
    return contracts.value("hey_kivi_edit").toInt() >= 1 && contracts.value("hey_kivi_edit_enabled").toBool();
}

} // namespace kivi::take::heykivi
