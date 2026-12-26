#include "desktop/own_writes.h"

#include "core/timings.h"

#include <QDateTime>

namespace kivi::desktop {

namespace {

// Two copies are the same when only trailing space tells them apart.
QString historyKey(const QString &text) {
    QString key = text.normalized(QString::NormalizationForm_C);
    qsizetype end = key.size();
    while (end > 0 && key.at(end - 1).isSpace())
        --end;
    key.truncate(end);
    return key;
}

} // namespace

void OwnWrites::add(const QString &text) {
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    const qint64 keep = Kivi::kTimings.desktop.ownClipboardWrite;
    const QMutexLocker lock(&m_lock);
    m_written.removeIf([&](const auto &entry) { return now - entry.first > keep; });
    m_written.append({now, historyKey(text)});
}

void OwnWrites::add(const Formats &formats) {
    for (const Format &format : formats) {
        if (format.mime.startsWith(QLatin1String("text/plain")) || format.mime == QLatin1String("UTF8_STRING")
            || format.mime == QLatin1String("STRING"))
            add(QString::fromUtf8(format.data));
    }
}

void OwnWrites::removeLast() {
    const QMutexLocker lock(&m_lock);
    m_written.removeLast();
}

bool OwnWrites::contains(const QString &text) const {
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    const QString key = historyKey(text);
    const QMutexLocker lock(&m_lock);
    for (const auto &[at, written] : m_written) {
        if (now - at <= Kivi::kTimings.desktop.ownClipboardWrite && written == key)
            return true;
    }
    return false;
}

} // namespace kivi::desktop
