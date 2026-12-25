#include "desktop/portal/keycodes.h"

#include <xkbcommon/xkbcommon.h>

namespace kivi::desktop::portal {

namespace {

// XKB counts keys from 8, evdev and the portal from 0.
constexpr int kEvdevOffset = 8;

} // namespace

std::optional<int> keycodeFor(const QByteArray &text, uint32_t keysym) {
    if (text.isEmpty())
        return std::nullopt;
    const std::unique_ptr<xkb_context, decltype(&xkb_context_unref)> context(
        xkb_context_new(XKB_CONTEXT_NO_FLAGS), &xkb_context_unref);
    if (!context)
        return std::nullopt;
    const std::unique_ptr<xkb_keymap, decltype(&xkb_keymap_unref)> keymap(
        xkb_keymap_new_from_string(context.get(), text.constData(), XKB_KEYMAP_FORMAT_TEXT_V1,
                                   XKB_KEYMAP_COMPILE_NO_FLAGS),
        &xkb_keymap_unref);
    if (!keymap)
        return std::nullopt;
    const xkb_layout_index_t layouts = xkb_keymap_num_layouts(keymap.get());
    for (xkb_layout_index_t layout = 0; layout < layouts; ++layout) {
        for (xkb_keycode_t key = xkb_keymap_min_keycode(keymap.get()); key <= xkb_keymap_max_keycode(keymap.get());
             ++key) {
            const xkb_keysym_t *symbols = nullptr;
            const int count = xkb_keymap_key_get_syms_by_level(keymap.get(), key, layout, 0, &symbols);
            if (count == 1 && symbols[0] == keysym && key >= kEvdevOffset)
                return int(key) - kEvdevOffset;
        }
    }
    return std::nullopt;
}

} // namespace kivi::desktop::portal
