#include "desktop/compositor/compositor.h"

#include "core/timings.h"
#include "desktop/session.h"
#include "desktop/window/sway_ipc.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalSocket>
#include <QProcess>
#include <QStandardPaths>
#include <QTimer>

namespace kivi::desktop {

namespace {

constexpr uint32_t kSwayWorkspace = 0x80000000u;
constexpr uint32_t kSwayOutput = 0x80000001u;

class EmptyCompositor : public Compositor {
public:
    QString focusedOutput() override { return {}; }
    int cornerRadius() override { return 0; }
};

class HyprlandCompositor : public Compositor {
public:
    explicit HyprlandCompositor(const QString &signature)
        : m_eventsPath(qEnvironmentVariable("XDG_RUNTIME_DIR") + QStringLiteral("/hypr/") + signature
                       + QStringLiteral("/.socket2.sock")),
          m_hyprctl(QStandardPaths::findExecutable(QStringLiteral("hyprctl"))) {
        m_roundingTimeout.setSingleShot(true);
        m_roundingTimeout.setInterval(Kivi::kTimings.ui.rounding);
        connect(&m_roundingTimeout, &QTimer::timeout, &m_rounding, &QProcess::kill);
        connect(&m_rounding, &QProcess::errorOccurred, this, [this] { m_roundingTimeout.stop(); });
        connect(&m_rounding, &QProcess::finished, this, [this](int code, QProcess::ExitStatus status) {
            m_roundingTimeout.stop();
            const auto value = QJsonDocument::fromJson(m_rounding.readAllStandardOutput()).object().value(QStringLiteral("int"));
            if (code == 0 && status == QProcess::NormalExit && value.isDouble() && value.toInt(-1) >= 0
                && value.toInt() != m_radius) {
                m_radius = value.toInt();
                emit cornerRadiusChanged();
            }
            if (m_roundingAgain) {
                m_roundingAgain = false;
                askRounding();
            }
        });

        m_monitorsTimeout.setSingleShot(true);
        m_monitorsTimeout.setInterval(Kivi::kTimings.desktop.monitors);
        connect(&m_monitorsTimeout, &QTimer::timeout, &m_monitors, &QProcess::kill);
        connect(&m_monitors, &QProcess::errorOccurred, this, [this] { m_monitorsTimeout.stop(); });
        connect(&m_monitors, &QProcess::finished, this, [this](int code, QProcess::ExitStatus status) {
            m_monitorsTimeout.stop();
            const int generation = m_monitorsGeneration;
            const bool again = m_monitorsAgain;
            m_monitorsAgain = false;
            if (code == 0 && status == QProcess::NormalExit && generation == m_outputGeneration)
                applyMonitors(m_monitors.readAllStandardOutput());
            if (again)
                askMonitors();
        });

        connect(&m_events, &QLocalSocket::readyRead, this, [this] {
            while (m_events.canReadLine()) {
                const QByteArray line = m_events.readLine().trimmed();
                if (line.startsWith("configreloaded>>")) {
                    askRounding();
                    askMonitors();
                } else if (line.startsWith("focusedmon>>") || line.startsWith("focusedmonv2>>")) {
                    onFocused(monitorFromEvent(line));
                }
            }
        });
        connect(&m_events, &QLocalSocket::connected, this, [this] {
            m_reconnect.stop();
            m_reconnect.setInterval(Kivi::kTimings.ui.themeReconnect);
            askRounding();
            askMonitors();
        });
        m_reconnect.setSingleShot(true);
        m_reconnect.setInterval(Kivi::kTimings.ui.themeReconnect);
        connect(&m_events, &QLocalSocket::disconnected, &m_reconnect, qOverload<>(&QTimer::start));
        connect(&m_events, &QLocalSocket::errorOccurred, &m_reconnect, qOverload<>(&QTimer::start));
        connect(&m_reconnect, &QTimer::timeout, this, [this] {
            m_reconnect.setInterval(qMin(m_reconnect.interval() * 2, Kivi::kTimings.ui.themeReconnectMax));
            m_events.abort();
            m_events.connectToServer(m_eventsPath, QIODevice::ReadOnly);
        });
        m_events.connectToServer(m_eventsPath, QIODevice::ReadOnly);
        askRounding();
        askMonitors();
    }

    ~HyprlandCompositor() override {
        m_events.disconnect();
        m_rounding.disconnect();
        m_monitors.disconnect();
        m_reconnect.stop();
        if (m_rounding.state() != QProcess::NotRunning) {
            m_rounding.kill();
            m_rounding.waitForFinished(Kivi::kTimings.ui.roundingProcessExit);
        }
        if (m_monitors.state() != QProcess::NotRunning) {
            m_monitors.kill();
            m_monitors.waitForFinished(Kivi::kTimings.desktop.monitors);
        }
    }

    QString focusedOutput() override { return m_output; }
    int cornerRadius() override { return m_radius; }

private:
    static QString monitorFromEvent(const QByteArray &line) {
        // focusedmon>>DP-1,1 is the monitor and the workspace. The screen name stops at the comma.
        const int mark = line.indexOf(">>");
        QByteArray payload = mark < 0 ? line : line.mid(mark + 2);
        const int comma = payload.indexOf(',');
        if (comma >= 0)
            payload.truncate(comma);
        return QString::fromUtf8(payload);
    }

    void askRounding() {
        if (m_hyprctl.isEmpty())
            return;
        if (m_rounding.state() != QProcess::NotRunning) {
            m_roundingAgain = true;
            return;
        }
        m_rounding.start(m_hyprctl, {QStringLiteral("-j"), QStringLiteral("getoption"), QStringLiteral("decoration:rounding")});
        m_roundingTimeout.start();
    }

    void askMonitors() {
        if (m_hyprctl.isEmpty())
            return;
        if (m_monitors.state() != QProcess::NotRunning) {
            m_monitorsAgain = true;
            return;
        }
        m_monitorsGeneration = m_outputGeneration;
        m_monitors.start(m_hyprctl, {QStringLiteral("monitors"), QStringLiteral("-j")});
        m_monitorsTimeout.start();
    }

    void applyMonitors(const QByteArray &json) {
        const QJsonDocument doc = QJsonDocument::fromJson(json);
        if (!doc.isArray())
            return;
        for (const QJsonValue &value : doc.array()) {
            const QJsonObject monitor = value.toObject();
            if (!monitor.value(QStringLiteral("focused")).toBool())
                continue;
            setOutput(monitor.value(QStringLiteral("name")).toString());
            return;
        }
        setOutput({});
    }

    void onFocused(const QString &name) {
        // A monitors reply that left before this event still names the previous screen.
        ++m_outputGeneration;
        setOutput(name);
    }

    void setOutput(const QString &name) {
        if (name == m_output)
            return;
        m_output = name;
        emit focusedOutputChanged();
    }

    QString m_eventsPath;
    QString m_hyprctl;
    QProcess m_rounding;
    QProcess m_monitors;
    QTimer m_roundingTimeout;
    QTimer m_monitorsTimeout;
    QLocalSocket m_events;
    QTimer m_reconnect;
    bool m_roundingAgain = false;
    bool m_monitorsAgain = false;
    int m_radius = 0;
    int m_outputGeneration = 0;
    int m_monitorsGeneration = 0;
    QString m_output;
};

class SwayCompositor : public Compositor {
public:
    explicit SwayCompositor(const QString &socket) : m_socketPath(socket) {
        connect(&m_socket, &QLocalSocket::connected, this, [this] {
            m_reconnect.stop();
            m_reconnect.setInterval(Kivi::kTimings.ui.themeReconnect);
            m_buffer.clear();
            m_outputsPending = false;
            m_outputsAgain = false;
            m_socket.write(sway::frame(sway::kSubscribe, QByteArrayLiteral("[\"workspace\",\"output\"]")));
            askOutputs();
        });
        connect(&m_socket, &QLocalSocket::readyRead, this, [this] {
            m_buffer += m_socket.readAll();
            while (auto message = sway::take(m_buffer))
                onMessage(message->first, message->second);
        });
        m_reconnect.setSingleShot(true);
        m_reconnect.setInterval(Kivi::kTimings.ui.themeReconnect);
        connect(&m_socket, &QLocalSocket::disconnected, &m_reconnect, qOverload<>(&QTimer::start));
        connect(&m_socket, &QLocalSocket::errorOccurred, &m_reconnect, qOverload<>(&QTimer::start));
        connect(&m_reconnect, &QTimer::timeout, this, [this] {
            m_reconnect.setInterval(qMin(m_reconnect.interval() * 2, Kivi::kTimings.ui.themeReconnectMax));
            m_socket.abort();
            m_socket.connectToServer(m_socketPath);
        });
        m_socket.connectToServer(m_socketPath);
    }

    ~SwayCompositor() override {
        m_socket.disconnect();
        m_reconnect.stop();
    }

    QString focusedOutput() override { return m_output; }
    int cornerRadius() override { return 0; }

private:
    void askOutputs() {
        if (m_socket.state() != QLocalSocket::ConnectedState)
            return;
        if (m_outputsPending) {
            m_outputsAgain = true;
            return;
        }
        m_outputsPending = true;
        m_outputsGeneration = m_outputGeneration;
        m_socket.write(sway::frame(sway::kGetOutputs));
    }

    void onMessage(uint32_t type, const QByteArray &payload) {
        if (type == sway::kGetOutputs) {
            m_outputsPending = false;
            const bool again = m_outputsAgain;
            m_outputsAgain = false;
            // A reply that left before a focus event still names the previous screen.
            if (m_outputsGeneration == m_outputGeneration)
                applyOutputs(payload);
            if (again)
                askOutputs();
        } else if (type == kSwayWorkspace) {
            const QJsonObject event = QJsonDocument::fromJson(payload).object();
            const QJsonObject current = event.value(QStringLiteral("current")).toObject();
            const QString name = current.value(QStringLiteral("output")).toString();
            if (name.isEmpty())
                return;
            const QString change = event.value(QStringLiteral("change")).toString();
            if (change != QLatin1String("focus") && !current.value(QStringLiteral("focused")).toBool())
                return;
            ++m_outputGeneration;
            setOutput(name);
        } else if (type == kSwayOutput) {
            askOutputs();
        }
    }

    void applyOutputs(const QByteArray &payload) {
        const QJsonDocument doc = QJsonDocument::fromJson(payload);
        if (!doc.isArray())
            return;
        for (const QJsonValue &value : doc.array()) {
            const QJsonObject output = value.toObject();
            if (!output.value(QStringLiteral("focused")).toBool())
                continue;
            setOutput(output.value(QStringLiteral("name")).toString());
            return;
        }
        setOutput({});
    }

    void setOutput(const QString &name) {
        if (name == m_output)
            return;
        m_output = name;
        emit focusedOutputChanged();
    }

    QString m_socketPath;
    QLocalSocket m_socket;
    QByteArray m_buffer;
    QTimer m_reconnect;
    int m_outputGeneration = 0;
    int m_outputsGeneration = 0;
    bool m_outputsPending = false;
    bool m_outputsAgain = false;
    QString m_output;
};

} // namespace

std::unique_ptr<Compositor> makeKdeCompositor();
std::unique_ptr<Compositor> makeX11Compositor();

std::unique_ptr<Compositor> makeCompositor() {
    const Session session = currentSession();
    if (!session.hyprland.isEmpty())
        return std::make_unique<HyprlandCompositor>(session.hyprland);
    if (!session.swaySocket.isEmpty())
        return std::make_unique<SwayCompositor>(session.swaySocket);
    if (session.kde())
        return makeKdeCompositor();
    if (session.x11 && !session.wayland)
        return makeX11Compositor();
    return std::make_unique<EmptyCompositor>();
}

} // namespace kivi::desktop
