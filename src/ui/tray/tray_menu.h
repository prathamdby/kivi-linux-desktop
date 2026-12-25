#pragma once

#include <QList>
#include <QString>

#include <optional>

namespace Kivi::Tray {

enum class Command { Open, History, Settings, ToggleClipboard, Quit };

// One row of the fallback menu, for tray hosts that show a menu instead of
// activating the icon. A row without a command is a separator.
struct MenuEntry {
    int id = 0;
    std::optional<Command> command;
    QString label;
    bool enabled = true;

    bool operator==(const MenuEntry &other) const {
        return id == other.id && command == other.command && label == other.label && enabled == other.enabled;
    }
};

QString clipboardToggleLabel(bool on);
QList<MenuEntry> fallbackMenu(bool signedIn, bool clipboardOn);

} // namespace Kivi::Tray
