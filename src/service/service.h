#pragma once

#include "audio/cues.h"
#include "audio/playback.h"
#include "core/endpoints.h"
#include "core/ports.h"
#include "core/timings.h"
#include "ipc/server.h"
#include "service/clipboard_sync.h"
#include "service/keyboard.h"
#include "store/clipboard.h"
#include "store/history.h"
#include "store/retainedaudio.h"
#include "store/settings_store.h"
#include "take/session.h"

#include <QObject>
#include <functional>
#include <memory>

namespace kivi::take::heykivi {
class Assistant;
}

namespace kivi::service {

// What account/ is built from.
struct AccountParts {
    const Kivi::Endpoints &endpoints;
    const Kivi::Timings &timings;
    SettingsStore &settings;
    HistoryStore &history;
    Kivi::RetainedAudioStore &recordings;
    Kivi::ClipboardHistory &clipboard;
    Notices &notices;
};

// What take/ is built from.
struct TakeParts {
    const SettingsStore &settings;
    HistoryStore &history;
    Kivi::RetainedAudioStore &recordings;
    Kivi::ClipboardHistory &clipboard;
    AccountPort &account;
    DesktopPort &desktop;
    Notices &notices;
    const Kivi::Endpoints &endpoints;
    const Kivi::Timings &timings;
    std::function<void(CuePlayer::Cue)> playCue;
    std::function<void(bool dictating)> setDictating; // lowers other audio
};

struct Config {
    Kivi::Endpoints endpoints;
    Kivi::Timings timings;
    std::function<std::unique_ptr<DesktopPort>()> makeDesktop;
    std::function<std::unique_ptr<AccountModule>(const AccountParts &)> makeAccount;
    std::function<std::unique_ptr<TakePort>(const TakeParts &)> makeTake;
    // Records what is said to Hey Kivi.
    std::function<take::SessionFactory(const Kivi::Endpoints &, const Kivi::Timings &)> makeSessions =
        take::dictationSessions;
};

// The background service: builds the modules, registers the commands that belong
// to none of them, and tells windows what changed.
class Service : public QObject, public Notices {
    Q_OBJECT

public:
    explicit Service(Config config, QObject *parent = nullptr);
    ~Service() override;

    // False when another service owns the socket.
    bool listen();

    void error(const Message &message) override;
    void clearError() override;

signals:
    void shutdownRequested();

private:
    void publishChanges();
    void registerTopics();
    void registerCommands();
    void registerTakeCommand(const QString &name, ipc::Access access, TakeCommand command);
    void registerHistoryCommands();
    void watchDesktop();

    QJsonObject stateJson() const;
    QJsonArray historyItems(int limit, const QString &query = {}) const;
    QJsonObject desktopJson() const;

    void applySettings(const QJsonObject &changes);
    void applyScope();

    const Config m_config;
    SettingsStore m_settings;
    std::unique_ptr<HistoryStore> m_history;
    std::unique_ptr<Kivi::RetainedAudioStore> m_recordings;
    std::unique_ptr<Kivi::ClipboardHistory> m_clipboard;
    CuePlayer m_cues;
    Kivi::PlaybackController m_playback;
    ipc::Server m_server;
    std::unique_ptr<DesktopPort> m_desktop;
    std::unique_ptr<AccountModule> m_account;
    std::unique_ptr<TakePort> m_take;
    std::unique_ptr<take::heykivi::Assistant> m_heyKivi;
    std::unique_ptr<ClipboardSync> m_clipboardSync;
    std::unique_ptr<Keyboard> m_keyboard;

    Message m_error;
    QList<DesktopStatus> m_desktopStatus;
};

} // namespace kivi::service
