#pragma once

#include "take/heykivi/conversation.h"

#include <QJsonObject>
#include <QList>
#include <QTextBoundaryFinder>
#include <QUuid>

namespace kivi::take::heykivi {

constexpr int kReasonLimit = 500;
constexpr int kTextLimit = 40000;
constexpr int kSourceShown = 600;
constexpr int kSourceLimit = 24000;

inline int characters(const QString &text) {
    return int(text.toUcs4().size());
}

inline QString prefix(const QString &text, int count) {
    QTextBoundaryFinder finder(QTextBoundaryFinder::Grapheme, text);
    qsizetype end = 0;
    for (int i = 0; i < count && end >= 0 && end < text.size(); ++i)
        end = finder.toNextBoundary();
    return end < 0 ? text : text.left(end);
}

inline bool longerThan(const QString &text, int count) {
    return prefix(text, count).size() < text.size();
}

inline QString newId() {
    return QUuid::createUuid().toString(QUuid::WithoutBraces);
}

inline void put(QJsonObject &object, const char *key, const QString &value) {
    if (!value.isEmpty())
        object.insert(QLatin1String(key), value);
}

inline bool onSideTopic(const Turn &turn) {
    return turn.relation == QLatin1String("candidate") || turn.relation == QLatin1String("replace_candidate");
}

struct Question {
    QString exchangeId, stepId;
    bool isNull() const { return exchangeId.isEmpty(); }
    bool is(const Question &other) const { return exchangeId == other.exchangeId && stepId == other.stepId; }
};

QJsonObject logicalRow(const Turn &turn);
int questionRow(const QList<Turn> &turns, const Question &question);

} // namespace kivi::take::heykivi
