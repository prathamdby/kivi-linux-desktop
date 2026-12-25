#pragma once

#include "core/timings.h"
#include "take/session.h"
#include "take/wire.h"

#include <QDeadlineTimer>
#include <QNetworkAccessManager>
#include <QObject>
#include <QTimer>

class QNetworkReply;

namespace kivi::take {

// Asks for the text of a session whose connection ended before the final
// arrived, until the server has it or the wait is over.
class LateFinal : public QObject {
    Q_OBJECT

public:
    LateFinal(const QString &restUrl, const QString &sessionId, const QString &bearer, const Kivi::Timings &timings,
              QObject *parent = nullptr);

    void useBearer(const QString &bearer) { m_bearer = bearer; } // from the next question on

signals:
    void found(const kivi::take::ServerMessage &final);
    void failed(const kivi::take::Failure &failure);

private:
    void ask();
    void onReply(QNetworkReply *reply);
    void giveUp(const char *code, const Message &why);

    QUrl m_url;
    QString m_bearer;
    const Kivi::Timings &m_timings;
    QTimer m_nextAsk;
    const QDeadlineTimer m_window; // no question is asked after it; one already asked may still be answered
    int m_troubles = 0;
    // Last, so it goes first and takes its requests with it.
    QNetworkAccessManager m_network;
};

} // namespace kivi::take
