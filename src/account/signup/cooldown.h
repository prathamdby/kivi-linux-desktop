#pragma once

#include "core/timings.h"

#include <QtGlobal>

#include <functional>

namespace kivi::account {

class ResendCooldown {
public:
    explicit ResendCooldown(qint64 lengthMs = Kivi::kTimings.signUp.resend, std::function<qint64()> nowMs = {});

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

} // namespace kivi::account
