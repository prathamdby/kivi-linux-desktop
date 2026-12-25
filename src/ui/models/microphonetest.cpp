#include "ui/models/microphonetest.h"

#include "ui/models/text.h"

#include <QPointer>

#include <algorithm>
#include <cmath>
#include <utility>

using namespace Qt::StringLiterals;

namespace kivi::ui {

namespace {

Message notice(const char *text) {
    return {text, {}, {}};
}

Message startingNotice() {
    return notice(QT_TRANSLATE_NOOP("Kivi", "Getting your microphone ready… nothing is sent or saved."));
}

Message retryNotice() {
    return notice(QT_TRANSLATE_NOOP("Kivi", "The microphone is taking longer to respond. Trying once more…"));
}

Message stoppedNotice() {
    return notice(QT_TRANSLATE_NOOP(
        "Kivi", "The microphone stopped sending audio. Reconnect it or choose another microphone, then try again."));
}

Message noAudioNotice() {
    return notice(QT_TRANSLATE_NOOP(
        "Kivi", "The microphone didn't send audio. Check its connection or choose another microphone, then try "
                "again."));
}

Message startFailedNotice() {
    return notice(QT_TRANSLATE_NOOP(
        "Kivi",
        "Couldn't start microphone capture. Check your sound settings or choose another microphone, then try again."));
}

} // namespace

MicrophoneTest::MicrophoneTest(AudioCapture &capture, Kivi::Timings timings, QObject *parent)
    : QObject(parent), m_capture(capture), m_timings(std::move(timings)) {
    m_tick.setInterval(m_timings.audio.micTestPoll);
    connect(&m_tick, &QTimer::timeout, this, &MicrophoneTest::checkDeadline);
    connect(&m_capture, &AudioCapture::chunk, this, &MicrophoneTest::onChunk);
    connect(&m_capture, &AudioCapture::levelChanged, this, &MicrophoneTest::onLevel);
    connect(&m_capture, &AudioCapture::error, this, &MicrophoneTest::onError);
    connect(&m_capture, &AudioCapture::finished, this, &MicrophoneTest::onFinished);
}

MicrophoneTest::~MicrophoneTest() {
    if (!testing())
        return;
    disconnect(&m_capture, nullptr, this, nullptr);
    m_capture.stop();
}

QString MicrophoneTest::state() const {
    switch (m_state) {
    case State::Starting:
        return u"starting"_s;
    case State::Pausing:
    case State::Retrying:
        return u"retrying"_s;
    case State::Live:
        return u"live"_s;
    case State::Idle:
        break;
    }
    return u"idle"_s;
}

QString MicrophoneTest::notice() const {
    return shown(m_notice);
}

double MicrophoneTest::meterFraction() const {
    return meterFractionFor(m_level);
}

double MicrophoneTest::meterFractionFor(double level) {
    if (!std::isfinite(level) || level <= 0.0)
        return 0.0;
    return std::max(0.03, std::min(1.0, level));
}

void MicrophoneTest::start(const QString &device) {
    if (testing() || !m_accessAvailable || m_sessionLocked)
        return;
    // A capture still open finishes as it reopens, which would end the new test.
    m_capture.stop();
    m_device = device;
    m_level = 0;
    m_state = State::Starting;
    m_notice = startingNotice();
    m_noticeFailed = false;
    m_deadline.setRemainingTime(m_timings.audio.micTestPacket);
    m_tick.start();
    const QPointer<MicrophoneTest> self(this);
    m_capture.start(device);
    if (self)
        emit changed();
}

void MicrophoneTest::stop() {
    if (!testing())
        return;
    m_state = State::Idle;
    m_level = 0;
    m_tick.stop();
    m_capture.stop();
    emit changed();
}

void MicrophoneTest::toggle(const QString &device) {
    if (testing())
        stop();
    else
        start(device);
}

void MicrophoneTest::restartForSelection(const QString &device) {
    if (!testing())
        return;
    const QPointer<MicrophoneTest> self(this);
    stop();
    if (self && !(m_inputs && m_inputs->devices.isEmpty()))
        start(device);
}

void MicrophoneTest::setDevices(const QList<AudioInputDevice> &devices, const QString &systemDefault) {
    m_inputs = Inputs{devices, systemDefault};
    if (m_state != State::Live)
        return;
    m_notice = readyNotice();
    emit changed();
}

void MicrophoneTest::setAccessAvailable(bool available) {
    m_accessAvailable = available;
}

void MicrophoneTest::setSessionLocked(bool locked) {
    if (m_sessionLocked == locked)
        return;
    m_sessionLocked = locked;
    if (locked)
        stop();
}

void MicrophoneTest::checkDeadline() {
    if (!m_deadline.hasExpired())
        return;
    switch (m_state) {
    case State::Starting:
        m_state = State::Pausing;
        m_notice = retryNotice();
        m_deadline.setRemainingTime(m_timings.audio.micTestRetry);
        m_capture.stop();
        emit changed();
        return;
    case State::Pausing:
        m_state = State::Retrying;
        m_deadline.setRemainingTime(m_timings.audio.micTestPacket);
        m_capture.start(m_device);
        return;
    case State::Retrying:
        fail(noAudioNotice());
        return;
    case State::Live:
        fail(stoppedNotice());
        return;
    case State::Idle:
        return;
    }
}

void MicrophoneTest::fail(const Message &message) {
    m_notice = message;
    m_noticeFailed = true;
    stop();
}

Message MicrophoneTest::readyNotice() const {
    const auto chosen = [this](const AudioInputDevice &device) { return device.name == m_device; };
    if (m_device.isEmpty() || !m_inputs
        || std::any_of(m_inputs->devices.begin(), m_inputs->devices.end(), chosen))
        return {QT_TRANSLATE_NOOP("Kivi", "Microphone ready. Speak to test; nothing is sent or saved."), {}, {}};
    if (m_inputs->systemDefault.isEmpty())
        return {QT_TRANSLATE_NOOP("Kivi", "Testing the system default"), {}, {}};
    return {QT_TRANSLATE_NOOP("Kivi", "Testing the system default (%1)"), {m_inputs->systemDefault}, {}};
}

void MicrophoneTest::onChunk() {
    if (!listening())
        return;
    m_deadline.setRemainingTime(m_timings.audio.micTestPacket);
    if (m_state == State::Live)
        return;
    m_state = State::Live;
    m_notice = readyNotice();
    emit changed();
}

void MicrophoneTest::onLevel(double level) {
    if (m_state != State::Live)
        return;
    m_level = std::isfinite(level) ? std::clamp(level, 0.0, 1.0) : 0.0;
    emit changed();
}

void MicrophoneTest::onError(const QString &message) {
    if (!listening())
        return;
    if (!message.isEmpty())
        fail(Message::text(message));
    else
        fail(m_state == State::Live ? stoppedNotice() : startFailedNotice());
}

void MicrophoneTest::onFinished() {
    if (listening())
        fail(m_state == State::Live ? stoppedNotice() : startFailedNotice());
}

} // namespace kivi::ui
