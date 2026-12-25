#pragma once

#include <QList>
#include <QObject>
#include <QString>
#include <QTimer>

#include <functional>

// Settings > Microphone test meter state machine (I8). It talks only to the
// injected capture callbacks, never uploads or saves audio, and can run on an
// injected clock plus manual ticks (tests) or its own QTimer (the app).
namespace Kivi {

class MicTest : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool testing READ testing NOTIFY testingChanged)
    Q_PROPERTY(QString notice READ notice NOTIFY noticeChanged)
    Q_PROPERTY(bool noticeFailed READ noticeFailed NOTIFY noticeChanged)
    Q_PROPERTY(bool meterVisible READ meterVisible NOTIFY meterVisibleChanged)
    Q_PROPERTY(double level READ level NOTIFY levelChanged)
    Q_PROPERTY(double meterFraction READ meterFraction NOTIFY levelChanged)
    Q_PROPERTY(bool accessAvailable READ accessAvailable WRITE setAccessAvailable NOTIFY accessAvailableChanged)
    Q_PROPERTY(bool loaded READ loaded WRITE setLoaded NOTIFY loadedChanged)
    Q_PROPERTY(bool visible READ visible WRITE setVisible NOTIFY visibleChanged)
    Q_PROPERTY(bool sessionLocked READ sessionLocked WRITE setSessionLocked NOTIFY sessionLockedChanged)

public:
    struct Device {
        QString name;  // source name, as stored
        QString label; // shown to the user
        bool isDefault = false;
    };

    struct Source {
        std::function<void()> start;
        std::function<void()> stop;
        std::function<bool()> isLive;
        std::function<QString()> failure;
        std::function<QString()> activeDeviceId;
        std::function<double()> level;
        std::function<qint64()> lastFrameMs;
        std::function<QList<Device>()> devices;
    };

    using SourceFactory = std::function<Source()>;

    struct Options {
        int packetTimeoutMs = 8000;
        int retryDelayMs = 300;
        int pollIntervalMs = 80;
        bool selfTick = true;
        std::function<qint64()> nowMs;
    };

    explicit MicTest(SourceFactory makeSource, std::function<QString()> preferredDevice = {},
                     QObject *parent = nullptr);
    MicTest(SourceFactory makeSource, std::function<QString()> preferredDevice, Options options,
            QObject *parent = nullptr);

    bool testing() const { return m_state != State::Idle; }
    QString notice() const { return m_notice; }
    bool noticeFailed() const { return m_noticeFailed; }
    bool meterVisible() const { return m_meterVisible; }
    double level() const { return m_level; }
    double meterFraction() const { return meterFraction(m_level); }
    bool accessAvailable() const { return m_accessAvailable; }
    bool loaded() const { return m_loaded; }
    bool visible() const { return m_visible; }
    bool sessionLocked() const { return m_sessionLocked; }
    int packetTimeoutMs() const { return m_options.packetTimeoutMs; }
    int retryDelayMs() const { return m_options.retryDelayMs; }
    int pollIntervalMs() const { return m_options.pollIntervalMs; }

    static double meterFraction(double level);
    static QString readyNotice(const QString &preferredDevice, const QList<Device> &devices);

public slots:
    Q_INVOKABLE void start();
    Q_INVOKABLE void stop();
    Q_INVOKABLE void restartForSelection(bool allowRestart = true);
    Q_INVOKABLE void toggle();
    Q_INVOKABLE void tick();
    void setAccessAvailable(bool available);
    void setLoaded(bool loaded);
    void setVisible(bool visible);
    void setSessionLocked(bool locked);

signals:
    void testingChanged();
    void noticeChanged();
    void meterVisibleChanged();
    void levelChanged();
    void accessAvailableChanged();
    void loadedChanged();
    void visibleChanged();
    void sessionLockedChanged();

private:
    enum class State { Idle, Starting, Retrying, Live };

    void beginAttempt();
    void cleanupSource();
    void setState(State state);
    void setNotice(const QString &text, bool failed);
    void setMeterVisible(bool visible);
    void setLevel(double level);
    void finishWithNotice(const QString &text, bool failed);
    void becomeLive();
    QString currentFailure() const;
    QString currentActiveDeviceId() const;
    void updateTimer();
    qint64 now() const;

    SourceFactory m_makeSource;
    std::function<QString()> m_preferredDevice;
    Options m_options;
    QTimer m_timer;
    Source m_source;
    State m_state = State::Idle;
    int m_attempt = 0;
    qint64 m_attemptStartedAt = 0;
    qint64 m_retryAt = 0;
    qint64 m_lastPacket = 0;
    QString m_hearing;
    QString m_notice;
    bool m_noticeFailed = false;
    bool m_meterVisible = false;
    double m_level = 0.0;
    bool m_accessAvailable = true;
    bool m_loaded = true;
    bool m_visible = true;
    bool m_sessionLocked = false;
};

} // namespace Kivi
