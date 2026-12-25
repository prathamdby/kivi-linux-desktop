#include "take/late_final.h"

#include "core/client.h"

#include <QJsonDocument>
#include <QNetworkReply>
#include <QUrl>

using namespace Qt::StringLiterals;

namespace kivi::take {

namespace {
constexpr int kMaxTroubles = 6;
} // namespace

LateFinal::LateFinal(const QString &restUrl, const QString &sessionId, const QString &bearer,
                     const Kivi::Timings &timings, QObject *parent)
    : QObject(parent), m_url(restUrl), m_bearer(bearer), m_timings(timings) {
    m_url.setPath(u"/v1/sessions/%1/final"_s.arg(QString::fromLatin1(QUrl::toPercentEncoding(sessionId))));
    m_nextAsk.setSingleShot(true);
    connect(&m_nextAsk, &QTimer::timeout, this, &LateFinal::ask);
    m_window.setSingleShot(true);
    connect(&m_window, &QTimer::timeout, this, [this] {
        giveUp("LATE_FINAL_TIMEOUT", {QT_TRANSLATE_NOOP("Kivi", "Kivi could not recover the final text.")});
    });
    m_nextAsk.start(0);
    m_window.start(m_timings.dictation.lateFinalWindow);
}

void LateFinal::ask() {
    QNetworkRequest request(m_url);
    request.setRawHeader("Authorization", "Bearer " + m_bearer.toUtf8());
    request.setRawHeader("Accept", "application/json");
    request.setRawHeader("User-Agent", QByteArray("Kivi/") + Kivi::kClientVersion);
    QNetworkReply *reply = m_network.get(request);
    connect(reply, &QNetworkReply::finished, this, [this, reply] {
        reply->deleteLater();
        onReply(reply);
    });
}

void LateFinal::onReply(QNetworkReply *reply) {
    const Message unavailable{QT_TRANSLATE_NOOP("Kivi", "Kivi could not recover the final text.")};
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const QJsonObject answer = QJsonDocument::fromJson(reply->readAll()).object();
    const QString state = answer.value("state"_L1).toString();

    if (state == "in_progress"_L1 || state == "not_ready"_L1) {
        const auto &wait = m_timings.dictation;
        m_nextAsk.start(qBound(wait.lateFinalPollMin,
                               answer.value("retry_after_ms"_L1).toInt(wait.lateFinalPoll), wait.lateFinalPollMax));
    } else if (status == 200 && state == "completed"_L1) {
        for (const auto key : {"session_id"_L1, "formatted_text"_L1, "raw_transcript"_L1}) {
            if (!answer.value(key).isString()) {
                giveUp("LATE_FINAL_INVALID", {QT_TRANSLATE_NOOP("Kivi", "Kivi's recovered answer was incomplete.")});
                return;
            }
        }
        QJsonObject final = answer;
        final.insert("type"_L1, "final"_L1);
        m_window.stop();
        emit found(parseServerMessage(final));
    } else if (status == 401 || status == 403) {
        giveUp("UNAUTHORIZED", {QT_TRANSLATE_NOOP("Kivi", "Your Sarvam session expired. Sign in again.")});
    } else if (status == 0 || status >= 500) {
        if (++m_troubles < kMaxTroubles)
            m_nextAsk.start(qMin(m_timings.dictation.lateFinalPoll * m_troubles, m_timings.dictation.lateFinalPollMax));
        else
            giveUp("LATE_FINAL_UNAVAILABLE",
                   {QT_TRANSLATE_NOOP("Kivi", "Could not reach Kivi to recover the final text.")});
    } else {
        giveUp("LATE_FINAL_UNAVAILABLE", unavailable);
    }
}

void LateFinal::giveUp(const char *code, const Message &why) {
    m_window.stop();
    m_nextAsk.stop();
    emit failed({QString::fromLatin1(code), why});
}

} // namespace kivi::take
