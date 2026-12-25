#pragma once

#include <QByteArray>

#include <optional>

// Which key types a letter, from the compositor's keymap.
namespace kivi::desktop::portal {

// The evdev code of the key that types `keysym` unshifted, from the first
// layout that has it. Nothing when no layout does, or the keymap is unreadable.
std::optional<int> keycodeFor(const QByteArray &keymap, uint32_t keysym);

} // namespace kivi::desktop::portal
