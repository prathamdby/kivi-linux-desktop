#pragma once

#include "fake_desktop.h"
#include "fake_desktop_port.h"
#include "fake_servers.h"
#include "files.h"

#include "account/account.h"
#include "audio/audio.h"
#include "ipc/client.h"
#include "service/service.h"
#include "take/controller.h"
#include "take/dictation_session.h"
#include "take/wire.h"

#include <QDateTime>
#include <QJsonArray>
#include <QPointer>
#include <QtTest>

#include <memory>

namespace support {

// The microphone a test speaks into; the take opens it once for each recording.
struct FakeMicrophone {
    void feed(const QByteArray &pcm) const {
        if (capture)
            emit capture->chunk(pcm);
    }

    QPointer<AudioCapture> capture;
    bool started = false;
    bool stopped = false;
};

class FakeAudioCapture : public AudioCapture {
public:
    explicit FakeAudioCapture(FakeMicrophone &microphone) : m_microphone(microphone) { microphone.capture = this; }
    void start(const QString &) override {
        m_microphone.started = true;
        m_microphone.stopped = false;
    }
    void stop() override { m_microphone.stopped = true; }

private:
    FakeMicrophone &m_microphone;
};

// The desktop a test sets up: its focused window and selection, what was
// delivered to it, and its clipboard.
class HarnessDesktop : public FakeDesktopPort {
public:
    void copy(const QString &text, std::function<void(bool)> done) override {
        copied.append(text);
        done(true);
    }
    void watchClipboard(bool on, QObject *context, std::function<void(QString, Message)> heard) override {
        watching = on;
        watcher = context;
        onCopied = std::move(heard);
    }
    void watchHotkeys(QObject *context, std::function<void(HotkeyEvent)> pressed) override {
        hotkeys = context;
        onHotkey = std::move(pressed);
    }

    QStringList copied;
    bool watching = false;
    QPointer<QObject> watcher;
    QPointer<QObject> hotkeys;
    std::function<void(QString, Message)> onCopied;
    std::function<void(HotkeyEvent)> onHotkey;
};

inline bool writeDemoSession(const QString &dataDir, const QString &orgId = QStringLiteral("org-1"),
                      const QString &workspaceId = QStringLiteral("workspace-1"),
                      int expiresInSecs = 3600) {
    if (!QDir().mkpath(dataDir))
        return false;
    const QString expires =
        QDateTime::currentDateTimeUtc().addSecs(expiresInSecs).toString(Qt::ISODateWithMs);
    QJsonObject session{
        {QStringLiteral("sessionToken"), QStringLiteral("session-token")},
        {QStringLiteral("orgJwt"), QStringLiteral("org-jwt")},
        {QStringLiteral("orgJwtExpires"), expires},
        {QStringLiteral("email"), QStringLiteral("demo@example.com")},
        {QStringLiteral("name"), QStringLiteral("Demo User")},
        {QStringLiteral("userId"), QStringLiteral("user-1")},
    };
    if (!orgId.isEmpty())
        session.insert(QStringLiteral("orgId"), orgId);
    if (!workspaceId.isEmpty())
        session.insert(QStringLiteral("workspaceId"), workspaceId);
    return write(dataDir + "/session.json", QJsonDocument(session).toJson(QJsonDocument::Compact));
}

// The service in a private profile, between a fake desktop and microphone, a fake
// dictation service, and FakeSarvam in front of every HTTP call.
class DaemonHarness {
public:
    DaemonHarness()
        : m_config("KIVI_CONFIG_DIR", (dir.path() + "/config").toUtf8()),
          m_data("KIVI_DATA_DIR", (dir.path() + "/data").toUtf8()),
          m_runtime("KIVI_RUNTIME_DIR", (dir.path() + "/run").toUtf8()),
          m_socket("KIVI_SOCKET_PATH", (dir.path() + "/run/control.sock").toUtf8()),
          m_secrets("KIVI_DISABLE_SECRET_SERVICE", "1"),
          m_path("PATH", (dir.path() + "/bin:" + qEnvironmentVariable("PATH")).toUtf8()) {}

    ~DaemonHarness() {
        client.reset();
        daemon.reset();
    }

    bool start() {
        if (!writeFakeDesktopTools(dir.path() + "/bin", dir.path()) || !sarvam.start(dir.path() + "/tls"))
            return false;
        return restart();
    }

    bool restart() {
        client.reset();
        daemon.reset();
        kivi::service::Config config;
        config.endpoints.dictation = service.wsUrl();
        config.makeDesktop = [this]() -> std::unique_ptr<DesktopPort> {
            if (makeDesktop)
                return makeDesktop();
            auto made = std::make_unique<HarnessDesktop>();
            m_desktop = made.get();
            return made;
        };
        config.makeAccount = [](const kivi::service::AccountParts &parts) {
            return std::make_unique<kivi::account::Account>(parts.endpoints, parts.timings, parts.history,
                                                            parts.recordings, parts.clipboard, parts.textRing,
                                                            parts.notices);
        };
        config.makeTake = [this](const kivi::service::TakeParts &parts) {
            const kivi::take::SessionFactory sessions = [this, &endpoints = parts.endpoints, &timings = parts.timings](
                                                            const kivi::take::SessionConfig &session) {
                return std::make_unique<kivi::take::DictationSession>(
                    session, endpoints, timings,
                    session.replay ? nullptr : std::make_unique<FakeAudioCapture>(capture));
            };
            return std::make_unique<kivi::take::Controller>(kivi::take::Services{
                parts.settings, parts.history, parts.recordings, parts.clipboard, parts.account, parts.desktop,
                parts.notices, parts.timings, sessions, parts.playCue, parts.setDictating});
        };
        daemon = std::make_unique<kivi::service::Service>(config);
        if (!daemon->listen())
            return false;
        client = std::make_unique<kivi::ipc::Client>();
        client->connectToService();
        return QTest::qWaitFor([this] { return client->connected(); }, 4000);
    }

    // Only once the service has started, and only without `makeDesktop`.
    HarnessDesktop &desktop() const { return *m_desktop; }

    // Sends a command as a window would; `response` gets "ok", "result" and "error".
    bool call(const QString &command, const QJsonObject &args = {}, QJsonObject *response = nullptr) {
        bool done = false;
        bool ok = false;
        QJsonObject reply;
        QObject context;
        client->request(command, args, &context, [&](bool accepted, const QJsonObject &result, const Message &error) {
            done = true;
            ok = accepted;
            reply = {{"ok", accepted}, {"result", result}, {"error", error.english()}};
        });
        if (!QTest::qWaitFor([&done] { return done; }, 4000))
            return false;
        if (response)
            *response = reply;
        return ok;
    }

    QJsonObject state() {
        QJsonObject response;
        call(QStringLiteral("status"), {}, &response);
        return response.value(QStringLiteral("result")).toObject();
    }

    QJsonArray history() {
        QJsonObject response;
        call(QStringLiteral("history_list"), {}, &response);
        return response.value(QStringLiteral("result")).toObject().value(QStringLiteral("items")).toArray();
    }

    bool quietSettings(bool retainAudio) {
        return call(QStringLiteral("settings_set"),
                    {{QStringLiteral("settings"),
                      QJsonObject{{QStringLiteral("autoPaste"), false},
                                  {QStringLiteral("sounds"), false},
                                  {QStringLiteral("incognito"), false},
                                  {QStringLiteral("clipboardHistory"), false},
                                  {QStringLiteral("retainFailedTakeAudio"), retainAudio},
                                  {QStringLiteral("audioWhenDictating"), QStringLiteral("keepPlaying")},
                                  {QStringLiteral("stylePreset"), QString()}}}});
    }

    bool dictate() {
        service.sawContext = false;
        if (!call(QStringLiteral("start"))
            || !QTest::qWaitFor([this] { return service.client && service.sawContext; }, 4000))
            return false;
        capture.feed(QByteArray(kivi::take::kFrameBytes, 'a'));
        return call(QStringLiteral("stop")) && QTest::qWaitFor([this] {
            const QJsonObject now = state();
            return now.value(QStringLiteral("phase")).toString() == QLatin1String("idle")
                   && !now.value(QStringLiteral("lastText")).toString().isEmpty();
        }, 4000);
    }

    QTemporaryDir dir;
    FakeSarvam sarvam;
    FakeDictationServer service{QStringLiteral("kivi-harness")};
    FakeMicrophone capture;
    std::unique_ptr<kivi::service::Service> daemon;
    std::unique_ptr<kivi::ipc::Client> client; // a window connected to it
    // Set before a start to put another desktop in front of the service.
    std::function<std::unique_ptr<DesktopPort>()> makeDesktop;

private:
    ScopedEnv m_config, m_data, m_runtime, m_socket, m_secrets, m_path;
    HarnessDesktop *m_desktop = nullptr;
};

} // namespace support
