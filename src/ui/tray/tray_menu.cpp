#include "ui/tray/tray_menu.h"

#include <QCoreApplication>

namespace kivi::ui {

QString clipboardToggleLabel(bool on) {
    return on ? QCoreApplication::translate("Kivi", "system clipboard on")
              : QCoreApplication::translate("Kivi", "system clipboard off");
}

QList<MenuEntry> fallbackMenu(bool signedIn, bool clipboardOn) {
    // GNOME's AppIndicator extension can leave an item disabled when the same id
    // comes back enabled, so the disabled toggle has an id of its own.
    const int clipboardId = signedIn ? 5 : 8;
    return {
        {1, Command::Open, QCoreApplication::translate("Kivi", "open kivi"), true},
        {2, Command::History, QCoreApplication::translate("Kivi", "history"), true},
        {3, Command::Settings, QCoreApplication::translate("Kivi", "settings"), true},
        {4, std::nullopt, QString(), true},
        {clipboardId, Command::ToggleClipboard, clipboardToggleLabel(clipboardOn), signedIn},
        {6, std::nullopt, QString(), true},
        {7, Command::Quit, QCoreApplication::translate("Kivi", "quit kivi"), true},
    };
}

} // namespace kivi::ui
