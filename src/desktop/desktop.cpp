#include "desktop/desktop.h"

#include "core/screen.h"
#include "core/timings.h"
#include "desktop/a11y/reader.h"
#include "desktop/input/wtype.h"
#include "desktop/paste.h"
#include "desktop/portal/remote_desktop.h"
#include "desktop/targets.h"
#include "desktop/wayland/connection.h"
#include "desktop/wayland/data_control.h"
#include "desktop/wayland/toplevel.h"
#include "desktop/wayland/wl_clipboard.h"
#include "desktop/window/compositors.h"
#include "desktop/x11/clipboard.h"
#include "desktop/x11/connection.h"
#include "desktop/x11/keys.h"
#include "desktop/x11/window.h"

#include <QCoreApplication>
#include <QEventLoop>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointer>
#include <QSemaphore>
#include <QTimer>

#include <algorithm>

namespace kivi::desktop {

namespace {

constexpr char kJobWindow[] = "focused window";
constexpr char kJobPasting[] = "pasting";
constexpr char kJobClipboard[] = "clipboard";
constexpr char kJobShortcuts[] = "shortcuts";
constexpr char kJobScreen[] = "screen reading";
constexpr char kPasswordHint[] = "x-kde-passwordManagerHint";

Message note(const char *source) {
    Message message;
    message.source = source;
    return message;
}

bool hinted(const ClipboardContent &content) {
    for (const Format &format : content.formats) {
        if (format.mime == QLatin1String(kPasswordHint))
            return true;
    }
    return false;
}

// A title-only or id-less description can still be the same app.
bool stillFocused(const FocusedWindow &window, const FocusedWindow &current) {
    if (!window.id.isEmpty() && !current.id.isEmpty()
        && window.id.compare(current.id, Qt::CaseInsensitive) != 0)
        return false;
    return isSameApp(window, current);
}

QObject *callerPoster() {
    thread_local QObject *poster = nullptr;
    if (!poster)
        poster = new QObject;
    return poster;
}

template <typename T>
void postTo(const QPointer<QObject> &context, T run) {
    if (!context)
        return;
    QMetaObject::invokeMethod(context.data(), std::move(run), Qt::QueuedConnection);
}

class IdleClipboard : public Clipboard {
public:
    ClipboardContent save() override { return {}; }
    bool own(const Formats &) override { return false; }
    bool clear() override { return false; }
    bool owns() override { return false; }
    bool reportsRequests() const override { return false; }
    quint64 requests() const override { return 0; }
    std::optional<QString> text() override { return std::nullopt; }
    void setWatched(bool on) override {
        if (on)
            emit watchFailed(note(QT_TRANSLATE_NOOP("Desktop", "Kivi cannot use the clipboard on this desktop.")));
    }
};

class IdleKeys : public KeySender {
public:
    bool ready(Message *why) override { return available(why); }
    bool available(Message *why) override {
        if (why)
            *why = note(QT_TRANSLATE_NOOP("Desktop", "Copied. Press Ctrl+V."));
        return false;
    }
    bool paste(const std::optional<FocusedWindow> &, bool) override { return false; }
    bool copy(const FocusedWindow &, bool) override { return false; }
    bool pressReturn(const FocusedWindow &) override { return false; }
};

class IdleWindows : public WindowTracker {
public:
    std::optional<FocusedWindow> current() override { return std::nullopt; }
    Identity identity() const override { return Identity::None; }
};

class IdleReader : public AccessibilityReader {
public:
    Kivi::SensitiveFocus sensitivity(const std::optional<FocusedWindow> &, int) override {
        return Kivi::SensitiveFocus::Unknown;
    }
    Selection selection(const std::optional<FocusedWindow> &, int) override { return {}; }
    Kivi::ScreenContext screenContext(const std::optional<FocusedWindow> &, int) override { return {}; }
    FieldState focusedField(const std::optional<FocusedWindow> &, int) override { return {}; }
    bool selectText(const std::optional<FocusedWindow> &, const QString &, int, int, int) override { return false; }
    std::optional<FocusedWindow> activeWindow(int) override { return std::nullopt; }
};

class IdleHotkeys : public Hotkeys {
public:
    bool held() const override { return false; }
    DesktopStatus status() const override {
        DesktopStatus line;
        line.job = QLatin1String(kJobShortcuts);
        line.detail = note(QT_TRANSLATE_NOOP(
            "Desktop", "Kivi cannot grab shortcuts here. Bind them in the compositor so it runs kivi."));
        return line;
    }
};

} // namespace

bool hyprlandSession(const Session &session) {
    return !session.hyprland.isEmpty()
           || session.desktop.contains(QLatin1String("hyprland"), Qt::CaseInsensitive);
}

bool kdeSession(const Session &session) {
    return session.desktop.contains(QLatin1String("kde"), Qt::CaseInsensitive);
}

bool gnomeSession(const Session &session) {
    return session.desktop.contains(QLatin1String("gnome"), Qt::CaseInsensitive);
}

Backends::Backends() = default;
Backends::~Backends() = default;
Backends::Backends(Backends &&) noexcept = default;
Backends &Backends::operator=(Backends &&) noexcept = default;

Choice chooseBackends(const Session &session, const Available &available) {
    Choice choice;
    if (!session.wayland && !session.x11) {
        // Service tests put fake hyprctl, wtype and wl-clipboard on PATH.
        choice.window = WindowChoice::Hyprland;
        choice.clipboard = ClipboardChoice::WlClipboard;
        choice.keys = KeysChoice::Wtype;
        return choice;
    }
    if (session.wayland && hyprlandSession(session)) {
        choice.window = WindowChoice::Hyprland;
        choice.clipboard = available.dataControl ? ClipboardChoice::DataControl : ClipboardChoice::WlClipboard;
        choice.keys = KeysChoice::Wtype;
        return choice;
    }
    if (session.wayland && !session.swaySocket.isEmpty()) {
        choice.window = WindowChoice::Sway;
        choice.clipboard = available.dataControl ? ClipboardChoice::DataControl : ClipboardChoice::WlClipboard;
        choice.keys = KeysChoice::Wtype;
        return choice;
    }
    if (session.wayland && kdeSession(session)) {
        choice.window = available.kwin ? WindowChoice::KWin
                        : available.toplevel ? WindowChoice::Toplevel
                                             : WindowChoice::Accessibility;
        choice.clipboard = available.dataControl ? ClipboardChoice::DataControl : ClipboardChoice::WlClipboard;
        choice.keys = available.virtualKeyboard ? KeysChoice::Wtype : KeysChoice::Portal;
        return choice;
    }
    if (session.wayland && gnomeSession(session)) {
        choice.window = available.gnomeExtension ? WindowChoice::Gnome : WindowChoice::Accessibility;
        choice.keys = KeysChoice::Portal;
        // Mutter has no data-control. The portal clipboard, else XWayland.
        choice.clipboard = available.portalClipboard ? ClipboardChoice::Portal
                           : available.x11           ? ClipboardChoice::X11
                                                     : ClipboardChoice::None;
        return choice;
    }
    if (session.wayland) {
        choice.window = available.toplevel ? WindowChoice::Toplevel : WindowChoice::Accessibility;
        choice.clipboard = available.dataControl ? ClipboardChoice::DataControl : ClipboardChoice::WlClipboard;
        choice.keys = available.virtualKeyboard ? KeysChoice::Wtype : KeysChoice::Portal;
        return choice;
    }
    choice.window = WindowChoice::Ewmh;
    choice.clipboard = ClipboardChoice::X11;
    choice.keys = KeysChoice::XTest;
    choice.hotkeysOnX11 = true;
    return choice;
}

struct Desktop::Engine : QObject {
    explicit Engine(std::function<Backends()> factory) : m_factory(std::move(factory)) {}

    void build() {
        Backends parts = m_factory ? m_factory() : Backends{};
        m_wayland = std::move(parts.wayland);
        m_x11 = std::move(parts.x11);
        m_windows = std::move(parts.windows);
        m_clipboard = std::move(parts.clipboard);
        m_keys = std::move(parts.keys);
        m_reader = std::move(parts.reader);
        m_hotkeys = std::move(parts.hotkeys);
        m_readerMissing = !m_reader;
        m_clipboardMissing = !m_clipboard;
        if (!m_windows)
            m_windows = std::make_unique<IdleWindows>();
        if (!m_clipboard)
            m_clipboard = std::make_unique<IdleClipboard>();
        if (!m_keys)
            m_keys = std::make_unique<IdleKeys>();
        if (!m_reader)
            m_reader = std::make_unique<IdleReader>();
        if (!m_hotkeys)
            m_hotkeys = std::make_unique<IdleHotkeys>();

        m_paster = std::make_unique<Paster>(*m_clipboard, *m_keys, *m_windows, *m_reader);
        m_paster->setHotkeyHeld([this] { return m_hotkeys->held(); });

        connect(m_clipboard.get(), &Clipboard::copied, this, [this] { onCopied(); });
        connect(m_clipboard.get(), &Clipboard::watchFailed, this, [this](const Message &why) { onWatchFailed(why); });
        connect(m_hotkeys.get(), &Hotkeys::statusChanged, this, [this] { publishStatus(); });
        connect(m_windows.get(), &WindowTracker::changed, this, [this] { publishStatus(); });
    }

    void shutdown() {
        m_watch.reset();
        if (m_clipboard)
            m_clipboard->setWatched(false);
        m_paster.reset();
        m_hotkeys.reset();
        m_keys.reset();
        m_clipboard.reset();
        m_windows.reset();
        m_reader.reset();
        m_x11.reset();
        m_wayland.reset();
    }

    bool wrote(const QString &text) const { return m_paster && m_paster->wrote(text); }

    std::optional<FocusedWindow> focusedWindow() { return m_windows->current(); }

    Selection selection(const std::optional<FocusedWindow> &window) {
        const int budget = Kivi::kTimings.desktop.selectedText;
        Selection result = m_reader->selection(window, budget);
        if (result.sensitive
            || m_reader->sensitivity(window, Kivi::kTimings.desktop.sensitiveFocus) == Kivi::SensitiveFocus::Sensitive
            || m_reader->focusedField(window, Kivi::kTimings.desktop.sensitiveFocus).secure) {
            result.sensitive = true;
            result.text.clear();
            return result;
        }
        if (!result.text.isEmpty() || !window || isTerminalApp(window->appId))
            return result;
        const CopyProbe probe = m_paster->copySelection(*window, false, Kivi::kTimings.desktop.copySelection);
        if (probe.outcome == CopyProbe::Text)
            result.text = probe.text;
        return result;
    }

    CopyProbe copyProbe(const FocusedWindow &window) {
        const std::optional<FocusedWindow> current = m_windows->current();
        if (!current || !stillFocused(window, *current) || isSensitiveWindow(window) || isSensitiveWindow(*current))
            return {};
        if (m_reader->sensitivity(current, Kivi::kTimings.desktop.sensitiveFocus) == Kivi::SensitiveFocus::Sensitive
            || m_reader->focusedField(current, Kivi::kTimings.desktop.sensitiveFocus).secure)
            return {};
        return m_paster->copySelection(window, true, Kivi::kTimings.desktop.copySelection);
    }

    void watch(bool on, QObject *context, std::function<void(QString, Message)> copied) {
        if (m_watch)
            QObject::disconnect(m_watch->destroyed);
        m_watch.reset();
        m_clipboardFailure = {};
        if (!on) {
            m_clipboard->setWatched(false);
            publishStatus();
            return;
        }
        m_watch = Watch{context, std::move(copied), {}};
        m_watch->destroyed = connect(context, &QObject::destroyed, this, [this] { watch(false, nullptr, {}); });
        m_clipboard->setWatched(true);
        publishStatus();
    }

    void onCopied() {
        if (!m_watch || !m_watch->context)
            return;
        const ClipboardContent content = m_clipboard->save();
        if (hinted(content))
            return;
        const std::optional<QString> text = m_clipboard->text();
        if (!text || text->trimmed().isEmpty())
            return;
        const QString copy = *text;
        postTo(m_watch->context, [done = m_watch->copied, copy] { done(copy, {}); });
    }

    void onWatchFailed(const Message &why) {
        m_clipboardFailure = why;
        if (m_watch && m_watch->context)
            postTo(m_watch->context, [done = m_watch->copied, why] { done({}, why); });
        m_watch.reset();
        publishStatus();
    }

    void addHotkeys(QObject *context, std::function<void(HotkeyEvent)> pressed) {
        connect(m_hotkeys.get(), &Hotkeys::event, context, [pressed](const HotkeyEvent &event) { pressed(event); });
        connect(context, &QObject::destroyed, this, [this, context] {
            disconnect(m_hotkeys.get(), &Hotkeys::event, context, nullptr);
        });
    }

    QList<DesktopStatus> statusLines() const {
        QList<DesktopStatus> lines;
        lines.append(windowStatus());
        lines.append(pastingStatus());
        lines.append(clipboardStatus());
        lines.append(shortcutStatus());
        lines.append(screenStatus());
        return lines;
    }

    void subscribe(QObject *context, std::function<void(QList<DesktopStatus>)> changed) {
        const auto notify = changed;
        m_subscribers.push_back({context, std::move(changed)});
        connect(context, &QObject::destroyed, this, [this, context] {
            m_subscribers.erase(std::remove_if(m_subscribers.begin(), m_subscribers.end(),
                                               [context](const Subscriber &subscriber) {
                                                   return subscriber.context == context;
                                               }),
                                m_subscribers.end());
        });
        const QList<DesktopStatus> lines = statusLines();
        m_published = lines;
        postTo(context, [notify, lines] { notify(lines); });
    }

    void publishStatus() {
        const QList<DesktopStatus> lines = statusLines();
        if (linesSame(lines, m_published))
            return;
        m_published = lines;
        for (const Subscriber &subscriber : m_subscribers) {
            if (subscriber.context)
                postTo(subscriber.context, [changed = subscriber.changed, lines] { changed(lines); });
        }
    }

    void requestAccess() {
        m_keys->requestAccess();
        m_hotkeys->requestAccess();
        publishStatus();
    }

    // Connections outlive the backends that borrow them.
    std::unique_ptr<WaylandConnection> m_wayland;
    std::unique_ptr<X11Connection> m_x11;
    std::unique_ptr<AccessibilityReader> m_reader;
    std::unique_ptr<WindowTracker> m_windows;
    std::unique_ptr<Clipboard> m_clipboard;
    std::unique_ptr<KeySender> m_keys;
    std::unique_ptr<Hotkeys> m_hotkeys;
    std::unique_ptr<Paster> m_paster;

private:
    struct Watch {
        QPointer<QObject> context;
        std::function<void(QString, Message)> copied;
        QMetaObject::Connection destroyed;
    };
    struct Subscriber {
        QPointer<QObject> context;
        std::function<void(QList<DesktopStatus>)> changed;
    };

    DesktopStatus windowStatus() const {
        DesktopStatus line;
        line.job = QLatin1String(kJobWindow);
        switch (m_windows->identity()) {
        case Identity::Full:
            line.ok = true;
            line.detail = note(QT_TRANSLATE_NOOP("Desktop", "Kivi can see the focused window."));
            break;
        case Identity::NoPid:
            line.ok = true;
            line.detail = note(QT_TRANSLATE_NOOP(
                "Desktop", "Kivi can see the focused window, but not its process, so it will not press Enter."));
            break;
        case Identity::NameOnly:
        case Identity::None:
            line.detail = note(QT_TRANSLATE_NOOP("Desktop", "Kivi can't see which app is focused."));
            break;
        }
        return line;
    }

    DesktopStatus pastingStatus() const {
        DesktopStatus line;
        line.job = QLatin1String(kJobPasting);
        Message why;
        line.ok = m_keys->available(&why);
        line.detail = line.ok ? note(QT_TRANSLATE_NOOP("Desktop", "Kivi can paste into the focused window."))
                              : (why.isEmpty() ? note(QT_TRANSLATE_NOOP("Desktop", "Copied. Press Ctrl+V.")) : why);
        return line;
    }

    DesktopStatus clipboardStatus() const {
        DesktopStatus line;
        line.job = QLatin1String(kJobClipboard);
        if (!m_clipboardFailure.isEmpty()) {
            line.detail = m_clipboardFailure;
            return line;
        }
        if (m_clipboardMissing) {
            line.detail = note(QT_TRANSLATE_NOOP("Desktop", "Kivi cannot use the clipboard on this desktop."));
            return line;
        }
        line.ok = true;
        line.detail = m_clipboard->reportsRequests()
                          ? note(QT_TRANSLATE_NOOP("Desktop", "Kivi can save the clipboard and tell when an app reads it."))
                          : note(QT_TRANSLATE_NOOP(
                                "Desktop",
                                "Kivi can copy text, but cannot tell when an app reads the clipboard, so a paste stays there until you paste it."));
        return line;
    }

    DesktopStatus shortcutStatus() const {
        DesktopStatus line = m_hotkeys->status();
        line.job = QLatin1String(kJobShortcuts);
        if (line.detail.isEmpty()) {
            line.detail = note(QT_TRANSLATE_NOOP(
                "Desktop", "Kivi cannot grab shortcuts here. Bind them in the compositor so it runs kivi."));
        }
        return line;
    }

    DesktopStatus screenStatus() const {
        DesktopStatus line;
        line.job = QLatin1String(kJobScreen);
        if (m_readerMissing) {
            line.detail = note(QT_TRANSLATE_NOOP(
                "Desktop", "Kivi cannot read the screen. Select the text yourself before an edit."));
            return line;
        }
        line.ok = true;
        line.detail = note(QT_TRANSLATE_NOOP("Desktop", "Kivi reads the focused field when accessibility is on."));
        return line;
    }

    static bool linesSame(const QList<DesktopStatus> &left, const QList<DesktopStatus> &right) {
        if (left.size() != right.size())
            return false;
        for (int i = 0; i < left.size(); ++i) {
            if (left.at(i).job != right.at(i).job || left.at(i).ok != right.at(i).ok
                || left.at(i).bindings != right.at(i).bindings || left.at(i).detail.source != right.at(i).detail.source
                || left.at(i).detail.raw != right.at(i).detail.raw || left.at(i).detail.args != right.at(i).detail.args)
                return false;
        }
        return true;
    }

    std::function<Backends()> m_factory;
    bool m_readerMissing = true;
    bool m_clipboardMissing = true;
    Message m_clipboardFailure;
    std::optional<Watch> m_watch;
    QList<Subscriber> m_subscribers;
    QList<DesktopStatus> m_published;
};

namespace {

Available probe(const Session &session, WaylandConnection *wayland) {
    Available available;
    available.x11 = session.x11;
    if (!wayland)
        return available;
    available.virtualKeyboard = wayland->has("zwp_virtual_keyboard_manager_v1");
    available.dataControl = wayland->has("ext_data_control_manager_v1") || wayland->has("zwlr_data_control_manager_v1");
    available.toplevel = wayland->has("zwlr_foreign_toplevel_manager_v1");
    return available;
}

bool wantsKwin(const Session &session) {
    return session.wayland && kdeSession(session) && !hyprlandSession(session) && session.swaySocket.isEmpty();
}

bool wantsGnome(const Session &session) {
    return session.wayland && gnomeSession(session) && !hyprlandSession(session) && session.swaySocket.isEmpty()
           && !kdeSession(session);
}

Backends detectBackends() {
    const Session session = currentSession();
    Backends parts;
    parts.wayland = session.wayland ? WaylandConnection::open() : nullptr;

    Available available = probe(session, parts.wayland.get());
    std::unique_ptr<WindowTracker> kwin;
    std::unique_ptr<WindowTracker> gnome;
    if (wantsKwin(session)) {
        kwin = makeKWinTracker();
        available.kwin = static_cast<bool>(kwin);
    }
    if (wantsGnome(session)) {
        gnome = makeGnomeTracker();
        available.gnomeExtension = static_cast<bool>(gnome);
    }

    PortalBackends portal;
    const bool gnomeSession = wantsGnome(session);
    if (parts.wayland && gnomeSession) {
        portal = makePortalBackends(*parts.wayland, true);
        available.portalClipboard = static_cast<bool>(portal.clipboard);
    }

    const Choice choice = chooseBackends(session, available);
    const bool needX11 = choice.clipboard == ClipboardChoice::X11 || choice.keys == KeysChoice::XTest
                         || choice.hotkeysOnX11;
    if (needX11 && session.x11)
        parts.x11 = X11Connection::open();

    parts.reader = makeAtspiReader();
    switch (choice.window) {
    case WindowChoice::Hyprland:
        parts.windows = makeHyprlandTracker();
        break;
    case WindowChoice::Sway:
        parts.windows = makeSwayTracker(session.swaySocket);
        break;
    case WindowChoice::KWin:
        parts.windows = std::move(kwin);
        break;
    case WindowChoice::Toplevel:
        if (parts.wayland)
            parts.windows = makeToplevelTracker(*parts.wayland);
        break;
    case WindowChoice::Gnome:
        parts.windows = std::move(gnome);
        break;
    case WindowChoice::Accessibility:
        if (parts.reader)
            parts.windows = makeAccessibilityTracker(*parts.reader);
        break;
    case WindowChoice::Ewmh:
        if (parts.x11)
            parts.windows = makeEwmhTracker(*parts.x11);
        break;
    case WindowChoice::None:
        break;
    }
    if (!parts.windows && parts.reader && session.wayland)
        parts.windows = makeAccessibilityTracker(*parts.reader);

    switch (choice.clipboard) {
    case ClipboardChoice::DataControl:
        if (parts.wayland)
            parts.clipboard = makeDataControlClipboard(*parts.wayland);
        if (!parts.clipboard)
            parts.clipboard = makeWlClipboard();
        break;
    case ClipboardChoice::Portal:
        parts.clipboard = std::move(portal.clipboard);
        break;
    case ClipboardChoice::X11:
        if (parts.x11)
            parts.clipboard = makeX11Clipboard(*parts.x11);
        break;
    case ClipboardChoice::WlClipboard:
        parts.clipboard = makeWlClipboard();
        break;
    case ClipboardChoice::None:
        break;
    }

    switch (choice.keys) {
    case KeysChoice::Wtype:
        parts.keys = makeWtypeKeys();
        break;
    case KeysChoice::Portal:
        if (!portal.keys && parts.wayland)
            portal = makePortalBackends(*parts.wayland, false);
        parts.keys = std::move(portal.keys);
        break;
    case KeysChoice::XTest:
        if (parts.x11)
            parts.keys = makeXtestKeys(*parts.x11);
        break;
    case KeysChoice::None:
        break;
    }

    parts.hotkeys = makeHotkeys(choice.hotkeysOnX11 ? parts.x11.get() : nullptr);
    return parts;
}

template <typename T, typename Call>
T waitFor(Call call) {
    QEventLoop loop;
    QObject context;
    std::optional<T> value;
    call(&context, [&](T result) {
        value = std::move(result);
        loop.quit();
    });
    QTimer::singleShot(15000, &loop, &QEventLoop::quit);
    loop.exec();
    return value.value_or(T{});
}

std::optional<FocusedWindow> targetFromArgs(const QStringList &args, Desktop &desktop) {
    int index = args.indexOf(QStringLiteral("--context-preview"));
    QStringList rest;
    if (index >= 0)
        rest = args.mid(index + 1);
    else if (!args.isEmpty() && !args.first().startsWith(QLatin1String("--")))
        rest = args;
    if (!rest.isEmpty() && !rest.first().startsWith(QLatin1String("--"))) {
        FocusedWindow window;
        window.appId = rest.at(0);
        if (rest.size() > 1)
            window.title = rest.at(1);
        if (rest.size() > 2)
            window.pid = rest.at(2).toLongLong();
        return window;
    }
    return waitFor<std::optional<FocusedWindow>>([&](QObject *context, auto done) {
        desktop.focusedWindow(context, std::move(done));
    });
}

QByteArray printJson(const QJsonObject &object) {
    return QJsonDocument(object).toJson(QJsonDocument::Indented);
}

} // namespace

std::unique_ptr<Desktop> Desktop::detect() {
    return create(detectBackends);
}

std::unique_ptr<Desktop> Desktop::create(std::function<Backends()> factory) {
    return std::unique_ptr<Desktop>(new Desktop(std::move(factory)));
}

Desktop::Desktop(std::function<Backends()> factory) {
    m_thread = std::make_unique<QThread>();
    m_engine = new Engine(std::move(factory));
    m_engine->moveToThread(m_thread.get());
    QSemaphore ready;
    QObject::connect(m_thread.get(), &QThread::started, m_engine, [this, &ready] {
        m_engine->build();
        ready.release();
    }, Qt::DirectConnection);
    m_thread->start();
    ready.acquire();
}

Desktop::~Desktop() {
    if (!m_engine)
        return;
    QThread *home = QThread::currentThread();
    QMetaObject::invokeMethod(m_engine, [this, home] {
        m_engine->shutdown();
        m_engine->moveToThread(home);
    }, Qt::BlockingQueuedConnection);
    delete m_engine;
    m_engine = nullptr;
    m_thread->quit();
    m_thread->wait();
}

void Desktop::focusedWindow(QObject *context, std::function<void(std::optional<FocusedWindow>)> done) {
    QPointer<QObject> guard(context);
    QMetaObject::invokeMethod(m_engine, [this, guard, done = std::move(done)] {
        if (!guard)
            return;
        const auto window = m_engine->focusedWindow();
        postTo(guard, [done, window] { done(window); });
    }, Qt::QueuedConnection);
}

void Desktop::selection(const std::optional<FocusedWindow> &window, QObject *context,
                        std::function<void(Selection)> done) {
    QPointer<QObject> guard(context);
    QMetaObject::invokeMethod(m_engine, [this, guard, window, done = std::move(done)] {
        if (!guard)
            return;
        const Selection result = m_engine->selection(window);
        postTo(guard, [done, result] { done(result); });
    }, Qt::QueuedConnection);
}

void Desktop::screenContext(const std::optional<FocusedWindow> &window, int budgetMs, QObject *context,
                            std::function<void(Kivi::ScreenContext)> done) {
    QPointer<QObject> guard(context);
    QMetaObject::invokeMethod(m_engine, [this, guard, window, budgetMs, done = std::move(done)] {
        if (!guard)
            return;
        const Kivi::ScreenContext result = m_engine->m_reader->screenContext(window, budgetMs);
        postTo(guard, [done, result] { done(result); });
    }, Qt::QueuedConnection);
}

void Desktop::sensitivity(const std::optional<FocusedWindow> &window, int budgetMs, QObject *context,
                          std::function<void(Kivi::SensitiveFocus)> done) {
    QPointer<QObject> guard(context);
    QMetaObject::invokeMethod(m_engine, [this, guard, window, budgetMs, done = std::move(done)] {
        if (!guard)
            return;
        const auto result = m_engine->m_reader->sensitivity(window, budgetMs);
        postTo(guard, [done, result] { done(result); });
    }, Qt::QueuedConnection);
}

void Desktop::deliver(const Delivery &delivery, std::function<void(DeliveryResult)> done) {
    QObject *caller = callerPoster();
    QMetaObject::invokeMethod(m_engine, [this, caller, delivery, done = std::move(done)] {
        const DeliveryResult result = m_engine->m_paster->deliver(delivery);
        QMetaObject::invokeMethod(caller, [done, result] { done(result); }, Qt::QueuedConnection);
    }, Qt::QueuedConnection);
}

void Desktop::copy(const QString &text, std::function<void(bool)> done) {
    QObject *caller = callerPoster();
    QMetaObject::invokeMethod(m_engine, [this, caller, text, done = std::move(done)] {
        const bool ok = m_engine->m_paster->copy(text);
        QMetaObject::invokeMethod(caller, [done, ok] { done(ok); }, Qt::QueuedConnection);
    }, Qt::QueuedConnection);
}

bool Desktop::wroteToClipboard(const QString &text) const {
    if (QThread::currentThread() == m_engine->thread())
        return m_engine->wrote(text);
    bool result = false;
    QMetaObject::invokeMethod(m_engine, [this, &text, &result] { result = m_engine->wrote(text); },
                              Qt::BlockingQueuedConnection);
    return result;
}

void Desktop::watchClipboard(bool on, QObject *context, std::function<void(QString, Message)> copied) {
    QMetaObject::invokeMethod(m_engine, [this, on, context, copied = std::move(copied)] {
        if (on && !context)
            return;
        m_engine->watch(on, context, copied);
    }, Qt::QueuedConnection);
}

bool Desktop::isTerminal(const FocusedWindow &window) const {
    return isTerminalApp(window.appId);
}

bool Desktop::isSensitive(const FocusedWindow &window) const {
    return isSensitiveWindow(window);
}

bool Desktop::isKivi(const FocusedWindow &window) const {
    return isKiviApp(window.appId);
}

void Desktop::focusedField(const std::optional<FocusedWindow> &window, QObject *context,
                           std::function<void(FieldState)> done) {
    QPointer<QObject> guard(context);
    QMetaObject::invokeMethod(m_engine, [this, guard, window, done = std::move(done)] {
        if (!guard)
            return;
        const FieldState result = m_engine->m_reader->focusedField(window, Kivi::kTimings.desktop.selectedText);
        postTo(guard, [done, result] { done(result); });
    }, Qt::QueuedConnection);
}

void Desktop::selectText(const std::optional<FocusedWindow> &window, const QString &fieldId, int start, int length,
                         QObject *context, std::function<void(bool)> done) {
    QPointer<QObject> guard(context);
    QMetaObject::invokeMethod(m_engine, [this, guard, window, fieldId, start, length, done = std::move(done)] {
        if (!guard)
            return;
        const bool ok = m_engine->m_reader->selectText(window, fieldId, start, length, Kivi::kTimings.desktop.selectedText);
        postTo(guard, [done, ok] { done(ok); });
    }, Qt::QueuedConnection);
}

void Desktop::copyProbe(const FocusedWindow &window, QObject *context, std::function<void(CopyProbe)> done) {
    QPointer<QObject> guard(context);
    QMetaObject::invokeMethod(m_engine, [this, guard, window, done = std::move(done)] {
        if (!guard)
            return;
        const CopyProbe result = m_engine->copyProbe(window);
        postTo(guard, [done, result] { done(result); });
    }, Qt::QueuedConnection);
}

void Desktop::watchHotkeys(QObject *context, std::function<void(HotkeyEvent)> pressed) {
    if (!context)
        return;
    QMetaObject::invokeMethod(m_engine, [this, context, pressed = std::move(pressed)] {
        m_engine->addHotkeys(context, pressed);
    }, Qt::QueuedConnection);
}

void Desktop::status(QObject *context, std::function<void(QList<DesktopStatus>)> changed) {
    if (!context)
        return;
    QMetaObject::invokeMethod(m_engine, [this, context, changed = std::move(changed)] {
        m_engine->subscribe(context, changed);
    }, Qt::QueuedConnection);
}

void Desktop::requestAccess() {
    QMetaObject::invokeMethod(m_engine, [this] { m_engine->requestAccess(); }, Qt::QueuedConnection);
}

QByteArray selectionPreview() {
    const auto desktop = Desktop::detect();
    return selectionPreview(*desktop);
}

QByteArray contextPreview(const QStringList &args) {
    const auto desktop = Desktop::detect();
    return contextPreview(args, *desktop);
}

QByteArray selectionPreview(Desktop &desktop) {
    const auto window = waitFor<std::optional<FocusedWindow>>([&](QObject *context, auto done) {
        desktop.focusedWindow(context, std::move(done));
    });
    const Selection selected = waitFor<Selection>([&](QObject *context, auto done) {
        desktop.selection(window, context, std::move(done));
    });
    QJsonObject object;
    object.insert(QStringLiteral("app"), window ? window->appId : QString());
    object.insert(QStringLiteral("selected"), selected.text);
    return printJson(object);
}

QByteArray contextPreview(const QStringList &args, Desktop &desktop) {
    const std::optional<FocusedWindow> window = targetFromArgs(args, desktop);
    const Kivi::ScreenContext context = waitFor<Kivi::ScreenContext>([&](QObject *contextObject, auto done) {
        desktop.screenContext(window, Kivi::kTimings.desktop.screenContext, contextObject, std::move(done));
    });
    return printJson(Kivi::screenContextJson(context));
}

} // namespace kivi::desktop
