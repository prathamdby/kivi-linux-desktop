#include "desktop/x11/keys.h"

#include "core/timings.h"
#include "desktop/loop.h"

#include <cstdlib>
#include <vector>

#include <xcb/xcb_keysyms.h>
#include <xcb/xtest.h>

#include <X11/keysym.h>

namespace kivi::desktop {

namespace {

class XtestKeys : public KeySender {
public:
    explicit XtestKeys(X11Connection &x) : m_x(x) {}

    bool ready(Message *why) override {
        const xcb_query_extension_reply_t *xtest = xcb_get_extension_data(m_x.get(), &xcb_test_id);
        if (xtest && xtest->present)
            return true;
        if (why)
            why->source = QT_TRANSLATE_NOOP("Desktop", "This X server does not let apps send keys.");
        return false;
    }

    bool paste(const std::optional<FocusedWindow> &, bool terminal) override { return chord(XK_v, true, terminal); }
    bool copy(const FocusedWindow &, bool terminal) override { return chord(XK_c, true, terminal); }
    bool pressReturn(const FocusedWindow &) override { return chord(XK_Return, false, false); }

    std::optional<bool> modifiersHeld() override {
        xcb_query_pointer_reply_t *reply =
            xcb_query_pointer_reply(m_x.get(), xcb_query_pointer(m_x.get(), m_x.root()), nullptr);
        if (!reply)
            return std::nullopt;
        // Shift, Control, Alt and Super; lock keys do not matter.
        const bool held = reply->mask & (XCB_MOD_MASK_SHIFT | XCB_MOD_MASK_CONTROL | XCB_MOD_MASK_1 | XCB_MOD_MASK_4);
        std::free(reply);
        return held;
    }

    // Letting go of a key XTEST did not press clears it in the server, so the
    // chord that follows is not joined by it. As on Windows, a key no layout
    // uses is tapped before Alt or Super come up: alone they would open a menu.
    void releaseModifiers() override {
        xcb_get_modifier_mapping_reply_t *mapping =
            xcb_get_modifier_mapping_reply(m_x.get(), xcb_get_modifier_mapping(m_x.get()), nullptr);
        xcb_query_keymap_reply_t *down = xcb_query_keymap_reply(m_x.get(), xcb_query_keymap(m_x.get()), nullptr);
        if (mapping && down) {
            const xcb_keycode_t *codes = xcb_get_modifier_mapping_keycodes(mapping);
            const int perModifier = mapping->keycodes_per_modifier;
            std::vector<xcb_keycode_t> held;
            bool opensMenu = false;
            // Shift, Control, Alt and Super; lock keys stay as they are.
            for (const int modifier : {0, 2, 3, 6}) {
                for (int i = 0; i < perModifier; ++i) {
                    const xcb_keycode_t code = codes[modifier * perModifier + i];
                    if (!code || !(down->keys[code / 8] & (1 << (code % 8))))
                        continue;
                    held.push_back(code);
                    opensMenu = opensMenu || modifier == 3 || modifier == 6;
                }
            }
            if (opensMenu)
                tapUnused();
            for (const xcb_keycode_t code : held)
                send(XCB_KEY_RELEASE, code);
            m_x.sync();
        }
        std::free(mapping);
        std::free(down);
    }

private:
    xcb_keycode_t find(xcb_key_symbols_t *symbols, xcb_keysym_t keysym) {
        xcb_keycode_t found = 0;
        if (xcb_keycode_t *codes = xcb_key_symbols_get_keycode(symbols, keysym)) {
            for (xcb_keycode_t *code = codes; *code != XCB_NO_SYMBOL; ++code) {
                // The key has to type the symbol with no modifier held.
                if (xcb_key_symbols_get_keysym(symbols, *code, 0) == keysym) {
                    found = *code;
                    break;
                }
            }
            std::free(codes);
        }
        return found;
    }

    // A keycode no layout uses, borrowed for a symbol the layout lacks.
    xcb_keycode_t spare(xcb_key_symbols_t *symbols) {
        const xcb_setup_t *setup = xcb_get_setup(m_x.get());
        for (int code = setup->max_keycode; code >= setup->min_keycode; --code) {
            bool used = false;
            for (int column = 0; column < 4 && !used; ++column)
                used = xcb_key_symbols_get_keysym(symbols, xcb_keycode_t(code), column) != XCB_NO_SYMBOL;
            if (!used)
                return xcb_keycode_t(code);
        }
        return 0;
    }

    void tapUnused() {
        xcb_key_symbols_t *symbols = xcb_key_symbols_alloc(m_x.get());
        if (!symbols)
            return;
        if (const xcb_keycode_t code = spare(symbols)) {
            send(XCB_KEY_PRESS, code);
            send(XCB_KEY_RELEASE, code);
        }
        xcb_key_symbols_free(symbols);
    }

    void send(uint8_t type, xcb_keycode_t code) {
        xcb_test_fake_input(m_x.get(), type, code, XCB_CURRENT_TIME, XCB_WINDOW_NONE, 0, 0, 0);
    }

    bool chord(xcb_keysym_t keysym, bool control, bool shift) {
        xcb_key_symbols_t *symbols = xcb_key_symbols_alloc(m_x.get());
        if (!symbols)
            return false;
        xcb_keycode_t key = find(symbols, keysym);
        const bool remapped = !key;
        if (remapped && (key = spare(symbols))) {
            const xcb_keysym_t both[2] = {keysym, keysym};
            xcb_change_keyboard_mapping(m_x.get(), 1, key, 2, both);
            m_x.sync();
            serveFor(Kivi::kTimings.desktop.x11RemapSettle);
        }
        const xcb_keycode_t controlKey = find(symbols, XK_Control_L);
        const xcb_keycode_t shiftKey = find(symbols, XK_Shift_L);
        xcb_key_symbols_free(symbols);
        if (!key || (control && !controlKey) || (shift && !shiftKey))
            return false;

        if (control)
            send(XCB_KEY_PRESS, controlKey);
        if (shift)
            send(XCB_KEY_PRESS, shiftKey);
        send(XCB_KEY_PRESS, key);
        send(XCB_KEY_RELEASE, key);
        if (shift)
            send(XCB_KEY_RELEASE, shiftKey);
        if (control)
            send(XCB_KEY_RELEASE, controlKey);
        m_x.sync();
        if (remapped) {
            serveFor(Kivi::kTimings.desktop.x11RemapSettle);
            const xcb_keysym_t none[2] = {XCB_NO_SYMBOL, XCB_NO_SYMBOL};
            xcb_change_keyboard_mapping(m_x.get(), 1, key, 2, none);
            m_x.flush();
        }
        return !xcb_connection_has_error(m_x.get());
    }

    X11Connection &m_x;
};

} // namespace

std::unique_ptr<KeySender> makeXtestKeys(X11Connection &connection) {
    return std::make_unique<XtestKeys>(connection);
}

} // namespace kivi::desktop
