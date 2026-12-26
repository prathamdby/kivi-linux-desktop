#include "desktop/hotkeys/hotkeys.h"
#include "desktop/hotkeys/status.h"

#include "core/timings.h"
#include "desktop/x11/connection.h"

#include <QPointer>
#include <QTimer>

#include <cstdlib>

#include <xcb/xcb_keysyms.h>

#include <X11/keysym.h>

using namespace Qt::StringLiterals;

namespace kivi::desktop {

namespace {

xcb_keycode_t keycodeFor(xcb_key_symbols_t *symbols, xcb_keysym_t keysym) {
    xcb_keycode_t found = 0;
    if (xcb_keycode_t *codes = xcb_key_symbols_get_keycode(symbols, keysym)) {
        for (xcb_keycode_t *code = codes; *code != XCB_NO_SYMBOL; ++code) {
            if (xcb_key_symbols_get_keysym(symbols, *code, 0) == keysym) {
                found = *code;
                break;
            }
        }
        if (!found)
            found = codes[0];
        std::free(codes);
    }
    return found;
}

// CapsLock and NumLock, wherever this server maps them, plus every combination.
uint16_t lockMasks(X11Connection &x, xcb_key_symbols_t *symbols) {
    xcb_get_modifier_mapping_reply_t *map =
        xcb_get_modifier_mapping_reply(x.get(), xcb_get_modifier_mapping(x.get()), nullptr);
    uint16_t masks = 0;
    if (!map)
        return masks;
    const int perModifier = map->keycodes_per_modifier;
    const xcb_keycode_t *codes = xcb_get_modifier_mapping_keycodes(map);
    for (xcb_keysym_t keysym : {xcb_keysym_t(XK_Caps_Lock), xcb_keysym_t(XK_Num_Lock)}) {
        xcb_keycode_t *keycodes = xcb_key_symbols_get_keycode(symbols, keysym);
        if (!keycodes)
            continue;
        for (int modifier = 0; modifier < 8; ++modifier) {
            for (int index = 0; index < perModifier; ++index) {
                const xcb_keycode_t code = codes[modifier * perModifier + index];
                if (!code)
                    continue;
                for (xcb_keycode_t *key = keycodes; *key != XCB_NO_SYMBOL; ++key) {
                    if (*key == code)
                        masks = uint16_t(masks | (1u << modifier));
                }
            }
        }
        std::free(keycodes);
    }
    std::free(map);
    return masks;
}

QList<uint16_t> combinations(uint16_t masks) {
    QList<uint16_t> all{0};
    for (int bit = 0; bit < 16; ++bit) {
        if (!(masks & (1u << bit)))
            continue;
        const int count = all.size();
        for (int i = 0; i < count; ++i)
            all.append(uint16_t(all.at(i) | (1u << bit)));
    }
    return all;
}

class X11Hotkeys : public Hotkeys {
public:
    explicit X11Hotkeys(X11Connection &x) : m_x(x) {
        m_release.setSingleShot(true);
        connect(&m_release, &QTimer::timeout, this, [this] { finishRelease(); });
        grab();
    }

    ~X11Hotkeys() override {
        m_release.stop();
        if (m_grabbed) {
            xcb_ungrab_key(m_x.get(), m_code, m_x.root(), XCB_MOD_MASK_ANY);
            m_x.flush();
        }
    }

    bool held() const override { return m_down; }
    DesktopStatus status() const override { return m_status; }

private:
    void grab() {
        xcb_key_symbols_t *symbols = xcb_key_symbols_alloc(m_x.get());
        m_code = symbols ? keycodeFor(symbols, XK_Alt_R) : xcb_keycode_t(0);
        const uint16_t locks = symbols ? lockMasks(m_x, symbols) : 0;
        xcb_key_symbols_free(symbols);
        if (!m_code) {
            m_status = line(false, QT_TRANSLATE_NOOP("Kivi", "This keyboard has no Right Alt key."));
            return;
        }

        if (!grabEach(locks))
            return;
        m_grabbed = true;
        m_x.select(m_x.root(), XCB_EVENT_MASK_KEY_PRESS | XCB_EVENT_MASK_KEY_RELEASE);
        m_x.flush();
        QPointer<X11Hotkeys> self(this);
        m_x.listen([self](const xcb_generic_event_t *event) {
            if (self)
                self->onEvent(event);
        });
        m_status = line(true, QT_TRANSLATE_NOOP("Kivi",
                                                "Hold Right Alt to dictate. Bind Alt+Space to kivi --dictation toggle "
                                                "and Super+Alt+E to kivi --edit toggle."));
    }

    bool grabEach(uint16_t locks) {
        bool conflict = false;
        bool failed = false;
        for (uint16_t mask : combinations(locks)) {
            xcb_generic_error_t *error = xcb_request_check(
                m_x.get(), xcb_grab_key_checked(m_x.get(), 0, m_x.root(), mask, m_code, XCB_GRAB_MODE_ASYNC,
                                                XCB_GRAB_MODE_ASYNC));
            if (!error)
                continue;
            conflict = conflict || error->error_code == XCB_ACCESS;
            failed = true;
            std::free(error);
        }
        if (!failed)
            return true;
        xcb_ungrab_key(m_x.get(), m_code, m_x.root(), XCB_MOD_MASK_ANY);
        m_x.flush();
        m_status = line(false, conflict ? QT_TRANSLATE_NOOP("Kivi", "Right Alt is already used by another program.")
                                         : QT_TRANSLATE_NOOP("Kivi", "Kivi could not grab Right Alt."));
        return false;
    }

    void onEvent(const xcb_generic_event_t *event) {
        const uint8_t type = event->response_type & 0x7f;
        if (type != XCB_KEY_PRESS && type != XCB_KEY_RELEASE)
            return;
        const auto *key = reinterpret_cast<const xcb_key_press_event_t *>(event);
        if (key->detail != m_code)
            return;
        if (type == XCB_KEY_PRESS) {
            // The release of an auto-repeat is still pending; this press cancels it.
            m_release.stop();
            if (m_down)
                return;
            m_down = true;
            emit this->event(HotkeyEvent{HotkeyEvent::Dictate, true});
            return;
        }
        if (m_down)
            m_release.start(Kivi::kTimings.desktop.shortcutRepeatGap);
    }

    void finishRelease() {
        if (!m_down)
            return;
        m_down = false;
        emit event(HotkeyEvent{HotkeyEvent::Dictate, false});
    }

    X11Connection &m_x;
    QTimer m_release;
    DesktopStatus m_status;
    xcb_keycode_t m_code = 0;
    bool m_grabbed = false;
    bool m_down = false;
};

} // namespace

std::unique_ptr<Hotkeys> makeX11Hotkeys(X11Connection &x11) {
    return std::make_unique<X11Hotkeys>(x11);
}

} // namespace kivi::desktop
