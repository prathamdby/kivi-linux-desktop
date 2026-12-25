#pragma once

#include "desktop/portal/remote_desktop.h"

#include <QDBusObjectPath>
#include <QObject>
#include <QStringList>
#include <QTimer>
#include <QVariantMap>

#include <functional>

// The session handling is adapted from Hex; see NOTICE.
namespace kivi::desktop::portal {

// One RemoteDesktop keyboard session, started when first needed and closed when
// idle. It carries the clipboard too where that was asked for.
class Session : public QObject {
    Q_OBJECT

public:
    Session(bool wantClipboard, uint version, PortalTimings timings);
    ~Session() override;

    bool active() const { return !m_path.isEmpty(); }
    bool clipboardActive() const { return active() && m_clipboardEnabled; }
    bool refused() const { return m_refused; }
    QDBusObjectPath path() const { return QDBusObjectPath(m_path); }

    // Starts a session if there is none. This is where the desktop may ask the
    // person, and a refusal is not asked about again until askAgain().
    bool ensure();
    void askAgain() { m_refused = false; }
    void used() { m_idle.start(); }

    // What the clipboard backend hears of the session.
    std::function<bool()> holdsClipboard;
    std::function<void(const QStringList &mimes, bool ours)> onOwner;
    std::function<void(const QString &mime, uint serial)> onTransfer;
    std::function<void()> onClosed;

private slots:
    void closed();
    void ownerChanged(const QDBusObjectPath &session, const QVariantMap &options);
    void transfer(const QDBusObjectPath &session, const QString &mime, uint serial);

private:
    bool start();
    void close();
    void closeIfIdle();
    void forget();

    const bool m_wantClipboard;
    const uint m_version;
    const PortalTimings m_timings;
    QString m_path;
    QTimer m_idle;
    bool m_starting = false;
    bool m_refused = false;
    bool m_restorable = false;
    bool m_clipboardEnabled = false;
};

} // namespace kivi::desktop::portal
