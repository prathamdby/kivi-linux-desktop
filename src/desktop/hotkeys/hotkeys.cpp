#include "desktop/hotkeys/hotkeys.h"
#include "desktop/hotkeys/status.h"

#include "desktop/session.h"

#include <QStringList>

using namespace Qt::StringLiterals;

namespace kivi::desktop {

std::unique_ptr<Hotkeys> makePortalHotkeys();
std::unique_ptr<Hotkeys> makeX11Hotkeys(X11Connection &x11);

namespace {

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
        return makeX11Hotkeys(*x11);
    const Session session = currentSession();
    if (wantsPortal(session))
        return makePortalHotkeys();
    return std::make_unique<BindingHotkeys>(session);
}

} // namespace kivi::desktop
