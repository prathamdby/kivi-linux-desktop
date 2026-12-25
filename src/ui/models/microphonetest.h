#pragma once

#include "audio/audio.h"
#include "audio/devices.h"
#include "core/timings.h"
#include "core/types.h"

#include <QDeadlineTimer>
#include <QList>
#include <QObject>
#include <QString>
#include <QTimer>

#include <optional>

namespace kivi::ui {

// The microphone test. Capture and the waits come from outside. One state. No hand-fed clock.
class MicrophoneTest : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString state READ state NOTIFY changed)
    Q_PROPERTY(bool testing READ testing NOTIFY changed)
    Q_PROPERTY(QString notice READ notice NOTIFY changed)
    Q_PROPERTY(bool noticeFailed READ noticeFailed NOTIFY changed)
    Q_PROPERTY(bool meterVisible READ meterVisible NOTIFY changed)
    Q_PROPERTY(double level READ level NOTIFY changed)
    Q_PROPERTY(double meterFraction READ meterFraction NOTIFY changed)

public:
    // Pausing is the gap between the two attempts.
    enum class State { Idle, Starting, Pausing, Retrying, Live };

    explicit MicrophoneTest(AudioCapture &capture, Kivi::Timings timings, QObject *parent = nullptr);
    ~MicrophoneTest() override;

    QString state() const;
    bool testing() const { return m_state != State::Idle; }
    QString notice() const;
    bool noticeFailed() const { return m_noticeFailed; }
    bool meterVisible() const { return m_state == State::Live; }
    double level() const { return m_level; }
    double meterFraction() const;

    Q_INVOKABLE void start(const QString &device);
    Q_INVOKABLE void stop();
    Q_INVOKABLE void toggle(const QString &device);
    // A running test moves to the new choice. With no microphone left it only stops.
    Q_INVOKABLE void restartForSelection(const QString &device);
    // The connected microphones, so a test can say when the chosen one is missing.
    void setDevices(const QList<AudioInputDevice> &devices, const QString &systemDefault = {});
    void setAccessAvailable(bool available);
    void setSessionLocked(bool locked);

    static double meterFractionFor(double level);

signals:
    void changed();

private:
    struct Inputs {
        QList<AudioInputDevice> devices;
        QString systemDefault;
    };

    void checkDeadline();
    void fail(const Message &message);
    Message readyNotice() const;
    bool listening() const { return m_state != State::Idle && m_state != State::Pausing; }
    void onChunk();
    void onLevel(double level);
    void onError(const QString &message);
    void onFinished();

    AudioCapture &m_capture;
    Kivi::Timings m_timings;
    State m_state = State::Idle;
    Message m_notice;
    bool m_noticeFailed = false;
    double m_level = 0;
    bool m_accessAvailable = true;
    bool m_sessionLocked = false;
    QString m_device;
    std::optional<Inputs> m_inputs;
    QTimer m_tick;
    QDeadlineTimer m_deadline;
};

} // namespace kivi::ui
