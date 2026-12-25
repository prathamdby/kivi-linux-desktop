#include "audio/mic_test.h"

#include <QDateTime>

#include <algorithm>
#include <cmath>
#include <exception>

namespace Kivi {

namespace {

const QString kReady = QStringLiteral("Microphone ready. Speak to test; nothing is sent or saved.");
const QString kStarting = QStringLiteral("Getting your microphone ready… nothing is sent or saved.");
const QString kRetry = QStringLiteral("The microphone is taking longer to respond. Trying once more…");
const QString kNoAudio =
    QStringLiteral("The microphone didn't send audio. Check its connection or choose another microphone, then try again.");
const QString kStopped =
    QStringLiteral("The microphone stopped sending audio. Reconnect it or choose another microphone, then try again.");
const QString kStartFailed =
    QStringLiteral("Couldn't start microphone capture. Check your sound settings or choose another microphone, then try again.");

} // namespace

MicTest::MicTest(SourceFactory makeSource, std::function<QString()> preferredDevice, QObject *parent)
    : MicTest(std::move(makeSource), std::move(preferredDevice), Options(), parent)
{
}

MicTest::MicTest(SourceFactory makeSource, std::function<QString()> preferredDevice, Options options,
                 QObject *parent)
    : QObject(parent)
    , m_makeSource(std::move(makeSource))
    , m_preferredDevice(std::move(preferredDevice))
    , m_options(std::move(options))
{
    if (m_options.packetTimeoutMs <= 0)
        m_options.packetTimeoutMs = 8000;
    if (m_options.retryDelayMs < 0)
        m_options.retryDelayMs = 300;
    if (m_options.pollIntervalMs <= 0)
        m_options.pollIntervalMs = 80;
    m_timer.setInterval(m_options.pollIntervalMs);
    connect(&m_timer, &QTimer::timeout, this, &MicTest::tick);
}

double MicTest::meterFraction(double level)
{
    if (!std::isfinite(level) || level <= 0.0)
        return 0.0;
    return std::max(0.03, std::min(1.0, level));
}

QString MicTest::readyNotice(const QString &preferredDevice, const QList<Device> &devices)
{
    if (preferredDevice.isEmpty())
        return kReady;
    for (const Device &device : devices) {
        if (device.name == preferredDevice)
            return kReady;
    }
    QString defaultName;
    for (const Device &device : devices) {
        if (device.isDefault) {
            defaultName = device.label.isEmpty() ? device.name : device.label;
            break;
        }
    }
    return QStringLiteral("Testing the system default")
        + (defaultName.isEmpty() ? QString() : QStringLiteral(" (%1)").arg(defaultName));
}

qint64 MicTest::now() const
{
    if (m_options.nowMs)
        return m_options.nowMs();
    return QDateTime::currentMSecsSinceEpoch();
}

void MicTest::start()
{
    if (m_state != State::Idle)
        return;
    if (!m_loaded || !m_visible || !m_accessAvailable || m_sessionLocked)
        return;
    m_attempt = 0;
    m_hearing.clear();
    m_attemptStartedAt = now();
    setMeterVisible(false);
    setLevel(0.0);
    setState(State::Starting);
    setNotice(kStarting, false);
    beginAttempt();
}

void MicTest::beginAttempt()
{
    cleanupSource();
    try {
        if (!m_makeSource)
            throw std::exception();
        m_source = m_makeSource();
        if (!m_source.start)
            throw std::exception();
        m_source.start();
    } catch (...) {
        finishWithNotice(kStartFailed, true);
        return;
    }
    m_attemptStartedAt = now();
    const QString failure = currentFailure();
    if (!failure.isEmpty()) {
        finishWithNotice(failure, true);
        return;
    }
    if (m_source.isLive && m_source.isLive())
        becomeLive();
}

void MicTest::becomeLive()
{
    m_lastPacket = now();
    m_hearing = currentActiveDeviceId();
    setState(State::Live);
    setNotice(readyNotice(m_preferredDevice ? m_preferredDevice() : QString(),
                          m_source.devices ? m_source.devices() : QList<Device>{}),
              false);
    setMeterVisible(true);
}

void MicTest::cleanupSource()
{
    if (m_source.stop) {
        try {
            m_source.stop();
        } catch (...) {
        }
    }
    m_source = Source{};
}

QString MicTest::currentFailure() const
{
    if (!m_source.failure)
        return {};
    try {
        return m_source.failure();
    } catch (...) {
        return kStartFailed;
    }
}

QString MicTest::currentActiveDeviceId() const
{
    if (!m_source.activeDeviceId)
        return {};
    try {
        return m_source.activeDeviceId();
    } catch (...) {
        return {};
    }
}

void MicTest::tick()
{
    if (m_state == State::Idle)
        return;
    const qint64 current = now();
    if (m_state == State::Retrying) {
        if (current < m_retryAt)
            return;
        m_attempt = 1;
        setState(State::Starting);
        beginAttempt();
        return;
    }
    if (m_state == State::Starting) {
        const QString failure = currentFailure();
        if (!failure.isEmpty()) {
            finishWithNotice(failure, true);
            return;
        }
        if (m_source.isLive && m_source.isLive()) {
            becomeLive();
            return;
        }
        if (current - m_attemptStartedAt >= m_options.packetTimeoutMs) {
            if (m_attempt == 0) {
                cleanupSource();
                setState(State::Retrying);
                setNotice(kRetry, false);
                m_retryAt = current + m_options.retryDelayMs;
            } else {
                finishWithNotice(kNoAudio, true);
            }
        }
        return;
    }
    // Live
    const QString failure = currentFailure();
    if (!failure.isEmpty()) {
        finishWithNotice(failure, true);
        return;
    }
    const QString active = currentActiveDeviceId();
    if (!active.isEmpty() && active != m_hearing) {
        m_hearing = active;
        setNotice(readyNotice(m_preferredDevice ? m_preferredDevice() : QString(),
                              m_source.devices ? m_source.devices() : QList<Device>{}),
                  false);
    }
    if (m_source.lastFrameMs) {
        try {
            const qint64 frame = m_source.lastFrameMs();
            if (frame > m_lastPacket)
                m_lastPacket = frame;
        } catch (...) {
        }
    }
    if (current - m_lastPacket >= m_options.packetTimeoutMs) {
        finishWithNotice(kStopped, true);
        return;
    }
    double raw = 0.0;
    if (m_source.level) {
        try {
            raw = m_source.level();
        } catch (...) {
            raw = 0.0;
        }
    }
    setLevel(raw);
}

void MicTest::stop()
{
    if (m_state == State::Idle)
        return;
    cleanupSource();
    setMeterVisible(false);
    setLevel(0.0);
    setState(State::Idle);
}

void MicTest::toggle()
{
    if (testing())
        stop();
    else
        start();
}

void MicTest::restartForSelection(bool allowRestart)
{
    const bool wasTesting = testing();
    stop();
    if (wasTesting && allowRestart && m_loaded && m_visible && !m_sessionLocked && m_accessAvailable)
        start();
}

void MicTest::setAccessAvailable(bool available)
{
    if (m_accessAvailable == available)
        return;
    m_accessAvailable = available;
    emit accessAvailableChanged();
}

void MicTest::setLoaded(bool value)
{
    if (m_loaded == value)
        return;
    m_loaded = value;
    if (!m_loaded)
        stop();
    emit loadedChanged();
}

void MicTest::setVisible(bool value)
{
    if (m_visible == value)
        return;
    m_visible = value;
    if (!m_visible)
        stop();
    emit visibleChanged();
}

void MicTest::setSessionLocked(bool locked)
{
    if (m_sessionLocked == locked)
        return;
    m_sessionLocked = locked;
    if (locked)
        stop();
    emit sessionLockedChanged();
}

void MicTest::setState(State state)
{
    if (m_state == state)
        return;
    const bool wasTesting = m_state != State::Idle;
    m_state = state;
    const bool isTesting = m_state != State::Idle;
    updateTimer();
    if (wasTesting != isTesting)
        emit testingChanged();
}

void MicTest::setNotice(const QString &text, bool failed)
{
    if (m_notice == text && m_noticeFailed == failed)
        return;
    m_notice = text;
    m_noticeFailed = failed;
    emit noticeChanged();
}

void MicTest::setMeterVisible(bool visible)
{
    if (m_meterVisible == visible)
        return;
    m_meterVisible = visible;
    emit meterVisibleChanged();
}

void MicTest::setLevel(double raw)
{
    const double clamped = std::isfinite(raw) ? std::max(0.0, std::min(1.0, raw)) : 0.0;
    if (qFuzzyCompare(m_level + 1.0, clamped + 1.0))
        return;
    m_level = clamped;
    emit levelChanged();
}

void MicTest::finishWithNotice(const QString &text, bool failed)
{
    cleanupSource();
    setMeterVisible(false);
    setNotice(text, failed);
    setState(State::Idle);
}

void MicTest::updateTimer()
{
    if (!m_options.selfTick)
        return;
    if (m_state == State::Idle)
        m_timer.stop();
    else if (!m_timer.isActive())
        m_timer.start();
}

} // namespace Kivi
