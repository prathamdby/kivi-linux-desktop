#include "take/heykivi/conversation.h"

#include "take/heykivi/turn_row.h"

#include <QJsonArray>

namespace kivi::take::heykivi {

namespace {

QJsonObject legacyAuthorResult(const Turn &turn) {
    QString text = prefix(turn.text, 2048);
    if (text.trimmed().isEmpty())
        text = prefix(turn.text.trimmed(), 2048);
    return {{"step_id", turn.stepId},
            {"text", text},
            {"regime", "generate"},
            {"semantic_target_id", "current_target"},
            {"intended_placement", "orb"},
            {"terminal_state", "completed"},
            {"created_at", 0}};
}

void putOpenQuestion(QJsonObject &row, const Turn &turn) {
    for (auto it = turn.clarifications.crbegin(); it != turn.clarifications.crend(); ++it) {
        if (it->answered())
            continue;
        row.insert("clarification_question", prefix(it->question, 480));
        row.insert("clarification_waiting_for", prefix(it->waitingFor, 220));
        break;
    }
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
    case OutcomeKind::Author:
        row.insert("state", "completed");
        row.insert("result", legacyAuthorResult(turn));
        break;
    case OutcomeKind::Clarify:
        row.insert("state", "awaiting_clarification");
        row.insert("exchange_id", turn.exchangeId);
        row.insert("clarify_step_id", turn.stepId);
        putOpenQuestion(row, turn);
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

void prepareFrom(Request &request) {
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
        from.openingRaw = request.ask.openingRaw;
        from.openingPasted = request.ask.openingPasted;
        from.openingShown = request.ask.openingShown;
    }
}

QJsonObject requestBody(const Request &request) {
    const Ask &ask = request.ask;
    const Conversation &from = request.from;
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
    return body;
}

} // namespace

Request buildRequest(const Conversation &conversation, const Ask &ask) {
    Request request;
    request.ask = ask;
    request.requestId = newId();
    request.candidateSessionId = newId();
    request.from = conversation;
    prepareFrom(request);
    request.body = requestBody(request);
    return request;
}

} // namespace kivi::take::heykivi
