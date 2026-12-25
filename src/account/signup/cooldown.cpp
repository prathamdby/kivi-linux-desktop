#include "account/signup/cooldown.h"

#include <chrono>

namespace Kivi::Account {

namespace {

qint64 steadyMs() {
    using namespace std::chrono;
    return duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
}

} // namespace

ResendCooldown::ResendCooldown(qint64 lengthMs, std::function<qint64()> nowMs)
    : m_lengthMs(lengthMs), m_nowMs(nowMs ? std::move(nowMs) : steadyMs) {}

void ResendCooldown::start() {
    m_running = true;
    m_readyAtMs = m_nowMs() + m_lengthMs;
}

void ResendCooldown::reset() {
    m_running = false;
}

int ResendCooldown::secondsLeft() const {
    if (!m_running)
        return 0;
    return static_cast<int>((qMax<qint64>(0, m_readyAtMs - m_nowMs()) + 999) / 1000);
}

} // namespace Kivi::Account
