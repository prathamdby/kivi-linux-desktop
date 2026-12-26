#pragma once

#include "core/ports.h"
#include "ipc/server.h"
#include "store/clipboard.h"
#include "store/settings_store.h"

#include <QObject>

namespace kivi::service {

// Keeps the clipboard history in step with the settings and the account, and
// answers its commands. Every one of them needs a sign-in and replies with the history.
class ClipboardSync : public QObject {
    Q_OBJECT

public:
    ClipboardSync(Kivi::ClipboardHistory &history, const SettingsStore &settings, const AccountPort &account,
                  DesktopPort &desktop, ipc::Server &server);

    // The settings or the account changed.
    void sync();

private:
    void addCommand(const QString &name, ipc::Access access,
                    void (ClipboardSync::*run)(const QJsonObject &, const Reply &));
    void get(const QJsonObject &request, const Reply &reply);
    void record(const QJsonObject &request, const Reply &reply);
    void remove(const QJsonObject &request, const Reply &reply);
    void clear(const QJsonObject &request, const Reply &reply);
    void copy(const QJsonObject &request, const Reply &reply);
    void copied(const QString &text, const Message &failure);
    bool keeps() const; // whether a new copy goes into the history
    QJsonObject payload() const;

    Kivi::ClipboardHistory &m_history;
    const SettingsStore &m_settings;
    const AccountPort &m_account;
    DesktopPort &m_desktop;
    ipc::Server &m_server;
    Message m_failure; // why the desktop stopped watching
    bool m_watching = false;
};

} // namespace kivi::service
