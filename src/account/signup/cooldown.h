#pragma once

#include <QtGlobal>

#include <functional>

namespace Kivi::Account {

class ResendCooldown {
public:
    explicit ResendCooldown(qint64 lengthMs = 30000, std::function<qint64()> nowMs = {});

    void start();
    void reset();
    int secondsLeft() const;
    bool isReady() const { return secondsLeft() == 0; }

private:
    qint64 m_lengthMs;
    std::function<qint64()> m_nowMs;
    qint64 m_readyAtMs = 0;
    bool m_running = false;
};

} // namespace Kivi::Account
