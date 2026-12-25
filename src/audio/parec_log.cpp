#include "audio/parec_log.h"

#include <QRegularExpression>
#include <algorithm>

using namespace Qt::StringLiterals;

namespace kivi::audio {

namespace {

constexpr qsizetype kMaxProblem = 4096;

bool isOrdinary(const QByteArray &line) {
    static constexpr const char *kOrdinary[] = {
        "Opening a ",         "Connection established.", "Stream successfully created.", "Buffer metrics:",
        "Using sample spec ", "Connected to device ",    "Time: ",                       "Stream started.",
        "Stream overrun.",    "Stream underrun.",        "Stream device suspended.",     "Stream device resumed.",
        "Stream moved to ",   "Stream buffer attributes changed.",                       "Got signal, exiting.",
        "Got EOF.",           "Got event ",              "Cork request ",                "Warning: ",
    };
    return line.isEmpty()
           || std::any_of(std::begin(kOrdinary), std::end(kOrdinary),
                          [&line](const char *start) { return line.startsWith(start); });
}

} // namespace

void ParecLog::read(const QByteArray &bytes) {
    m_unfinished.append(bytes);
    // The running time ends in a carriage return, so that it overwrites itself.
    m_unfinished.replace('\r', '\n');
    qsizetype start = 0;
    for (qsizetype end; (end = m_unfinished.indexOf('\n', start)) >= 0; start = end + 1)
        readLine(m_unfinished.sliced(start, end - start).trimmed());
    m_unfinished.remove(0, start);
}

void ParecLog::readLine(const QByteArray &line) {
    static const QRegularExpression format(u"^Using sample spec 's16le ([1-9][0-9]?)ch 16000Hz'"_s);
    if (const auto match = format.match(QString::fromUtf8(line)); match.hasMatch())
        m_channels = match.capturedView(1).toInt();
    if (!isOrdinary(line))
        m_problem = (m_problem + line + '\n').right(kMaxProblem);
}

QString ParecLog::problem() const {
    const QByteArray last = m_unfinished.trimmed();
    return QString::fromUtf8(isOrdinary(last) ? m_problem : m_problem + last).trimmed();
}

} // namespace kivi::audio
