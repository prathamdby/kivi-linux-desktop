#pragma once

#include "fake_desktop.h"
#include "fake_servers.h"
#include "files.h"

#include "audio/audio.h"
#include "ipc/control.h"
#include "service/daemon.h"
#include "take/dictation.h"
#include "take/protocol.h"

#include <QDateTime>
#include <QJsonArray>
#include <QtTest>

#include <memory>

namespace support {

class FakeAudioCapture : public AudioCapture {
public:
    using AudioCapture::AudioCapture;
    void start(const QString &) override {
        started = true;
        stopped = false;
    }
    void stop() override { stopped = true; }
    void feed(const QByteArray &pcm) { emit chunk(pcm); }
    bool started = false;
    bool stopped = false;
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

// A daemon in a private profile with fake desktop tools, a fake dictation
// service, and FakeSarvam in front of every HTTP call.
class DaemonHarness {
public:
    DaemonHarness()
        : m_config("KIVI_CONFIG_DIR", (dir.path() + "/config").toUtf8()),
          m_data("KIVI_DATA_DIR", (dir.path() + "/data").toUtf8()),
          m_runtime("KIVI_RUNTIME_DIR", (dir.path() + "/run").toUtf8()),
          m_socket("KIVI_SOCKET_PATH", (dir.path() + "/run/control.sock").toUtf8()),
          m_secrets("KIVI_DISABLE_SECRET_SERVICE", "1"),
          m_path("PATH", (dir.path() + "/bin:" + qEnvironmentVariable("PATH")).toUtf8()) {}

    ~DaemonHarness() { daemon.reset(); }

    bool start() {
        if (!writeFakeDesktopTools(dir.path() + "/bin", dir.path()) || !sarvam.start(dir.path() + "/tls"))
            return false;
        return restart();
    }

    bool restart() {
        daemon.reset();
        daemon = std::make_unique<KiviDaemon>();
        daemon->setDictationSessionFactory([this](const DictationConfig &config, QObject *parent) {
            DictationConfig copy = config;
            copy.wsUrl = service.wsUrl();
            return new DictationSession(copy, &capture, parent);
        });
        return daemon->listen();
    }

    bool call(const QString &command, const QJsonObject &args = {}, QJsonObject *response = nullptr) {
        bool ok = false;
        const QJsonObject reply = KiviControl::requestSync(command, args, &ok, 4000);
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
        capture.feed(QByteArray(Kivi::kFrameBytes, 'a'));
        return call(QStringLiteral("stop")) && QTest::qWaitFor([this] {
            const QJsonObject now = state();
            return now.value(QStringLiteral("phase")).toString() == QLatin1String("idle")
                   && !now.value(QStringLiteral("lastText")).toString().isEmpty();
        }, 4000);
    }

    QTemporaryDir dir;
    FakeSarvam sarvam;
    FakeDictationServer service{QStringLiteral("kivi-harness")};
    FakeAudioCapture capture;
    std::unique_ptr<KiviDaemon> daemon;

private:
    ScopedEnv m_config, m_data, m_runtime, m_socket, m_secrets, m_path;
};

} // namespace support
