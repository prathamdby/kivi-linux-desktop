// DesktopPort: one worker, injected backends, no real session.

#include "core/screen.h"
#include "core/timings.h"
#include "desktop/desktop.h"

#include <QJsonDocument>
#include <QSemaphore>
#include <QtTest>

#include <atomic>
#include <memory>

using namespace kivi::desktop;

namespace {

struct Shared {
    FocusedWindow window;
    bool hasWindow = true;
    Selection selection;
    Kivi::ScreenContext screen;
    Kivi::SensitiveFocus sensitive = Kivi::SensitiveFocus::Clear;
    FieldState field;
    bool selectOk = false;
    QString clipboardText;
    bool ownOk = true;
    bool reports = true;
    bool keysAvailable = true;
    bool copyOk = true;
    Message keysWhy;
    DesktopStatus hotkeyStatus;
    int availableCalls = 0;
    int readyCalls = 0;
    int keyRequestCalls = 0;
    int hotkeyRequestCalls = 0;
    int keyCopyCalls = 0;
    int lastBudget = -1;
    int selectionBudget = -1;
    QString lastFieldId;
    int lastStart = -1;
    int lastLength = -1;
    std::optional<FocusedWindow> lastAsked;
    QThread *worker = nullptr;
    Clipboard *clipboard = nullptr;
    Hotkeys *hotkeys = nullptr;
    std::atomic<int> depth{0};
    std::atomic<int> maxDepth{0};
    QSemaphore entered;
    QSemaphore release{0};
    bool block = false;
    std::atomic<bool> shortcutHeld{false};

    void noteWorker() { worker = QThread::currentThread(); }

    void enter() {
        const int now = ++depth;
        int seen = maxDepth.load();
        while (now > seen && !maxDepth.compare_exchange_weak(seen, now))
            ;
        entered.release();
        if (block)
            release.acquire();
        --depth;
    }
};

class FakeClipboard : public Clipboard {
public:
    explicit FakeClipboard(const std::shared_ptr<Shared> &shared) : m_shared(shared) {}
    ClipboardContent save() override {
        ClipboardContent content;
        content.complete = true;
        return content;
    }
    bool own(const Formats &) override { return m_shared->ownOk; }
    bool clear() override { return true; }
    bool owns() override { return true; }
    bool reportsRequests() const override { return m_shared->reports; }
    quint64 requests() const override { return 0; }
    std::optional<QString> text() override {
        if (m_shared->clipboardText.isNull())
            return std::nullopt;
        return m_shared->clipboardText;
    }
    void setWatched(bool on) override { m_watched.store(on); }
    void pokeCopied() { emit copied(); }
    void pokeFailed(const Message &why) { emit watchFailed(why); }
    bool watched() const { return m_watched.load(); }

private:
    std::shared_ptr<Shared> m_shared;
    std::atomic<bool> m_watched{false};
};

class FakeKeys : public KeySender {
public:
    explicit FakeKeys(const std::shared_ptr<Shared> &shared) : m_shared(shared) {}
    bool ready(Message *why) override {
        ++m_shared->readyCalls;
        if (why)
            *why = m_shared->keysWhy;
        return m_shared->keysAvailable;
    }
    bool available(Message *why) override {
        ++m_shared->availableCalls;
        if (why)
            *why = m_shared->keysWhy;
        return m_shared->keysAvailable;
    }
    bool paste(const std::optional<FocusedWindow> &, bool) override { return true; }
    bool copy(const FocusedWindow &, bool) override {
        ++m_shared->keyCopyCalls;
        if (m_shared->clipboard && m_shared->copyOk)
            static_cast<FakeClipboard *>(m_shared->clipboard)->pokeCopied();
        return m_shared->copyOk;
    }
    bool pressReturn(const FocusedWindow &) override { return true; }
    void requestAccess() override { ++m_shared->keyRequestCalls; }

private:
    std::shared_ptr<Shared> m_shared;
};

class FakeWindows : public WindowTracker {
public:
    explicit FakeWindows(const std::shared_ptr<Shared> &shared) : m_shared(shared) {}
    std::optional<FocusedWindow> current() override {
        m_shared->noteWorker();
        m_shared->enter();
        if (!m_shared->hasWindow)
            return std::nullopt;
        return m_shared->window;
    }
    Identity identity() const override { return m_identity; }
    void setIdentity(Identity identity) { m_identity = identity; }

private:
    std::shared_ptr<Shared> m_shared;
    Identity m_identity = Identity::Full;
};

class FakeReader : public AccessibilityReader {
public:
    explicit FakeReader(const std::shared_ptr<Shared> &shared) : m_shared(shared) {}
    Kivi::SensitiveFocus sensitivity(const std::optional<FocusedWindow> &window, int budgetMs) override {
        m_shared->lastAsked = window;
        m_shared->lastBudget = budgetMs;
        return m_shared->sensitive;
    }
    Selection selection(const std::optional<FocusedWindow> &window, int budgetMs) override {
        m_shared->lastAsked = window;
        m_shared->selectionBudget = budgetMs;
        m_shared->lastBudget = budgetMs;
        return m_shared->selection;
    }
    Kivi::ScreenContext screenContext(const std::optional<FocusedWindow> &window, int budgetMs) override {
        m_shared->lastAsked = window;
        m_shared->lastBudget = budgetMs;
        return m_shared->screen;
    }
    FieldState focusedField(const std::optional<FocusedWindow> &window, int budgetMs) override {
        m_shared->lastAsked = window;
        m_shared->lastBudget = budgetMs;
        return m_shared->field;
    }
    bool selectText(const std::optional<FocusedWindow> &window, const QString &fieldId, int start, int length,
                    int budgetMs) override {
        m_shared->lastAsked = window;
        m_shared->lastFieldId = fieldId;
        m_shared->lastStart = start;
        m_shared->lastLength = length;
        m_shared->lastBudget = budgetMs;
        return m_shared->selectOk;
    }
    std::optional<FocusedWindow> activeWindow(int) override { return m_shared->window; }

private:
    std::shared_ptr<Shared> m_shared;
};

class FakeHotkeys : public Hotkeys {
public:
    explicit FakeHotkeys(const std::shared_ptr<Shared> &shared) : m_shared(shared) {}
    bool held() const override { return m_shared->shortcutHeld; }
    DesktopStatus status() const override { return m_shared->hotkeyStatus; }
    void requestAccess() override { ++m_shared->hotkeyRequestCalls; }
    void poke(const HotkeyEvent &event) { emit this->event(event); }
    void pokeStatus() { emit statusChanged(); }

private:
    std::shared_ptr<Shared> m_shared;
};

Backends fakes(const std::shared_ptr<Shared> &shared) {
    auto clipboard = std::make_unique<FakeClipboard>(shared);
    auto hotkeys = std::make_unique<FakeHotkeys>(shared);
    shared->clipboard = clipboard.get();
    shared->hotkeys = hotkeys.get();
    Backends parts;
    parts.windows = std::make_unique<FakeWindows>(shared);
    parts.clipboard = std::move(clipboard);
    parts.keys = std::make_unique<FakeKeys>(shared);
    parts.reader = std::make_unique<FakeReader>(shared);
    parts.hotkeys = std::move(hotkeys);
    return parts;
}

std::unique_ptr<Desktop> desktop(const std::shared_ptr<Shared> &shared) {
    return Desktop::create([shared] { return fakes(shared); });
}

Session wayland(const QString &name) {
    Session session;
    session.wayland = true;
    session.desktop = name;
    return session;
}

} // namespace

class DesktopPortTests : public QObject {
    Q_OBJECT

private slots:
    void detectionChoosesFromTheSessionOnly() {
        Session headless;
        Choice choice = chooseBackends(headless, {});
        QCOMPARE(choice.window, WindowChoice::Hyprland);
        QCOMPARE(choice.clipboard, ClipboardChoice::WlClipboard);
        QCOMPARE(choice.keys, KeysChoice::Wtype);
        QVERIFY(!choice.hotkeysOnX11);

        Session hyprland = wayland(QStringLiteral("Hyprland"));
        hyprland.swaySocket = QStringLiteral("/run/sway.sock");
        hyprland.x11 = true;
        Available offered;
        offered.dataControl = true;
        offered.kwin = true;
        offered.gnomeExtension = true;
        offered.portalClipboard = true;
        offered.virtualKeyboard = false;
        choice = chooseBackends(hyprland, offered);
        QCOMPARE(choice.window, WindowChoice::Hyprland);
        QCOMPARE(choice.clipboard, ClipboardChoice::DataControl);
        QCOMPARE(choice.keys, KeysChoice::Hyprland);

        hyprland.hyprland.clear();
        hyprland.desktop = QStringLiteral("ubuntu:GNOME");
        hyprland.hyprland = QStringLiteral("signature");
        choice = chooseBackends(hyprland, offered);
        QCOMPARE(choice.window, WindowChoice::Hyprland);
        QCOMPARE(choice.clipboard, ClipboardChoice::DataControl);

        Session sway = wayland(QStringLiteral("sway"));
        sway.swaySocket = QStringLiteral("/run/sway.sock");
        choice = chooseBackends(sway, {});
        QCOMPARE(choice.window, WindowChoice::Sway);
        QCOMPARE(choice.clipboard, ClipboardChoice::WlClipboard);
        QCOMPARE(choice.keys, KeysChoice::Wtype);
        offered.dataControl = true;
        choice = chooseBackends(sway, offered);
        QCOMPARE(choice.clipboard, ClipboardChoice::DataControl);

        Session kde = wayland(QStringLiteral("KDE"));
        offered = {};
        offered.kwin = true;
        offered.dataControl = true;
        offered.virtualKeyboard = true;
        choice = chooseBackends(kde, offered);
        QCOMPARE(choice.window, WindowChoice::KWin);
        QCOMPARE(choice.clipboard, ClipboardChoice::DataControl);
        QCOMPARE(choice.keys, KeysChoice::Wtype);
        offered.kwin = false;
        offered.toplevel = true;
        offered.virtualKeyboard = false;
        offered.dataControl = false;
        choice = chooseBackends(kde, offered);
        QCOMPARE(choice.window, WindowChoice::Toplevel);
        QCOMPARE(choice.clipboard, ClipboardChoice::WlClipboard);
        QCOMPARE(choice.keys, KeysChoice::Portal);
        offered.toplevel = false;
        choice = chooseBackends(kde, offered);
        QCOMPARE(choice.window, WindowChoice::Accessibility);

        Session gnome = wayland(QStringLiteral("ubuntu:GNOME"));
        offered = {};
        offered.gnomeExtension = true;
        offered.portalClipboard = true;
        offered.x11 = true;
        offered.dataControl = true;
        choice = chooseBackends(gnome, offered);
        QCOMPARE(choice.window, WindowChoice::Gnome);
        QCOMPARE(choice.keys, KeysChoice::Portal);
        QCOMPARE(choice.clipboard, ClipboardChoice::Portal);
        offered.gnomeExtension = false;
        offered.portalClipboard = false;
        choice = chooseBackends(gnome, offered);
        QCOMPARE(choice.window, WindowChoice::Accessibility);
        QCOMPARE(choice.clipboard, ClipboardChoice::X11);
        QVERIFY(choice.clipboard != ClipboardChoice::WlClipboard);
        offered.x11 = false;
        choice = chooseBackends(gnome, offered);
        QCOMPARE(choice.clipboard, ClipboardChoice::None);

        Session other = wayland(QStringLiteral("river"));
        offered = {};
        offered.toplevel = true;
        offered.dataControl = true;
        offered.virtualKeyboard = true;
        choice = chooseBackends(other, offered);
        QCOMPARE(choice.window, WindowChoice::Toplevel);
        QCOMPARE(choice.clipboard, ClipboardChoice::DataControl);
        QCOMPARE(choice.keys, KeysChoice::Wtype);
        offered.toplevel = false;
        offered.dataControl = false;
        offered.virtualKeyboard = false;
        choice = chooseBackends(other, offered);
        QCOMPARE(choice.window, WindowChoice::Accessibility);
        QCOMPARE(choice.clipboard, ClipboardChoice::WlClipboard);
        QCOMPARE(choice.keys, KeysChoice::Portal);

        Session x11;
        x11.x11 = true;
        choice = chooseBackends(x11, {});
        QCOMPARE(choice.window, WindowChoice::Ewmh);
        QCOMPARE(choice.clipboard, ClipboardChoice::X11);
        QCOMPARE(choice.keys, KeysChoice::XTest);
        QVERIFY(choice.hotkeysOnX11);
    }

    void requestsRunInOrderOnAnotherThread() {
        auto shared = std::make_shared<Shared>();
        shared->block = true;
        shared->window.appId = QStringLiteral("gedit");
        auto desk = desktop(shared);
        struct Unblock {
            Shared &shared;
            ~Unblock() { shared.release.release(8); }
        } unblock{*shared};
        QObject first, second;
        QList<int> order;
        desk->focusedWindow(&first, [&](const std::optional<FocusedWindow> &window) {
            QVERIFY(window);
            order.append(1);
            QCOMPARE(QThread::currentThread(), qApp->thread());
        });
        QVERIFY(!order.contains(1));
        QVERIFY(shared->entered.tryAcquire(1, 2000));
        QVERIFY(shared->worker != nullptr);
        QVERIFY(shared->worker != QThread::currentThread());

        desk->focusedWindow(&second, [&](const std::optional<FocusedWindow> &) { order.append(2); });
        shared->release.release();
        QVERIFY(shared->entered.tryAcquire(1, 2000));
        QCOMPARE(shared->maxDepth.load(), 1);
        shared->release.release();
        QTRY_COMPARE(order, QList<int>({1, 2}));
    }

    // The next dictation starts, with its key held, while the last one's text is
    // still waiting to be pasted.
    void looksAreServedWhileADeliveryWaitsForTheShortcut() {
        auto shared = std::make_shared<Shared>();
        shared->window.appId = QStringLiteral("gedit");
        shared->hasWindow = true;
        shared->sensitive = Kivi::SensitiveFocus::Clear;
        shared->shortcutHeld = true;
        auto desk = desktop(shared);
        Delivery delivery;
        delivery.text = QStringLiteral("first");
        bool delivered = false;
        desk->deliver(delivery, [&](const DeliveryResult &) { delivered = true; });
        QObject context;
        bool looked = false;
        desk->focusedWindow(&context, [&](const std::optional<FocusedWindow> &) { looked = true; });
        QTRY_VERIFY_WITH_TIMEOUT(looked, 5000);
        QVERIFY(!delivered);
        shared->shortcutHeld = false;
        QTRY_VERIFY(delivered);
    }

    void quittingEndsAWaitForTheShortcut() {
        auto shared = std::make_shared<Shared>();
        shared->window.appId = QStringLiteral("gedit");
        shared->hasWindow = true;
        shared->sensitive = Kivi::SensitiveFocus::Clear;
        shared->shortcutHeld = true;
        auto desk = desktop(shared);
        Delivery delivery;
        delivery.text = QStringLiteral("first");
        desk->deliver(delivery, [](const DeliveryResult &) {});
        QElapsedTimer clock;
        clock.start();
        desk.reset();
        QVERIFY2(clock.elapsed() < 5000, qPrintable(QString::number(clock.elapsed())));
    }

    void destroyedContextDropsTheCallback() {
        auto shared = std::make_shared<Shared>();
        auto desk = desktop(shared);
        bool dropped = false;
        auto *gone = new QObject;
        desk->focusedWindow(gone, [&](const std::optional<FocusedWindow> &) { dropped = true; });
        QVERIFY(shared->entered.tryAcquire(1, 2000));
        delete gone;
        QCoreApplication::processEvents();

        QObject live;
        bool called = false;
        desk->focusedWindow(&live, [&](const std::optional<FocusedWindow> &) { called = true; });
        QTRY_VERIFY(called);
        QVERIFY(!dropped);
    }

    void deliverAndCopyAlwaysCallback() {
        auto shared = std::make_shared<Shared>();
        auto desk = desktop(shared);
        bool copied = false;
        bool copyOk = false;
        desk->copy(QStringLiteral("hello"), [&](bool ok) {
            copied = true;
            copyOk = ok;
            QCOMPARE(QThread::currentThread(), qApp->thread());
        });
        QVERIFY(!copied);
        QTRY_VERIFY(copied);
        QVERIFY(copyOk);
        QVERIFY(desk->wroteToClipboard(QStringLiteral("hello")));
        QVERIFY(!desk->wroteToClipboard(QStringLiteral("other")));

        bool delivered = false;
        Delivery delivery;
        delivery.text = QStringLiteral("there");
        delivery.targetIsKivi = true;
        desk->deliver(delivery, [&](const DeliveryResult &result) {
            delivered = true;
            QVERIFY(result.ok);
        });
        QVERIFY(!delivered);
        QTRY_VERIFY(delivered);
        QVERIFY(desk->wroteToClipboard(QStringLiteral("there")));
    }

    void watchSkipsEmptyText() {
        auto shared = std::make_shared<Shared>();
        auto desk = desktop(shared);
        QObject context;
        QStringList seen;
        QString failure;
        desk->watchClipboard(true, &context, [&](const QString &text, const Message &why) {
            if (!why.isEmpty())
                failure = why.english();
            else
                seen.append(text);
        });
        QTRY_VERIFY(static_cast<FakeClipboard *>(shared->clipboard)->watched());

        auto poke = [&](const QString &text) {
            QMetaObject::invokeMethod(shared->clipboard, [clip = shared->clipboard, shared, text] {
                shared->clipboardText = text;
                static_cast<FakeClipboard *>(clip)->pokeCopied();
            }, Qt::QueuedConnection);
        };
        poke(QStringLiteral("hello"));
        QTRY_COMPARE(seen, QStringList({QStringLiteral("hello")}));
        poke(QStringLiteral("  \n"));
        poke(QStringLiteral("world"));
        QTRY_COMPARE(seen, QStringList({QStringLiteral("hello"), QStringLiteral("world")}));

        Message why;
        why.source = QT_TRANSLATE_NOOP("Desktop", "Clipboard capture stopped. Turn it off and on to retry.");
        QMetaObject::invokeMethod(shared->clipboard, [clip = shared->clipboard, why] {
            static_cast<FakeClipboard *>(clip)->pokeFailed(why);
        }, Qt::QueuedConnection);
        QTRY_COMPARE(failure, QStringLiteral("Clipboard capture stopped. Turn it off and on to retry."));

        poke(QStringLiteral("later"));

        QString after;
        desk->watchClipboard(true, &context, [&](const QString &text, const Message &) { after = text; });
        poke(QStringLiteral("after"));
        QTRY_COMPARE(after, QStringLiteral("after"));
        QVERIFY(!seen.contains(QStringLiteral("later")));
        QVERIFY(!seen.contains(QStringLiteral("after")));
    }

    void statusRunsNowAndAfterAChange() {
        auto shared = std::make_shared<Shared>();
        shared->keysWhy = Message{QT_TRANSLATE_NOOP("Desktop", "Install wtype so Kivi can paste."), {}, {}};
        shared->keysAvailable = false;
        shared->hotkeyStatus.ok = true;
        shared->hotkeyStatus.detail = Message{QT_TRANSLATE_NOOP("Desktop", "Shortcuts are grabbed."), {}, {}};
        shared->hotkeyStatus.bindings = {QStringLiteral("bind = Right, exec, kivi")};
        auto desk = desktop(shared);

        QObject context;
        QList<QList<DesktopStatus>> updates;
        desk->status(&context, [&](const QList<DesktopStatus> &lines) { updates.append(lines); });
        QVERIFY(updates.isEmpty());
        QTRY_COMPARE(updates.size(), 1);
        QCOMPARE(updates.at(0).size(), 5);
        QCOMPARE(updates.at(0).at(0).job, QStringLiteral("focused window"));
        QCOMPARE(updates.at(0).at(1).job, QStringLiteral("pasting"));
        QCOMPARE(updates.at(0).at(2).job, QStringLiteral("clipboard"));
        QCOMPARE(updates.at(0).at(3).job, QStringLiteral("shortcuts"));
        QCOMPARE(updates.at(0).at(4).job, QStringLiteral("screen reading"));
        QVERIFY(!updates.at(0).at(1).ok);
        QCOMPARE(updates.at(0).at(1).detail.english(), QStringLiteral("Install wtype so Kivi can paste."));
        QVERIFY(updates.at(0).at(3).ok);
        QCOMPARE(updates.at(0).at(3).bindings, shared->hotkeyStatus.bindings);
        QVERIFY(shared->availableCalls > 0);
        QCOMPARE(shared->readyCalls, 0);

        shared->keysAvailable = true;
        shared->hotkeyStatus.ok = false;
        shared->hotkeyStatus.detail = Message::text(QStringLiteral("bind these"));
        QMetaObject::invokeMethod(shared->hotkeys, [keys = shared->hotkeys] {
            static_cast<FakeHotkeys *>(keys)->pokeStatus();
        }, Qt::QueuedConnection);
        QTRY_COMPARE(updates.size(), 2);
        QVERIFY(updates.at(1).at(1).ok);
        QCOMPARE(updates.at(1).at(1).detail.english(), QStringLiteral("Kivi can paste into the focused window."));
        QCOMPARE(updates.at(1).at(3).detail.english(), QStringLiteral("bind these"));
        QCOMPARE(shared->readyCalls, 0);

        desk->requestAccess();
        QTRY_VERIFY(shared->keyRequestCalls == 1 && shared->hotkeyRequestCalls == 1);
        QCOMPARE(shared->readyCalls, 0);
    }

    // The first paste is when the desktop asks, so a refusal is first known then.
    void aRefusedPermissionShowsInTheStatus() {
        auto shared = std::make_shared<Shared>();
        auto desk = desktop(shared);
        QObject context;
        QList<QList<DesktopStatus>> updates;
        desk->status(&context, [&](const QList<DesktopStatus> &lines) { updates.append(lines); });
        QTRY_COMPARE(updates.size(), 1);
        QVERIFY(updates.at(0).at(1).ok);

        shared->keysAvailable = false;
        shared->keysWhy = Message{
            QT_TRANSLATE_NOOP("Desktop", "Kivi isn't allowed to control the keyboard, so it can't paste."), {}, {}};
        Delivery delivery;
        delivery.text = QStringLiteral("there");
        desk->deliver(delivery, [](const DeliveryResult &) {});
        QTRY_COMPARE(updates.size(), 2);
        QVERIFY(!updates.at(1).at(1).ok);
        QCOMPARE(updates.at(1).at(1).detail.english(),
                 QStringLiteral("Kivi isn't allowed to control the keyboard, so it can't paste."));
    }

    void missingBackendRefusesWithoutCrashing() {
        auto desk = Desktop::create([] { return Backends{}; });
        QObject context;
        QList<DesktopStatus> lines;
        desk->status(&context, [&](const QList<DesktopStatus> &status) { lines = status; });
        QTRY_COMPARE(lines.size(), 5);
        QVERIFY(!lines.at(0).ok);
        QCOMPARE(lines.at(0).detail.english(), QStringLiteral("Kivi can't see which app is focused."));
        QVERIFY(!lines.at(1).ok);
        QCOMPARE(lines.at(1).detail.english(), QStringLiteral("Copied. Press Ctrl+V."));
        QVERIFY(!lines.at(2).ok);
        QVERIFY(!lines.at(4).ok);

        bool called = false;
        desk->focusedWindow(&context, [&](const std::optional<FocusedWindow> &window) {
            called = true;
            QVERIFY(!window);
        });
        QTRY_VERIFY(called);
        called = false;
        desk->copy(QStringLiteral("x"), [&](bool ok) {
            called = true;
            QVERIFY(!ok);
        });
        QTRY_VERIFY(called);
    }

    void selectionNeverCopiesFromATerminalOrASecret() {
        auto shared = std::make_shared<Shared>();
        shared->window.appId = QStringLiteral("gedit");
        shared->window.id = QStringLiteral("1");
        shared->selection.text = QStringLiteral("from-tree");
        auto desk = desktop(shared);
        QObject context;
        Selection got;
        desk->selection(shared->window, &context, [&](const Selection &selection) { got = selection; });
        QTRY_COMPARE(got.text, QStringLiteral("from-tree"));
        QCOMPARE(shared->keyCopyCalls, 0);
        QCOMPARE(shared->selectionBudget, Kivi::kTimings.desktop.selectedText);

        shared->selection = {};
        shared->window.appId = QStringLiteral("foot");
        desk->selection(shared->window, &context, [&](const Selection &selection) { got = selection; });
        QTRY_VERIFY(got.text.isEmpty());
        QCOMPARE(shared->keyCopyCalls, 0);

        shared->window.appId = QStringLiteral("gedit");
        shared->clipboardText = QStringLiteral("from-keys");
        shared->copyOk = true;
        desk->selection(shared->window, &context, [&](const Selection &selection) { got = selection; });
        QTRY_COMPARE(got.text, QStringLiteral("from-keys"));
        QCOMPARE(shared->keyCopyCalls, 1);

        shared->field.secure = true;
        shared->selection.text = QStringLiteral("password");
        desk->selection(shared->window, &context, [&](const Selection &selection) { got = selection; });
        QTRY_VERIFY(got.sensitive);
        QVERIFY(got.text.isEmpty());
    }

    void copyProbeRefusesAnUnsafeWindow() {
        auto shared = std::make_shared<Shared>();
        shared->window = {QStringLiteral("gedit"), QStringLiteral("notes"), QStringLiteral("1"), 7};
        shared->clipboardText = QStringLiteral("line");
        auto desk = desktop(shared);
        QObject context;
        CopyProbe probe;
        desk->copyProbe(shared->window, &context, [&](const CopyProbe &result) { probe = result; });
        QTRY_COMPARE(probe.outcome, CopyProbe::Text);
        QCOMPARE(probe.text, QStringLiteral("line"));

        FocusedWindow other = shared->window;
        other.id = QStringLiteral("2");
        const int copies = shared->keyCopyCalls;
        desk->copyProbe(other, &context, [&](const CopyProbe &result) { probe = result; });
        QTRY_COMPARE(probe.outcome, CopyProbe::Unknown);
        QCOMPARE(shared->keyCopyCalls, copies);

        FocusedWindow vault = shared->window;
        vault.appId = QStringLiteral("keepassxc");
        desk->copyProbe(vault, &context, [&](const CopyProbe &result) { probe = result; });
        QTRY_COMPARE(probe.outcome, CopyProbe::Unknown);
        QCOMPARE(shared->keyCopyCalls, copies);

        shared->field.secure = true;
        desk->copyProbe(shared->window, &context, [&](const CopyProbe &result) { probe = result; });
        QTRY_COMPARE(probe.outcome, CopyProbe::Unknown);
        QCOMPARE(shared->keyCopyCalls, copies);
    }

    void fieldCallsUseTheTimingsBudget() {
        auto shared = std::make_shared<Shared>();
        shared->field.answered = true;
        shared->field.id = QStringLiteral("box");
        shared->selectOk = true;
        auto desk = desktop(shared);
        QObject context;
        FieldState field;
        desk->focusedField(std::nullopt, &context, [&](const FieldState &state) { field = state; });
        QTRY_VERIFY(field.answered);
        QCOMPARE(shared->lastBudget, Kivi::kTimings.desktop.selectedText);

        bool selected = false;
        desk->selectText(std::nullopt, QStringLiteral("box"), 2, 4, &context, [&](bool ok) { selected = ok; });
        QTRY_VERIFY(selected);
        QCOMPARE(shared->lastFieldId, QStringLiteral("box"));
        QCOMPARE(shared->lastStart, 2);
        QCOMPARE(shared->lastLength, 4);
        QCOMPARE(shared->lastBudget, Kivi::kTimings.desktop.selectedText);

        Kivi::SensitiveFocus focus = Kivi::SensitiveFocus::Sensitive;
        desk->sensitivity(std::nullopt, 40, &context, [&](Kivi::SensitiveFocus result) { focus = result; });
        QTRY_COMPARE(focus, Kivi::SensitiveFocus::Clear);
        QCOMPARE(shared->lastBudget, 40);
    }

    void hotkeyEventsStopWithTheContext() {
        auto shared = std::make_shared<Shared>();
        auto desk = desktop(shared);
        auto *context = new QObject;
        int presses = 0;
        desk->watchHotkeys(context, [&](const HotkeyEvent &) { ++presses; });
        HotkeyEvent event;
        event.pressed = true;
        QMetaObject::invokeMethod(shared->hotkeys, [keys = shared->hotkeys, event] {
            static_cast<FakeHotkeys *>(keys)->poke(event);
        }, Qt::QueuedConnection);
        QTRY_COMPARE(presses, 1);
        delete context;
        QMetaObject::invokeMethod(shared->hotkeys, [keys = shared->hotkeys, event] {
            static_cast<FakeHotkeys *>(keys)->poke(event);
        }, Qt::QueuedConnection);
        QTest::qWait(50);
        QCOMPARE(presses, 1);
    }

    void targetHelpersMatchTodaysRules() {
        auto desk = Desktop::create([] { return Backends{}; });
        FocusedWindow window;
        window.appId = QStringLiteral("foot");
        QVERIFY(desk->isTerminal(window));
        window.appId = QStringLiteral("keepassxc");
        QVERIFY(desk->isSensitive(window));
        window.appId = QStringLiteral("kivi");
        QVERIFY(desk->isKivi(window));
        window.appId = QStringLiteral("gedit");
        QVERIFY(!desk->isTerminal(window));
        QVERIFY(!desk->isSensitive(window));
        QVERIFY(!desk->isKivi(window));
    }

    void previewsMatchTheCliBytes() {
        auto shared = std::make_shared<Shared>();
        shared->window.appId = QStringLiteral("gedit");
        shared->window.title = QStringLiteral("notes");
        shared->window.pid = 9;
        shared->selection.text = QStringLiteral("hello");
        shared->screen.hasFocusedField = true;
        shared->screen.focusedField.appBundleId = QStringLiteral("telegram");
        shared->screen.focusedField.value = QStringLiteral("hello world");
        shared->screen.selectedText = QStringLiteral("hello");
        auto desk = desktop(shared);

        QJsonObject selected;
        selected.insert(QStringLiteral("app"), QStringLiteral("gedit"));
        selected.insert(QStringLiteral("selected"), QStringLiteral("hello"));
        const QByteArray selectionBytes = selectionPreview(*desk);
        QCOMPARE(selectionBytes, QJsonDocument(selected).toJson(QJsonDocument::Indented));
        QVERIFY(selectionBytes.endsWith('\n'));
        QCOMPARE(selectionBytes.indexOf("\"app\""), selectionBytes.indexOf("\"selected\"") > 0
                                                        ? selectionBytes.indexOf("\"app\"")
                                                        : -1);

        const QByteArray contextBytes = contextPreview(
            {QStringLiteral("--context-preview"), QStringLiteral("telegram"), QStringLiteral("Chat"), QStringLiteral("42")},
            *desk);
        Kivi::ScreenContext expected = shared->screen;
        QCOMPARE(contextBytes, QJsonDocument(Kivi::screenContextJson(expected)).toJson(QJsonDocument::Indented));
        QVERIFY(shared->lastAsked);
        QCOMPARE(shared->lastAsked->appId, QStringLiteral("telegram"));
        QCOMPARE(shared->lastAsked->title, QStringLiteral("Chat"));
        QCOMPARE(shared->lastAsked->pid, 42);
        QCOMPARE(shared->lastBudget, Kivi::kTimings.desktop.screenContext);

        contextPreview({QStringLiteral("--context-preview")}, *desk);
        QVERIFY(shared->lastAsked);
        QCOMPARE(shared->lastAsked->appId, QStringLiteral("gedit"));
        QCOMPARE(shared->lastAsked->pid, 9);
    }
};

QTEST_GUILESS_MAIN(DesktopPortTests)
#include "desktop_port_tests.moc"
