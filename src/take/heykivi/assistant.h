#pragma once

#include "audio/cues.h"
#include "core/ports.h"
#include "core/timings.h"
#include "take/heykivi/controller.h"
#include "take/heykivi/dictation_watch.h"
#include "take/session.h"

#include <QObject>

#include <functional>
#include <memory>
#include <optional>

class SettingsStore;

namespace kivi::take::heykivi {

class Listen;

struct AssistantServices {
    DesktopPort &desktop;
    AccountPort &account;
    TakePort &take;
    const SettingsStore &settings;
    Notices &notices;
    const Kivi::Timings &timings;
    SessionFactory makeSession;
    std::function<void(CuePlayer::Cue)> playCue;
    std::function<void(bool dictating)> setDictating; // lowers other audio
};

// Hey Kivi inside the background service. It shares the one microphone with the take, records what the
// person says to it, and answers the commands its box sends.
class Assistant : public QObject {
    Q_OBJECT

public:
    Assistant(AssistantServices services, const QString &conversationPath, QObject *parent = nullptr);
    ~Assistant() override;

    void press(bool down, qint64 at = Controller::keyTime()); // the Hey Kivi key, and when it moved
    // True when the take must not run this, because Hey Kivi has answered it.
    bool takesOver(TakeCommand command);
    void accountChanged(); // AccountPort::scope() may not be what it was
    void registerCommands(Commands &commands);

private:
    bool takeIsFree(); // says why when it is not
    void readSettings();
    void startListening();
    void finishListening();
    void stopListening();
    QJsonObject payload() const;

    const AssistantServices m_services;
    Controller m_controller;
    DictationWatch m_dictation;
    std::unique_ptr<Listen> m_listen;
    std::optional<AccountScope> m_owner;
};

} // namespace kivi::take::heykivi
