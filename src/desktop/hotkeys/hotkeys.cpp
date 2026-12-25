#include "desktop/hotkeys/hotkeys.h"

#include "core/timings.h"
#include "desktop/portal/request.h"
#include "desktop/session.h"
#include "desktop/x11/connection.h"

#include <QCoreApplication>
#include <QPointer>
#include <QTimer>

#include <cstdlib>

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusObjectPath>
#include <QDBusVariant>

#include <xcb/xcb_keysyms.h>

#include <X11/keysym.h>

using namespace Qt::StringLiterals;

namespace kivi::desktop {

struct ShortcutSpec {
    QString id;
    QVariantMap fields;
};

QDBusArgument &operator<<(QDBusArgument &argument, const ShortcutSpec &shortcut) {
    argument.beginStructure();
    argument << shortcut.id << shortcut.fields;
    argument.endStructure();
    return argument;
}

const QDBusArgument &operator>>(const QDBusArgument &argument, ShortcutSpec &shortcut) {
    argument.beginStructure();
    argument >> shortcut.id >> shortcut.fields;
    argument.endStructure();
    return argument;
}

namespace {

const QString kInterface = u"org.freedesktop.portal.GlobalShortcuts"_s;
const QString kShortcutId = u"dictation"_s;
const QString kTrigger = u"CTRL+ALT+space"_s;

Message note(const char *source, const QStringList &args = {}) {
    Message message;
    message.source = source;
    message.args = args;
    return message;
}

DesktopStatus line(bool ok, const char *detail, const QStringList &bindings = {}, const QStringList &args = {}) {
    DesktopStatus status;
    status.job = u"Shortcuts"_s;
    status.ok = ok;
    status.detail = note(detail, args);
    status.bindings = bindings;
    return status;
}

QStringList swayLines() {
    return {u"bindsym --no-repeat Alt+space exec kivi --dictation toggle"_s,
            u"bindsym --no-repeat Alt_R exec kivi --dictation start"_s,
            u"bindsym --release Alt_R exec kivi --dictation stop"_s,
            u"bindsym --no-repeat Super+Alt+e exec kivi --edit toggle"_s};
}

QStringList hyprlandLines() {
    return {u"bind = ALT, space, exec, kivi --dictation toggle"_s,
            u"bind = , Alt_R, exec, kivi --dictation start"_s,
            u"bindr = , Alt_R, exec, kivi --dictation stop"_s,
            u"bind = SUPER ALT, E, exec, kivi --edit toggle"_s};
}

// A compositor config cannot express a toggle, and HotkeyEvent cannot either,
// so those two keys stay as commands the compositor runs.
class BindingHotkeys : public Hotkeys {
public:
    explicit BindingHotkeys(const Session &session) {
        if (!session.hyprland.isEmpty() || session.desktop.contains(u"hyprland"_s)) {
            m_status = line(false, QT_TRANSLATE_NOOP("Kivi", "Paste these lines into the Hyprland config."),
                            hyprlandLines());
        } else if (!session.swaySocket.isEmpty() || session.desktop.contains(u"sway"_s)) {
            m_status = line(false, QT_TRANSLATE_NOOP("Kivi", "Paste these lines into the sway config."), swayLines());
        } else {
            m_status = line(false, QT_TRANSLATE_NOOP(
                                       "Kivi", "Kivi can't grab keys on this desktop. Bind Alt+Space to kivi "
                                               "--dictation toggle, Right Alt's press to kivi --dictation start and "
                                               "its release to kivi --dictation stop, and Super+Alt+E to kivi --edit "
                                               "toggle."));
        }
    }

    bool held() const override { return false; }
    DesktopStatus status() const override { return m_status; }

private:
    DesktopStatus m_status;
};

QString pathOf(const QVariant &value) {
    if (value.userType() == qMetaTypeId<QDBusObjectPath>())
        return value.value<QDBusObjectPath>().path();
    if (value.userType() == qMetaTypeId<QDBusVariant>())
        return pathOf(value.value<QDBusVariant>().variant());
    return value.toString();
}

QString triggerOf(const QVariantMap &results) {
    QVariant value = results.value(u"shortcuts"_s);
    if (value.userType() == qMetaTypeId<QDBusVariant>())
        value = value.value<QDBusVariant>().variant();
    if (value.userType() != qMetaTypeId<QDBusArgument>())
        return {};
    QDBusArgument argument = value.value<QDBusArgument>();
    if (argument.currentType() != QDBusArgument::ArrayType)
        return {};
    QString trigger;
    argument.beginArray();
    while (!argument.atEnd()) {
        ShortcutSpec shortcut;
        argument >> shortcut;
        if (shortcut.id == kShortcutId)
            trigger = shortcut.fields.value(u"trigger_description"_s).toString();
    }
    argument.endArray();
    return trigger;
}

class PortalHotkeys : public Hotkeys {
    Q_OBJECT
public:
    PortalHotkeys() {
        m_lost.setSingleShot(true);
        connect(&m_lost, &QTimer::timeout, this, [this] { noteRelease(); });
        bind();
    }

    bool held() const override { return m_held; }
    DesktopStatus status() const override { return m_status; }

    void requestAccess() override {
        if (m_status.ok)
            return;
        QPointer<PortalHotkeys> self(this);
        bind();
        if (self)
            emit statusChanged();
    }

private slots:
    void activated(const QDBusObjectPath &session, const QString &id, qulonglong, const QVariantMap &) {
        if (session.path() == m_session && id == kShortcutId)
            notePress();
    }

    void deactivated(const QDBusObjectPath &session, const QString &id, qulonglong, const QVariantMap &) {
        if (session.path() == m_session && id == kShortcutId)
            noteRelease();
    }

private:
    void notePress() {
        m_lost.start(Kivi::kTimings.desktop.shortcutLostRelease);
        if (m_held)
            return;
        m_held = true;
        emit event(HotkeyEvent{HotkeyEvent::Dictate, true});
    }

    void noteRelease() {
        m_lost.stop();
        if (!m_held)
            return;
        m_held = false;
        emit event(HotkeyEvent{HotkeyEvent::Dictate, false});
    }

    bool listen(const QString &session) {
        QDBusConnection connection = portal::bus();
        const QString interface = kInterface;
        const bool press = connection.connect(
            QString::fromLatin1(portal::kService), session, interface, u"Activated"_s,
            u"osta{sv}"_s, this, SLOT(activated(QDBusObjectPath, QString, qulonglong, QVariantMap)));
        const bool release = connection.connect(
            QString::fromLatin1(portal::kService), session, interface, u"Deactivated"_s,
            u"osta{sv}"_s, this, SLOT(deactivated(QDBusObjectPath, QString, qulonglong, QVariantMap)));
        return press && release;
    }

    void bind() {
        m_lost.stop();
        QPointer<PortalHotkeys> self(this);
        if (m_held)
            noteRelease();
        if (!self)
            return;
        m_session.clear();
        if (portal::version(kInterface) < 1) {
            m_status = line(false, QT_TRANSLATE_NOOP("Kivi",
                                                     "This desktop has no global shortcut portal. Bind a shortcut "
                                                     "that runs kivi --dictation toggle."));
            return;
        }

        qDBusRegisterMetaType<ShortcutSpec>();
        qDBusRegisterMetaType<QList<ShortcutSpec>>();
        QVariantMap options;
        options.insert(u"session_handle_token"_s, portal::token());
        const auto created = portal::call(kInterface, u"CreateSession"_s, {},
                                           options, Kivi::kTimings.desktop.portalReply);
        const QString session = created && created->granted ? pathOf(created->results.value(u"session_handle"_s))
                                                             : QString();
        if (session.isEmpty() || !listen(session)) {
            m_status = line(false, QT_TRANSLATE_NOOP("Kivi", "Kivi could not register its shortcut."));
            return;
        }
        m_session = session;

        const char *description = QT_TRANSLATE_NOOP("Kivi", "Hold to dictate");
        ShortcutSpec shortcut;
        shortcut.id = kShortcutId;
        shortcut.fields.insert(u"description"_s, QCoreApplication::translate("Kivi", description));
        shortcut.fields.insert(u"preferred_trigger"_s, kTrigger);
        const auto bound = portal::call(kInterface, u"BindShortcuts"_s,
                                         {QVariant::fromValue(QDBusObjectPath(session)),
                                          QVariant::fromValue(QList<ShortcutSpec>{shortcut}), QString()},
                                         {}, Kivi::kTimings.desktop.portalDialog);
        if (!bound || !bound->granted) {
            m_status = line(false, QT_TRANSLATE_NOOP("Kivi", "Allow the dictation shortcut, or ask again."));
            return;
        }
        QString trigger = triggerOf(bound->results);
        if (trigger.isEmpty())
            trigger = u"Ctrl+Alt+Space"_s;
        m_status = line(true, QT_TRANSLATE_NOOP("Kivi", "Hold to dictate: %1."), {}, {trigger});
    }

    QTimer m_lost;
    QString m_session;
    DesktopStatus m_status;
    bool m_held = false;
};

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
        if (failed) {
            xcb_ungrab_key(m_x.get(), m_code, m_x.root(), XCB_MOD_MASK_ANY);
            m_x.flush();
            m_status = line(false, conflict ? QT_TRANSLATE_NOOP("Kivi", "Right Alt is already used by another program.")
                                             : QT_TRANSLATE_NOOP("Kivi", "Kivi could not grab Right Alt."));
            return;
        }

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

bool wantsPortal(const Session &session) {
    if (!session.wayland || !session.hyprland.isEmpty() || !session.swaySocket.isEmpty())
        return false;
    if (session.desktop.contains(u"hyprland"_s) || session.desktop.contains(u"sway"_s))
        return false;
    return session.gnome() || session.kde() || session.desktop.contains(u"plasma"_s);
}

} // namespace

std::unique_ptr<Hotkeys> makeHotkeys(X11Connection *x11) {
    if (x11)
        return std::make_unique<X11Hotkeys>(*x11);
    const Session session = currentSession();
    if (wantsPortal(session))
        return std::make_unique<PortalHotkeys>();
    return std::make_unique<BindingHotkeys>(session);
}

} // namespace kivi::desktop

Q_DECLARE_METATYPE(kivi::desktop::ShortcutSpec)

#include "desktop/hotkeys/hotkeys.moc"
