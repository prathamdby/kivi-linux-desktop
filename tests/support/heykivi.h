#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <QString>

namespace support {

inline QJsonObject envelope(const QString &session, const QJsonArray &steps, const QJsonValue &exchangeId = QJsonValue::Null,
                            const QJsonValue &reason = QJsonValue::Null) {
    return {{"session", session}, {"exchange_id", exchangeId}, {"reason", reason}, {"steps", steps}};
}

inline QJsonObject authorEnvelope(const QString &session, const QString &text, const QString &placement,
                                  const QString &regime = "generate") {
    return envelope(session, {QJsonObject{{"step_id", "step-1"},
                                          {"kind", "author"},
                                          {"target_id", "current_target"},
                                          {"text", text},
                                          {"regime", regime},
                                          {"placement", placement}}});
}

inline QJsonObject clarifyEnvelope(const QString &session, const QString &question, const QString &waitingFor = "details") {
    return envelope(session,
                    {QJsonObject{{"step_id", "step-q"},
                                 {"kind", "clarify"},
                                 {"question", question},
                                 {"waiting_for", waitingFor}}},
                    "exchange-1");
}

inline QJsonObject declineEnvelope(const QString &session, const QString &reason) {
    return envelope(session, {}, QJsonValue::Null, reason.isEmpty() ? QJsonValue(QJsonValue::Null) : QJsonValue(reason));
}

inline QJsonObject replyJson(const QString &requestId, const QJsonObject &body) {
    return {{"requestId", requestId}, {"envelope", body}};
}

} // namespace support
