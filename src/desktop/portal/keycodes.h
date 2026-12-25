#pragma once

#include <QByteArray>

#include <optional>

// Which key types a symbol, from the compositor's keymap.
namespace kivi::desktop::portal {

// The evdev code of the key that types `keysym` unshifted: in `layout` when one
// is named, else in every layout that has it. Nothing when no key does, the
// layouts put it on different keys, or the keymap is unreadable.
std::optional<int> keycodeFor(const QByteArray &keymap, uint32_t keysym, std::optional<uint32_t> layout = {});

// Whether layouts put `keysym` on different keys, so the active one decides.
bool layoutsDisagree(const QByteArray &keymap, uint32_t keysym);

} // namespace kivi::desktop::portal
