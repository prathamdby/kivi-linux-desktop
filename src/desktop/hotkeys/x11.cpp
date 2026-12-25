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

// The modifier bits this server maps to these keysyms, wherever they sit.
uint16_t modifierMask(const xcb_get_modifier_mapping_reply_t *map, xcb_key_symbols_t *symbols,
                      std::initializer_list<xcb_keysym_t> keysyms) {
    uint16_t masks = 0;
    if (!map || !symbols)
        return masks;
    const int perModifier = map->keycodes_per_modifier;
    const xcb_keycode_t *codes = xcb_get_modifier_mapping_keycodes(map);
    for (xcb_keysym_t keysym : keysyms) {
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

QList<uint16_t> withLocks(uint16_t base, uint16_t locks) {
    QList<uint16_t> masks;
    for (uint16_t lock : combinations(locks))
        masks.append(uint16_t(base | lock));
    return masks;
}

enum class Grab { Ok, Missing, Conflict, Failed };

const char *whenDictateWorks(Grab edit) {
    if (edit == Grab::Ok)
        return QT_TRANSLATE_NOOP("Kivi", "Hold Right Alt to dictate. Hold Super+Alt+E for Hey Kivi. Bind Alt+Space to "
                                         "kivi --dictation toggle.");
    if (edit == Grab::Missing)
        return QT_TRANSLATE_NOOP("Kivi", "Hold Right Alt to dictate. This keyboard has no Super+Alt+E.");
    if (edit == Grab::Conflict)
        return QT_TRANSLATE_NOOP("Kivi", "Hold Right Alt to dictate. Super+Alt+E is already used by another program.");
    return QT_TRANSLATE_NOOP("Kivi", "Hold Right Alt to dictate. Kivi could not grab Super+Alt+E.");
}

// With both keys lost, the dictation key is the one to name.
const char *x11Line(Grab dictate, Grab edit) {
    const bool heyKivi = edit == Grab::Ok;
    switch (dictate) {
    case Grab::Ok:
        return whenDictateWorks(edit);
    case Grab::Missing:
        return heyKivi ? QT_TRANSLATE_NOOP("Kivi", "This keyboard has no Right Alt key. Hold Super+Alt+E for Hey Kivi.")
                       : QT_TRANSLATE_NOOP("Kivi", "This keyboard has no Right Alt key.");
    case Grab::Conflict:
        return heyKivi ? QT_TRANSLATE_NOOP("Kivi", "Right Alt is already used by another program. Hold Super+Alt+E "
                                                   "for Hey Kivi.")
                       : QT_TRANSLATE_NOOP("Kivi", "Right Alt is already used by another program.");
    case Grab::Failed:
        break;
    }
    return heyKivi ? QT_TRANSLATE_NOOP("Kivi", "Kivi could not grab Right Alt. Hold Super+Alt+E for Hey Kivi.")
                   : QT_TRANSLATE_NOOP("Kivi", "Kivi could not grab Right Alt.");
}

// One grabbed key: press, the auto-repeat that looks like a release, and the real release.
class GrabbedKey : public QObject {
    Q_OBJECT
public:
    GrabbedKey(HotkeyEvent::Action action, X11Connection &x) : m_x(x), m_action(action) {
        m_release.setSingleShot(true);
        connect(&m_release, &QTimer::timeout, this, [this] { finishRelease(); });
    }

    ~GrabbedKey() override { ungrab(); }

    bool grab(xcb_keycode_t code, const QList<uint16_t> &masks) {
        m_code = code;
        bool conflict = false;
        bool failed = false;
        for (uint16_t mask : masks) {
            xcb_generic_error_t *error = xcb_request_check(
                m_x.get(), xcb_grab_key_checked(m_x.get(), 0, m_x.root(), mask, m_code, XCB_GRAB_MODE_ASYNC,
                                                XCB_GRAB_MODE_ASYNC));
            if (!error)
                continue;
            conflict = conflict || error->error_code == XCB_ACCESS;
            failed = true;
            std::free(error);
        }
        if (!failed) {
            m_problem = Grab::Ok;
            m_grabbed = true;
            return true;
        }
        xcb_ungrab_key(m_x.get(), m_code, m_x.root(), XCB_MOD_MASK_ANY);
        m_x.flush();
        m_problem = conflict ? Grab::Conflict : Grab::Failed;
        return false;
    }

    void missing() { m_problem = Grab::Missing; }
    void ungrab() {
        m_release.stop();
        if (!m_grabbed)
            return;
        xcb_ungrab_key(m_x.get(), m_code, m_x.root(), XCB_MOD_MASK_ANY);
        m_grabbed = false;
    }

    void onPress() {
        m_release.stop();
        if (m_down)
            return;
        m_down = true;
        emit reported(HotkeyEvent{m_action, true});
    }

    void onRelease() {
        if (m_down)
            m_release.start(Kivi::kTimings.desktop.shortcutRepeatGap);
    }

    bool held() const { return m_down; }
    bool grabbed() const { return m_grabbed; }
    xcb_keycode_t code() const { return m_code; }
    Grab problem() const { return m_problem; }

signals:
    void reported(const HotkeyEvent &happened);

private:
    void finishRelease() {
        if (!m_down)
            return;
        m_down = false;
        emit reported(HotkeyEvent{m_action, false});
    }

    X11Connection &m_x;
    QTimer m_release;
    HotkeyEvent::Action m_action;
    Grab m_problem = Grab::Missing;
    xcb_keycode_t m_code = 0;
    bool m_grabbed = false;
    bool m_down = false;
};

class X11Hotkeys : public Hotkeys {
public:
    explicit X11Hotkeys(X11Connection &x)
        : m_x(x), m_dictate(HotkeyEvent::Dictate, x), m_edit(HotkeyEvent::Edit, x) {
        connect(&m_dictate, &GrabbedKey::reported, this,
                [this](const HotkeyEvent &event) { emit this->event(event); });
        connect(&m_edit, &GrabbedKey::reported, this, [this](const HotkeyEvent &event) { emit this->event(event); });
        grab();
    }

    ~X11Hotkeys() override {
        m_dictate.ungrab();
        m_edit.ungrab();
        m_x.flush();
    }

    bool held() const override { return m_dictate.held() || m_edit.held(); }
    DesktopStatus status() const override { return m_status; }

private:
    void grab() {
        xcb_key_symbols_t *symbols = xcb_key_symbols_alloc(m_x.get());
        const xcb_keycode_t alt = symbols ? keycodeFor(symbols, XK_Alt_R) : xcb_keycode_t(0);
        const xcb_keycode_t letter = symbols ? keycodeFor(symbols, XK_e) : xcb_keycode_t(0);
        xcb_get_modifier_mapping_reply_t *map =
            symbols ? xcb_get_modifier_mapping_reply(m_x.get(), xcb_get_modifier_mapping(m_x.get()), nullptr) : nullptr;
        const uint16_t locks = modifierMask(map, symbols, {XK_Caps_Lock, XK_Num_Lock});
        const uint16_t altMod = modifierMask(map, symbols, {XK_Alt_L});
        const uint16_t superLeft = modifierMask(map, symbols, {XK_Super_L});
        const uint16_t superRight = modifierMask(map, symbols, {XK_Super_R});
        std::free(map);
        xcb_key_symbols_free(symbols);

        if (!alt)
            m_dictate.missing();
        else
            m_dictate.grab(alt, combinations(locks));

        QList<uint16_t> editMasks;
        if (letter && altMod) {
            if (superLeft)
                editMasks += withLocks(uint16_t(altMod | superLeft), locks);
            if (superRight && superRight != superLeft)
                editMasks += withLocks(uint16_t(altMod | superRight), locks);
        }
        if (editMasks.isEmpty())
            m_edit.missing();
        else
            m_edit.grab(letter, editMasks);

        if (m_dictate.grabbed() || m_edit.grabbed()) {
            m_x.select(m_x.root(), XCB_EVENT_MASK_KEY_PRESS | XCB_EVENT_MASK_KEY_RELEASE);
            m_x.flush();
            QPointer<X11Hotkeys> self(this);
            m_x.listen([self](const xcb_generic_event_t *event) {
                if (self)
                    self->onEvent(event);
            });
        }
        const bool ok = m_dictate.problem() == Grab::Ok && m_edit.problem() == Grab::Ok;
        m_status = line(ok, x11Line(m_dictate.problem(), m_edit.problem()));
    }

    void onEvent(const xcb_generic_event_t *event) {
        const uint8_t type = event->response_type & 0x7f;
        if (type != XCB_KEY_PRESS && type != XCB_KEY_RELEASE)
            return;
        const auto *key = reinterpret_cast<const xcb_key_press_event_t *>(event);
        GrabbedKey *grabbed = nullptr;
        if (m_dictate.grabbed() && key->detail == m_dictate.code())
            grabbed = &m_dictate;
        else if (m_edit.grabbed() && key->detail == m_edit.code())
            grabbed = &m_edit;
        if (!grabbed)
            return;
        if (type == XCB_KEY_PRESS)
            grabbed->onPress();
        else
            grabbed->onRelease();
    }

    X11Connection &m_x;
    GrabbedKey m_dictate;
    GrabbedKey m_edit;
    DesktopStatus m_status;
};

} // namespace

std::unique_ptr<Hotkeys> makeX11Hotkeys(X11Connection &x11) {
    return std::make_unique<X11Hotkeys>(x11);
}

} // namespace kivi::desktop

#include "desktop/hotkeys/x11.moc"
