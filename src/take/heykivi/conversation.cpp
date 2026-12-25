#include "take/heykivi/conversation.h"

#include "take/heykivi/turn_row.h"

#include <QJsonArray>

namespace kivi::take::heykivi {

namespace {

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

Turn turnFromRow(const QJsonObject &row) {
    const QJsonObject outcome = row.value("outcome").toObject();
    const QJsonObject source = row.value("selected_source").toObject();
    const QString kind = outcome.value("kind").toString();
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
    return turn;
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

void Conversation::placed(const QString &turnId, const QString &status, const QString &reason, const QString &line) {
    for (Turn &turn : turns) {
        if (turn.turnId != turnId)
            continue;
        turn.placementStatus = status;
        turn.placementReason = reason;
        turn.notPasted = line;
    }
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
    for (const QJsonValue &value : json.value("rows").toArray())
        conversation.turns.append(turnFromRow(value.toObject()));
    return conversation;
}

bool readySupportsHeyKivi(const QJsonObject &json) {
    const QJsonObject contracts = json.value("contracts").toObject();
    return contracts.value("hey_kivi_edit").toInt() >= 1 && contracts.value("hey_kivi_edit_enabled").toBool();
}

} // namespace kivi::take::heykivi
