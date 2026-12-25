#include "desktop/portal/keycodes.h"

#include <QList>

#include <xkbcommon/xkbcommon.h>

#include <memory>

namespace kivi::desktop::portal {

namespace {

// XKB counts keys from 8, evdev and the portal from 0.
constexpr int kEvdevOffset = 8;

// For each layout, the first key that types `keysym` there, if one does.
QList<std::optional<int>> keysPerLayout(const QByteArray &text, uint32_t keysym) {
    if (text.isEmpty())
        return {};
    const std::unique_ptr<xkb_context, decltype(&xkb_context_unref)> context(
        xkb_context_new(XKB_CONTEXT_NO_FLAGS), &xkb_context_unref);
    if (!context)
        return {};
    const std::unique_ptr<xkb_keymap, decltype(&xkb_keymap_unref)> keymap(
        xkb_keymap_new_from_string(context.get(), text.constData(), XKB_KEYMAP_FORMAT_TEXT_V1,
                                   XKB_KEYMAP_COMPILE_NO_FLAGS),
        &xkb_keymap_unref);
    if (!keymap)
        return {};
    QList<std::optional<int>> keys(xkb_keymap_num_layouts(keymap.get()));
    for (qsizetype layout = 0; layout < keys.size(); ++layout) {
        for (xkb_keycode_t key = xkb_keymap_min_keycode(keymap.get()); key <= xkb_keymap_max_keycode(keymap.get());
             ++key) {
            const xkb_keysym_t *symbols = nullptr;
            const int count = xkb_keymap_key_get_syms_by_level(keymap.get(), key, xkb_layout_index_t(layout), 0,
                                                               &symbols);
            if (count == 1 && symbols[0] == keysym && key >= kEvdevOffset) {
                keys[layout] = int(key) - kEvdevOffset;
                break;
            }
        }
    }
    return keys;
}

} // namespace

std::optional<int> keycodeFor(const QByteArray &keymap, uint32_t keysym, std::optional<uint32_t> layout) {
    const QList<std::optional<int>> keys = keysPerLayout(keymap, keysym);
    if (layout)
        return qsizetype(*layout) < keys.size() ? keys.at(*layout) : std::nullopt;
    std::optional<int> agreed;
    for (const std::optional<int> &key : keys) {
        if (!key)
            continue;
        if (agreed && agreed != key)
            return std::nullopt;
        agreed = key;
    }
    return agreed;
}

bool layoutsDisagree(const QByteArray &keymap, uint32_t keysym) {
    const QList<std::optional<int>> keys = keysPerLayout(keymap, keysym);
    std::optional<int> first;
    for (const std::optional<int> &key : keys) {
        if (!key)
            continue;
        if (first && first != key)
            return true;
        first = key;
    }
    return false;
}

} // namespace kivi::desktop::portal
