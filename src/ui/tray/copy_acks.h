#pragma once

#include "core/timings.h"

#include <QObject>
#include <QString>
#include <QTimer>
#include <QVariantMap>

#include <functional>
#include <map>
#include <memory>

namespace kivi::ui {

// The popover's "copied" confirmations: the text, the error, and the fade.
class CopyAcks : public QObject {
    Q_OBJECT

public:
    explicit CopyAcks(const Kivi::Timings &timings, QObject *parent = nullptr);

    QVariantMap maps() const;
    void show(const QString &key, bool copied);
    void clear();

    void setRetried(std::function<bool(const QString &key)> retried) { m_retried = std::move(retried); }

signals:
    void changed();

private:
    struct Ack {
        QString text;
        bool error = false;
        bool fading = false;
        std::unique_ptr<QTimer> timer;
    };

    void fade(const QString &key);
    void remove(const QString &key);

    Kivi::Timings m_timings;
    std::function<bool(const QString &)> m_retried;
    std::map<QString, Ack> m_acks;
};

} // namespace kivi::ui
