#pragma once

#include <QJsonObject>
#include <QList>
#include <QString>
#include <optional>

namespace kivi::take::heykivi {

enum class OutcomeKind { Author, Clarify, Decline };

struct Clarification {
    QString requestId, exchangeId, stepId, question, waitingFor;
    QString answerRequestId, answerText, answerInput;
    bool answered() const { return !answerRequestId.isEmpty(); }
};

struct Turn {
    QString turnId;
    int ordinal = 0;
    QString input, instruction, appId, relation, revisesTurnId, targetKind;
    QString source;
    bool sourceCut = false;
    QList<Clarification> clarifications;
    OutcomeKind kind = OutcomeKind::Author;
    QString requestId, stepId, exchangeId;
    QString text;
    QString placementStatus, placementReason, notPasted;
};

QString sourcePreview(const Turn &turn);

struct Conversation {
    static constexpr int kTurns = 5;
    static constexpr int kQuestions = 20;

    QString sessionId;
    QString appId;
    int totalTurns = 0;
    QList<Turn> turns;
    QString pendingExchangeId, pendingStepId;
    QString openingRaw, openingPasted;
    bool openingShown = false;

    bool isEmpty() const { return turns.isEmpty(); }
    const Turn *pendingTurn() const;
    QString currentText() const;
    void placed(const QString &turnId, const QString &status, const QString &reason, const QString &notPasted);

    QJsonObject toJson() const;
    static Conversation fromJson(const QJsonObject &json);
};

struct Ask {
    QString instruction;
    QString input = QStringLiteral("voice");
    QString text;
    QString appId, appName;
    QString targetKind;
    std::optional<bool> targetIsEditable, targetCanReplace;
    QJsonObject screen;
    QString revisesTurnId;
    QString openingRaw, openingPasted;
    bool openingShown = false;
};

struct Request {
    Ask ask;
    QString requestId, candidateSessionId;
    Conversation from;
    bool answersQuestion = false;
    QJsonObject body;
};

struct Reply {
    struct Step {
        QString kind, stepId;
        QString targetId, text, regime, placement;
        QString question, waitingFor;
    };
    QString requestId;
    QString session, exchangeId, reason, answeredExchangeId, answeredStepId;
    std::optional<Step> step;
};

struct Applied {
    QString failure;
    Conversation conversation;
    OutcomeKind kind = OutcomeKind::Author;
    QString turnId, stepId, text, targetId, placement, regime;
    bool sessionClosed = false;
    QString requested;
};

Request buildRequest(const Conversation &conversation, const Ask &ask);
std::optional<Reply> parseReply(const QJsonObject &json);
Applied applyReply(const Request &request, const Reply &reply);
bool readySupportsHeyKivi(const QJsonObject &json);

} // namespace kivi::take::heykivi
