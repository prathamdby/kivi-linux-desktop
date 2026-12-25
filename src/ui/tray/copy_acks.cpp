#include "ui/tray/copy_acks.h"

#include <QCoreApplication>
#include <QTimer>

using namespace Qt::StringLiterals;

namespace kivi::ui {

CopyAcks::CopyAcks(const Kivi::Timings &timings, QObject *parent) : QObject(parent), m_timings(timings) {}

QVariantMap CopyAcks::maps() const {
    QVariantMap acks;
    for (const auto &item : m_acks) {
        acks.insert(item.first, QVariantMap{{u"text"_s, item.second.text},
                                            {u"error"_s, item.second.error},
                                            {u"fading"_s, item.second.fading}});
    }
    return acks;
}

void CopyAcks::show(const QString &key, bool copied) {
    Ack ack;
    ack.text = copied ? QCoreApplication::translate("Kivi", "copied — go paste it")
                     : QCoreApplication::translate("Kivi", "couldn’t copy — try again");
    ack.error = !copied;
    if (copied) {
        ack.timer = std::make_unique<QTimer>();
        ack.timer->setSingleShot(true);
        ack.timer->setInterval(m_timings.tray.copyAck);
        QObject::connect(ack.timer.get(), &QTimer::timeout, this, [this, key] { fade(key); });
        ack.timer->start();
    }
    m_acks.insert_or_assign(key, std::move(ack));
    emit changed();
}

void CopyAcks::clear() {
    if (m_acks.empty())
        return;
    m_acks.clear();
    emit changed();
}

void CopyAcks::fade(const QString &key) {
    const auto ack = m_acks.find(key);
    if (ack == m_acks.end() || ack->second.fading)
        return;
    if (m_retried && m_retried(key)) {
        remove(key);
        return;
    }
    ack->second.fading = true;
    emit changed();
    QTimer *timer = ack->second.timer.get();
    timer->setInterval(m_timings.tray.copyFade);
    QObject::disconnect(timer, nullptr, this, nullptr);
    QObject::connect(timer, &QTimer::timeout, this, [this, key] { remove(key); });
    timer->start();
}

void CopyAcks::remove(const QString &key) {
    const auto ack = m_acks.find(key);
    if (ack == m_acks.end())
        return;
    if (QTimer *timer = ack->second.timer.release())
        timer->deleteLater();
    m_acks.erase(ack);
    emit changed();
}

} // namespace kivi::ui
