#pragma once

#include "core/ports.h"
#include "desktop/backends.h"
#include "desktop/hotkeys/hotkeys.h"
#include "desktop/session.h"

#include <QByteArray>
#include <QStringList>
#include <QThread>

#include <functional>
#include <memory>

namespace kivi::desktop {

class WaylandConnection;
class X11Connection;

// What a session offers besides its name. Detection is a pure function of this
// and a Session, so a missing piece is a status line rather than a guess.
struct Available {
    bool virtualKeyboard = false; // zwp_virtual_keyboard_manager_v1
    bool dataControl = false;
    bool toplevel = false;
    bool kwin = false;
    bool gnomeExtension = false;
    bool portalClipboard = false;
    bool x11 = false; // an X server we can open, XWayland included
};

enum class WindowChoice { Hyprland, Sway, KWin, Toplevel, Gnome, Accessibility, Ewmh, None };
enum class ClipboardChoice { DataControl, Portal, X11, WlClipboard, None };
enum class KeysChoice { Wtype, Hyprland, Portal, XTest, None };

struct Choice {
    WindowChoice window = WindowChoice::None;
    ClipboardChoice clipboard = ClipboardChoice::None;
    KeysChoice keys = KeysChoice::None;
    bool hotkeysOnX11 = false;
};

Choice chooseBackends(const Session &session, const Available &available);

// Backends built on the worker thread. A null one is a safe refusal. The
// connections stay alive for the backends that borrow them.
struct Backends {
    Backends();
    ~Backends();
    Backends(Backends &&) noexcept;
    Backends &operator=(Backends &&) noexcept;

    std::unique_ptr<WaylandConnection> wayland;
    std::unique_ptr<X11Connection> x11;
    std::unique_ptr<WindowTracker> windows;
    std::unique_ptr<Clipboard> clipboard;
    std::unique_ptr<KeySender> keys;
    std::unique_ptr<AccessibilityReader> reader;
    std::unique_ptr<Hotkeys> hotkeys;
};

class Desktop : public DesktopPort {
public:
    static std::unique_ptr<Desktop> detect();
    // `factory` runs on the worker thread, which then owns what it returns.
    static std::unique_ptr<Desktop> create(std::function<Backends()> factory);

    ~Desktop() override;
    Desktop(const Desktop &) = delete;
    Desktop &operator=(const Desktop &) = delete;

    void focusedWindow(QObject *context, std::function<void(std::optional<FocusedWindow>)>) override;
    void selection(const std::optional<FocusedWindow> &, QObject *context, std::function<void(Selection)>) override;
    void screenContext(const std::optional<FocusedWindow> &, int budgetMs, QObject *context,
                       std::function<void(Kivi::ScreenContext)>) override;
    void sensitivity(const std::optional<FocusedWindow> &, int budgetMs, QObject *context,
                     std::function<void(Kivi::SensitiveFocus)>) override;
    void deliver(const Delivery &, std::function<void(DeliveryResult)>) override;
    void copy(const QString &, std::function<void(bool ok)>) override;
    bool wroteToClipboard(const QString &) const override;
    void watchClipboard(bool on, QObject *context, std::function<void(QString text, Message failure)> copied) override;
    bool isTerminal(const FocusedWindow &) const override;
    bool isSensitive(const FocusedWindow &) const override;
    bool isKivi(const FocusedWindow &) const override;
    void focusedField(const std::optional<FocusedWindow> &, QObject *context, std::function<void(FieldState)>) override;
    void selectText(const std::optional<FocusedWindow> &, const QString &fieldId, int start, int length,
                    QObject *context, std::function<void(bool ok)>) override;
    void copyProbe(const FocusedWindow &, QObject *context, std::function<void(CopyProbe)>) override;
    void watchHotkeys(QObject *context, std::function<void(HotkeyEvent)>) override;
    void status(QObject *context, std::function<void(QList<DesktopStatus>)>) override;
    void requestAccess() override;

private:
    explicit Desktop(std::function<Backends()> factory);
    struct Engine;
    void submit(std::function<void(Engine &)> request);
    // For a request that touches neither the clipboard nor the keys.
    void submitRead(std::function<void(Engine &)> request);
    Engine *m_engine = nullptr;
    std::unique_ptr<QThread> m_thread;
};

// The bytes `kivi --selection-preview` and `kivi --context-preview` print.
QByteArray selectionPreview();
QByteArray contextPreview(const QStringList &args);
QByteArray selectionPreview(Desktop &desktop);
QByteArray contextPreview(const QStringList &args, Desktop &desktop);

} // namespace kivi::desktop
