#include "ui/tray/tray_menu.h"

namespace Kivi::Tray {

QString clipboardToggleLabel(bool on) {
    return on ? QStringLiteral("system clipboard on") : QStringLiteral("system clipboard off");
}

QList<MenuEntry> fallbackMenu(bool signedIn, bool clipboardOn) {
    // GNOME's AppIndicator extension can leave an item disabled when the same id
    // comes back enabled, so the disabled toggle has an id of its own.
    const int clipboardId = signedIn ? 5 : 8;
    return {
        {1, Command::Open, QStringLiteral("open kivi"), true},
        {2, Command::History, QStringLiteral("history"), true},
        {3, Command::Settings, QStringLiteral("settings"), true},
        {4, std::nullopt, QString(), true},
        {clipboardId, Command::ToggleClipboard, clipboardToggleLabel(clipboardOn), signedIn},
        {6, std::nullopt, QString(), true},
        {7, Command::Quit, QStringLiteral("quit kivi"), true},
    };
}

} // namespace Kivi::Tray
