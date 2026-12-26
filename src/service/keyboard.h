#pragma once

#include "core/ports.h"
#include "ipc/server.h"
#include "store/settings_store.h"

#include <QObject>

namespace kivi::service {

// The keys that work in any app: which chords the desktop is asked to bind, what
// it says it bound, and what a press of each does.
class Keyboard : public QObject {
    Q_OBJECT

public:
    Keyboard(DesktopPort &desktop, TakePort &take, const SettingsStore &settings, ipc::Server &server,
             QObject *parent = nullptr);

    void start(); // binds the keys and listens to them

signals:
    void pasteLastPressed();

private:
    void bind();
    void press(const HotkeyEvent &event);
    QJsonObject topic() const;

    DesktopPort &m_desktop;
    TakePort &m_take;
    const SettingsStore &m_settings;
    ipc::Server &m_server;
    QList<BoundShortcut> m_bound;
};

} // namespace kivi::service
