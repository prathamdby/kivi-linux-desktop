#include "support/portal_rig.h"

#include "core/types.h"
#include "desktop/paste.h"

#include <QApplication>
#include <QSignalSpy>
#include <QTest>

using namespace Qt::StringLiterals;

namespace {

int sessionCloses(const support::FakePortal &portal) {
    int found = 0;
    for (const support::FakePortal::Call &call : portal.calls) {
        if (call.member == u"Close"_s && call.interface == support::kSession)
            ++found;
    }
    return found;
}

bool transferSettled(const support::FakePortal &portal, uint serial) {
    const support::FakePortal::Transfer done = portal.transfer(serial);
    return done.eof && done.writeDone;
}

class PortalClipboardTests : public QObject {
    Q_OBJECT

private slots:
    void initTestCase() {
        QString error;
        QVERIFY2(rig.start(&error), qPrintable(error));
    }
    void cleanupTestCase() { rig.stop(); }
    void init() {
        qunsetenv("XDG_CURRENT_DESKTOP");
        QVERIFY(support::waitUntil([this] { return rig.portal.readersDone(); },
                                   Kivi::kTimings.desktop.ownClipboardWrite));
        QVERIFY(rig.portal.prepare());
    }

    void savesOwnsRestoresAndTransfersClipboard();
    void restoresEverySavedFormat();
    void ignoresOurOwnCopyAndPasswordHints();
    void readsGnomeStructWrappedMimeTypes();
    void forgetsSessionClosedByTheDesktop();
    void closesIdleSessionUnlessKdeOrOwningClipboard();
    void finishesClipboardTransferBeforeWriteDone();
    void failedWriteIsNotAConfirmedPaste();

private:
    bool idlePasses() {
        QTimer timer;
        timer.setSingleShot(true);
        QSignalSpy fired(&timer, &QTimer::timeout);
        const int budget = support::kPortalIdleMs + Kivi::kTimings.ipc.reply;
        timer.start(budget);
        return fired.wait(budget + Kivi::kTimings.ipc.reply);
    }

    support::PortalRig rig;
};

void PortalClipboardTests::savesOwnsRestoresAndTransfersClipboard() {
    auto backends = rig.openBackends();
    QVERIFY(backends.keys->ready(nullptr));
    auto *clipboard = backends.clipboard.get();
    const auto unknown = clipboard->save();
    QVERIFY(!unknown.complete);
    QVERIFY(unknown.formats.isEmpty());

    const QByteArray png("\x89PNG\xff\xfe", 6);
    rig.portal.offeredMimes = {u"image/png"_s, u"text/plain;charset=utf-8"_s};
    rig.portal.offeredBytes.insert(u"image/png"_s, png);
    rig.portal.offeredBytes.insert(u"text/plain;charset=utf-8"_s, "transcript");
    rig.portal.emitOwner(rig.portal.offeredMimes, false, false);
    QTRY_VERIFY(clipboard->save().complete);
    const auto saved = clipboard->save();
    QVERIFY(saved.complete);
    QCOMPARE(saved.formats.size(), 2);
    QCOMPARE(saved.formats.at(0).data, png);
    QCOMPARE(saved.formats.at(1).data, QByteArray("transcript"));
    QCOMPARE(clipboard->text(), u"transcript"_s);
    QVERIFY(clipboard->own({{u"text/plain;charset=utf-8"_s, "replacement"}, {u"text/html"_s, "<b>t</b>"}}));
    QVERIFY(clipboard->owns());
    QCOMPARE(clipboard->text(), u"replacement"_s);
    const QVariantMap owned = support::mapAt(rig.portal.callAt(u"SetSelection"_s).arguments, 1);
    QCOMPARE(owned.value(u"mime_types"_s).toStringList(),
             QStringList({u"text/plain;charset=utf-8"_s, u"text/html"_s}));

    const quint64 before = clipboard->requests();
    rig.portal.emitTransfer(u"text/plain;charset=utf-8"_s, 7);
    QTRY_VERIFY(transferSettled(rig.portal, 7));
    QCOMPARE(rig.portal.transfer(7).bytes, QByteArray("replacement"));
    QVERIFY(rig.portal.transfer(7).success);
    QCOMPARE(clipboard->requests(), before + 1);

    rig.portal.emitTransfer(u"text/html"_s, 8);
    QTRY_VERIFY(transferSettled(rig.portal, 8));
    QCOMPARE(rig.portal.transfer(8).bytes, QByteArray("<b>t</b>"));
    QCOMPARE(clipboard->requests(), before + 1);
    QVERIFY(clipboard->reportsRequests());
}

void PortalClipboardTests::restoresEverySavedFormat() {
    auto backends = rig.openBackends();
    QVERIFY(backends.keys->ready(nullptr));
    const QByteArray png("\x89PNG\xff\xfe", 6);
    rig.portal.offeredMimes = {u"image/png"_s, u"text/plain;charset=utf-8"_s};
    rig.portal.offeredBytes.insert(u"image/png"_s, png);
    rig.portal.offeredBytes.insert(u"text/plain;charset=utf-8"_s, "transcript");
    rig.portal.emitOwner(rig.portal.offeredMimes, false, false);
    QTRY_VERIFY(backends.clipboard->save().complete);
    const auto saved = backends.clipboard->save();
    const quint64 before = backends.clipboard->requests();
    QVERIFY(backends.clipboard->own(saved.formats));
    const int lastSelection = rig.portal.count(u"SetSelection"_s) - 1;
    QCOMPARE(support::mapAt(rig.portal.callAt(u"SetSelection"_s, lastSelection).arguments, 1)
                 .value(u"mime_types"_s)
                 .toStringList(),
             rig.portal.offeredMimes);
    rig.portal.emitTransfer(u"image/png"_s, 9);
    QTRY_VERIFY(transferSettled(rig.portal, 9));
    QCOMPARE(rig.portal.transfer(9).bytes, png);
    QCOMPARE(backends.clipboard->requests(), before);
}

void PortalClipboardTests::ignoresOurOwnCopyAndPasswordHints() {
    auto backends = rig.openBackends();
    QVERIFY(backends.keys->ready(nullptr));
    auto *clipboard = backends.clipboard.get();
    QVERIFY(clipboard->own({{u"text/plain;charset=utf-8"_s, "held"}}));
    QSignalSpy copied(clipboard, &kivi::desktop::Clipboard::copied);
    rig.portal.emitOwner({u"text/plain;charset=utf-8"_s}, true, false);
    QVERIFY(!copied.wait(Kivi::kTimings.desktop.pasteSettle));
    QVERIFY(clipboard->owns());

    rig.portal.emitOwner({u"text/plain;charset=utf-8"_s}, false, false);
    QTRY_COMPARE(copied.count(), 1);
    QVERIFY(!clipboard->owns());

    QVERIFY(clipboard->own({{u"text/plain;charset=utf-8"_s, "again"}}));
    QSignalSpy secrets(clipboard, &kivi::desktop::Clipboard::copied);
    rig.portal.emitOwner({u"text/plain"_s, u"x-kde-passwordManagerHint"_s}, false, false);
    QVERIFY(!secrets.wait(Kivi::kTimings.desktop.pasteSettle));
    QVERIFY(!clipboard->owns());
}

void PortalClipboardTests::readsGnomeStructWrappedMimeTypes() {
    auto backends = rig.openBackends();
    QVERIFY(backends.keys->ready(nullptr));
    rig.portal.offeredBytes.insert(u"text/plain;charset=utf-8"_s, "wrapped");
    rig.portal.emitOwner({u"text/plain;charset=utf-8"_s}, false, true);
    QTRY_VERIFY(backends.clipboard->save().complete);
    const auto saved = backends.clipboard->save();
    QVERIFY2(saved.complete, qPrintable(rig.portal.methods()));
    QCOMPARE(saved.formats.size(), 1);
    QCOMPARE(saved.formats.at(0).mime, u"text/plain;charset=utf-8"_s);
    QCOMPARE(saved.formats.at(0).data, QByteArray("wrapped"));
}

void PortalClipboardTests::forgetsSessionClosedByTheDesktop() {
    auto backends = rig.openBackends();
    QVERIFY(backends.keys->ready(nullptr));
    QVERIFY(backends.clipboard->own({{u"text/plain;charset=utf-8"_s, "held"}}));
    const int sessions = rig.portal.count(u"CreateSession"_s);
    const QString first = rig.portal.sessionPath;
    rig.portal.emitClosed();
    QTRY_VERIFY(!backends.clipboard->owns());
    QVERIFY(backends.keys->ready(nullptr));
    QCOMPARE(rig.portal.count(u"CreateSession"_s), sessions + 1);
    QVERIFY(rig.portal.sessionPath != first);
}

void PortalClipboardTests::closesIdleSessionUnlessKdeOrOwningClipboard() {
    qputenv("XDG_CURRENT_DESKTOP", "GNOME");
    auto backends = rig.openBackends();
    QVERIFY(backends.keys->ready(nullptr));
    const int before = sessionCloses(rig.portal);
    QTRY_VERIFY_WITH_TIMEOUT(sessionCloses(rig.portal) > before,
                             support::kPortalIdleMs + Kivi::kTimings.ipc.reply);

    qputenv("XDG_CURRENT_DESKTOP", "KDE");
    rig.portal.calls.clear();
    backends = rig.openBackends();
    QVERIFY(backends.keys->ready(nullptr));
    QVERIFY(idlePasses());
    QCOMPARE(sessionCloses(rig.portal), 0);

    qputenv("XDG_CURRENT_DESKTOP", "GNOME");
    rig.portal.calls.clear();
    backends = rig.openBackends();
    QVERIFY(backends.clipboard->own({{u"text/plain;charset=utf-8"_s, "stay"}}));
    rig.portal.calls.clear();
    QVERIFY(idlePasses());
    QCOMPARE(sessionCloses(rig.portal), 0);

    rig.portal.restoreToken.clear();
    rig.portal.calls.clear();
    backends = rig.openBackends();
    QVERIFY(backends.keys->ready(nullptr));
    rig.portal.calls.clear();
    QVERIFY(idlePasses());
    QCOMPARE(sessionCloses(rig.portal), 0);
}

void PortalClipboardTests::finishesClipboardTransferBeforeWriteDone() {
    auto backends = rig.openBackends();
    QVERIFY(backends.keys->ready(nullptr));
    const QByteArray payload(64 * 1024, 'v');
    QVERIFY(backends.clipboard->own({{u"text/plain;charset=utf-8"_s, payload}}));
    rig.portal.readDelayMs = support::kPortalTransferDelayMs;
    rig.portal.emitTransfer(u"text/plain;charset=utf-8"_s, 11);
    QTRY_VERIFY_WITH_TIMEOUT(transferSettled(rig.portal, 11), Kivi::kTimings.desktop.ownClipboardWrite);
    const support::FakePortal::Transfer done = rig.portal.transfer(11);
    QCOMPARE(done.bytes, payload);
    QVERIFY(done.success);
    // WriteDone means the bytes are written and the fd is closed.
    QVERIFY2(!done.writeDoneBeforeEof,
             "SelectionWriteDone ran before the clipboard bytes were written and the write end closed");
}

class PortalKeys : public kivi::desktop::KeySender {
public:
    bool ready(Message *) override { return true; }
    bool paste(const std::optional<FocusedWindow> &, bool) override {
        if (onPaste)
            onPaste();
        return true;
    }
    bool copy(const FocusedWindow &, bool) override { return false; }
    bool pressReturn(const FocusedWindow &) override { return false; }
    std::function<void()> onPaste;
};

class PortalWindows : public kivi::desktop::WindowTracker {
public:
    std::optional<FocusedWindow> current() override { return shown; }
    kivi::desktop::Identity identity() const override { return kivi::desktop::Identity::Full; }
    std::optional<FocusedWindow> shown;
};

class PortalReader : public kivi::desktop::AccessibilityReader {
public:
    Kivi::SensitiveFocus sensitivity(const std::optional<FocusedWindow> &, int) override {
        return Kivi::SensitiveFocus::Clear;
    }
    Selection selection(const std::optional<FocusedWindow> &, int) override { return {}; }
    Kivi::ScreenContext screenContext(const std::optional<FocusedWindow> &, int) override { return {}; }
    FieldState focusedField(const std::optional<FocusedWindow> &, int) override { return {}; }
    bool selectText(const std::optional<FocusedWindow> &, const QString &, int, int, int) override { return false; }
    std::optional<FocusedWindow> activeWindow(int) override { return std::nullopt; }
};

kivi::desktop::PasteTimings quickPaste() {
    kivi::desktop::PasteTimings timings;
    timings.sensitiveFocus = 20;
    timings.readersQuiet = 1;
    timings.readersMax = 20;
    timings.keyRelease = 20;
    timings.shortcutHeld = 20;
    timings.confirm = 1000;
    timings.modifierRelease = 1;
    timings.settle = 1;
    return timings;
}

} // namespace

void PortalClipboardTests::failedWriteIsNotAConfirmedPaste() {
    rig.portal.closeReadUnread = true;
    auto backends = rig.openBackends();
    QVERIFY(backends.keys->ready(nullptr));
    auto *clipboard = backends.clipboard.get();
    const QString previous = u"previous"_s;
    const QString transcript = u"transcript"_s;
    rig.portal.offeredMimes = {u"text/plain;charset=utf-8"_s};
    rig.portal.offeredBytes.insert(u"text/plain;charset=utf-8"_s, previous.toUtf8());
    rig.portal.emitOwner(rig.portal.offeredMimes, false, false);
    QTRY_VERIFY(clipboard->save().complete);

    FocusedWindow shown;
    shown.appId = u"firefox"_s;
    shown.title = u"Chat"_s;
    shown.id = u"0xabc"_s;
    shown.pid = 4242;
    PortalWindows windows;
    windows.shown = shown;
    PortalReader reader;
    PortalKeys keys;
    keys.onPaste = [this] { rig.portal.emitTransfer(u"text/plain;charset=utf-8"_s, 4); };
    kivi::desktop::Paster paster(*clipboard, keys, windows, reader, quickPaste());

    Delivery delivery;
    delivery.text = transcript;
    delivery.target = shown;
    delivery.requireSameWindow = true;
    const DeliveryResult result = paster.deliver(delivery);

    QVERIFY2(!rig.portal.transfer(4).success, "portal write did not fail");
    QCOMPARE(result.ok, false);
    QCOMPARE(clipboard->text(), transcript);
}

int main(int argc, char **argv) {
    QTemporaryDir home;
    if (!support::preparePrivateHome(home))
        return 2;
    QApplication app(argc, argv);
    support::nameTheApplication();
    PortalClipboardTests tests;
    return QTest::qExec(&tests, argc, argv);
}

#include "desktop_portal_clipboard_tests.moc"
