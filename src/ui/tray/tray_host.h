#pragma once

#include "ui/tray/tray_menu.h"

#include <QObject>
#include <QPoint>

#include <functional>
#include <memory>

namespace Kivi::Tray {

// What puts the icon on a desktop. DbusTrayBackend is the Linux one.
class TrayBackend {
public:
    virtual ~TrayBackend() = default;
    virtual void start() = 0;
    virtual void stop() = 0;
    virtual void setMenu(const QList<MenuEntry> &entries) = 0;

    std::function<void(bool available)> availabilityChanged;
    std::function<void(const QPoint &pointer)> activated;
    std::function<void(Command command)> commandChosen;
};

// The tray icon. A desktop without a tray leaves trayAvailable false and shows
// nothing; that is not an error.
class TrayHost : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool trayAvailable READ trayAvailable NOTIFY trayAvailableChanged)
    Q_PROPERTY(QString settingsNote READ settingsNote NOTIFY trayAvailableChanged)

public:
    explicit TrayHost(std::unique_ptr<TrayBackend> backend, QObject *parent = nullptr);
    ~TrayHost() override;

    void start();
    void stop();

    bool trayAvailable() const { return m_available; }
    // The line Settings shows where there is no tray, empty where there is one.
    QString settingsNote() const;

    void setSignedIn(bool signedIn);
    void setClipboardOn(bool clipboardOn);

signals:
    void trayAvailableChanged();
    // A left or right click on the icon; `pointer` is (0, 0) when the desktop
    // gives no position.
    void activated(const QPoint &pointer);
    void commandRequested(Kivi::Tray::Command command);

private:
    void setAvailable(bool available);
    void updateMenu();

    std::unique_ptr<TrayBackend> m_backend;
    bool m_started = false;
    bool m_available = false;
    bool m_signedIn = false;
    bool m_clipboardOn = false;
};

} // namespace Kivi::Tray
