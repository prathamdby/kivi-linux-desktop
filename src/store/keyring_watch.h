#pragma once

#include "core/timings.h"

#include <QObject>
#include <QString>
#include <QTimer>

namespace kivi::store {

// The wait for a keyring that has failed to hand over `key`: once in a while it
// asks, without prompting, whether the key can be had now.
class KeyringWatch : public QObject {
    Q_OBJECT

public:
    KeyringWatch(QString key, const Kivi::Timings &timings, QObject *parent = nullptr);

    void start();
    void stop();
    bool waiting() const { return m_timer.isActive(); }
    // Asks now instead of at the next turn, if waiting.
    void checkNow();

signals:
    // The wait is over by the time this is heard.
    void opened();

private:
    void ask();

    QString m_key;
    QTimer m_timer;
};

} // namespace kivi::store
