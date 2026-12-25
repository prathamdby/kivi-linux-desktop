#include "ui/tray/tray_host.h"

#include <QCoreApplication>

namespace kivi::ui {

TrayHost::TrayHost(std::unique_ptr<TrayBackend> backend, QObject *parent)
    : QObject(parent), m_backend(std::move(backend)) {
    m_backend->availabilityChanged = [this](bool available) { setAvailable(available); };
    m_backend->activated = [this](const QPoint &pointer) { emit activated(pointer); };
    m_backend->commandChosen = [this](Command command) { emit commandRequested(command); };
}

TrayHost::~TrayHost() {
    // The backend reports its last state while it stops; nobody should hear it.
    m_backend->availabilityChanged = nullptr;
    m_backend->activated = nullptr;
    m_backend->commandChosen = nullptr;
    if (m_started)
        m_backend->stop();
}

void TrayHost::start() {
    if (m_started)
        return;
    m_started = true;
    updateMenu();
    m_backend->start();
}

void TrayHost::stop() {
    if (!m_started)
        return;
    m_started = false;
    m_backend->stop();
    setAvailable(false);
}

QString TrayHost::settingsNote() const {
    return m_available ? QString() : QCoreApplication::translate("Kivi", "Tray unavailable on this desktop");
}

void TrayHost::setSignedIn(bool signedIn) {
    if (m_signedIn == signedIn)
        return;
    m_signedIn = signedIn;
    updateMenu();
}

void TrayHost::setClipboardOn(bool clipboardOn) {
    if (m_clipboardOn == clipboardOn)
        return;
    m_clipboardOn = clipboardOn;
    updateMenu();
}

void TrayHost::setAvailable(bool available) {
    if (m_available == available)
        return;
    m_available = available;
    emit trayAvailableChanged();
}

void TrayHost::updateMenu() {
    m_backend->setMenu(fallbackMenu(m_signedIn, m_clipboardOn));
}

} // namespace kivi::ui
