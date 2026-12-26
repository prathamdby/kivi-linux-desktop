// What happens on the desktop while a delivery is under way: copies, late reads,
// focus moves and held keys. Fakes throughout.
#include "desktop/paste.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QTest>
#include <QTimer>

using namespace kivi::desktop;

namespace {

FocusedWindow window(const char *app = "firefox", const char *title = "Chat", const char *id = "0xabc",
                     qint64 pid = 4242) {
    return FocusedWindow{QString::fromLatin1(app), QString::fromLatin1(title), QString::fromLatin1(id), pid};
}

// The clipboard as the whole desktop sees it: Kivi's content, or what the person copied.
class FakeClipboard : public Clipboard {
public:
    ClipboardContent save() override { return {textFormats(person), true}; }
    bool own(const Formats &formats) override {
        owned = formats;
        owner = true;
        return true;
    }
    bool clear() override {
        owner = false;
        person.clear();
        return true;
    }
    bool owns() override { return owner; }
    bool reportsRequests() const override { return true; }
    quint64 requests() const override { return count; }
    std::optional<QString> text() override { return content(); }
    void setWatched(bool) override {}

    // What an app pasting right now would receive.
    QString content() const {
        if (owner)
            return owned.isEmpty() ? QString() : QString::fromUtf8(owned.first().data);
        return person;
    }
    void personCopies(const QString &text) {
        owner = false;
        person = text;
    }
    // Any client asking for the text: the app, a manager, XWayland.
    void read() {
        if (owner)
            ++count;
    }

    QString person = QStringLiteral("previous");
    Formats owned;
    bool owner = false;
    quint64 count = 0;
};

class FakeKeys : public KeySender {
public:
    bool ready(Message *) override { return true; }
    bool paste(const std::optional<FocusedWindow> &, bool) override {
        ++pastes;
        if (onPaste)
            onPaste();
        return true;
    }
    bool copy(const FocusedWindow &, bool) override {
        ++copies;
        return true;
    }
    bool pressReturn(const FocusedWindow &) override {
        ++returns;
        modifiersAtReturn = modifiers;
        return true;
    }
    std::optional<bool> modifiersHeld() override { return modifiers; }

    std::function<void()> onPaste;
    bool modifiers = false;
    bool modifiersAtReturn = false;
    int pastes = 0;
    int copies = 0;
    int returns = 0;
};

class SteadyWindows : public WindowTracker {
public:
    std::optional<FocusedWindow> current() override { return shown; }
    Identity identity() const override { return Identity::Full; }
    std::optional<FocusedWindow> shown = window();
};

class ScriptedReader : public AccessibilityReader {
public:
    Kivi::SensitiveFocus sensitivity(const std::optional<FocusedWindow> &, int) override {
        if (onProbe)
            onProbe(++probes);
        return Kivi::SensitiveFocus::Clear;
    }
    Selection selection(const std::optional<FocusedWindow> &, int) override { return {}; }
    Kivi::ScreenContext screenContext(const std::optional<FocusedWindow> &, int) override { return {}; }
    FieldState focusedField(const std::optional<FocusedWindow> &, int) override { return {}; }
    bool selectText(const std::optional<FocusedWindow> &, const QString &, int, int, int) override { return false; }
    std::optional<FocusedWindow> activeWindow(int) override { return std::nullopt; }

    std::function<void(int)> onProbe;
    int probes = 0;
};

struct Rig {
    FakeClipboard clipboard;
    FakeKeys keys;
    SteadyWindows windows;
    ScriptedReader reader;
    Paster paster{clipboard, keys, windows, reader}; // the shipped timings
};

Delivery dictation(const QString &text, bool enter, const FocusedWindow &target = window()) {
    Delivery delivery;
    delivery.text = text;
    delivery.target = target;
    delivery.pressReturn = enter;
    return delivery;
}

} // namespace

class PasteTimingTests : public QObject {
    Q_OBJECT

private slots:
    void aCopyMadeWhileTheDeliveryWaitsIsNeitherPastedNorLost() {
        Rig rig;
        QElapsedTimer clock;
        clock.start();
        bool copied = false;
        rig.paster.setHotkeyHeld([&] {
            if (!copied && clock.elapsed() > 100) {
                copied = true;
                rig.clipboard.personCopies(QStringLiteral("person's new copy"));
            }
            return clock.elapsed() < 300;
        });
        QString pasted;
        rig.keys.onPaste = [&] {
            pasted = rig.clipboard.content();
            rig.clipboard.read();
        };
        const DeliveryResult result = rig.paster.deliver(dictation(QStringLiteral("transcript"), false));
        qInfo() << "app received" << pasted << "| clipboard afterwards" << rig.clipboard.content() << "|"
                << result.error.english();
        QVERIFY2(pasted.isEmpty() || pasted == QLatin1String("transcript"), qPrintable("pasted " + pasted));
        QCOMPARE(rig.clipboard.content(), QStringLiteral("person's new copy"));
    }

    void aCopyMadeAfterTheShortcutSurvivesAnUnconfirmedPaste() {
        Rig rig;
        rig.keys.onPaste = [&] {
            QTimer::singleShot(500, this, [&] { rig.clipboard.personCopies(QStringLiteral("person's new copy")); });
        };
        rig.paster.deliver(dictation(QStringLiteral("transcript"), false));
        QCOMPARE(rig.clipboard.content(), QStringLiteral("person's new copy"));
    }

    // A clipboard manager reads just after the chord; the app is busy a little longer.
    void aManagersReadIsNotTheAppsRead_data() {
        QTest::addColumn<bool>("enter");
        QTest::addColumn<int>("appReadsAfter");
        QTest::newRow("plain, app 250 ms later") << false << 250;
        QTest::newRow("voice send, app 500 ms later") << true << 500;
    }
    void aManagersReadIsNotTheAppsRead() {
        QFETCH(bool, enter);
        QFETCH(int, appReadsAfter);
        Rig rig;
        QString appGot;
        rig.keys.onPaste = [&] {
            QTimer::singleShot(10, this, [&] { rig.clipboard.read(); }); // not the app
            QTimer::singleShot(appReadsAfter, this, [&] {
                appGot = rig.clipboard.content();
                rig.clipboard.read();
            });
        };
        const DeliveryResult result = rig.paster.deliver(dictation(QStringLiteral("transcript"), enter));
        QTRY_VERIFY(!appGot.isNull());
        qInfo() << "ok" << result.ok << "submitted" << result.submitted << "app received" << appGot;
        QCOMPARE(appGot, QStringLiteral("transcript"));
    }

    // The field check before the keys takes up to 300 ms.
    void focusThatMovesWhileTheFieldIsCheckedGetsNothing_data() {
        QTest::addColumn<int>("probe");
        QTest::addColumn<bool>("beforeEnter");
        QTest::newRow("during the check before the paste") << 2 << false;
        QTest::newRow("during the check before Enter") << 3 << true;
    }
    void focusThatMovesWhileTheFieldIsCheckedGetsNothing() {
        QFETCH(int, probe);
        QFETCH(bool, beforeEnter);
        Rig rig;
        rig.reader.onProbe = [&](int number) {
            if (number == probe)
                rig.windows.shown = window("slack", "Boss", "0xdef", 7);
        };
        QString pastedInto, enteredInto;
        rig.keys.onPaste = [&] {
            pastedInto = rig.windows.shown->appId;
            rig.clipboard.read();
        };
        rig.paster.deliver(dictation(QStringLiteral("transcript"), true));
        if (rig.keys.returns)
            enteredInto = rig.windows.shown->appId;
        qInfo() << "pasted into" << pastedInto << "| Enter into" << enteredInto;
        if (beforeEnter)
            QCOMPARE(rig.keys.returns, 0);
        else
            QCOMPARE(rig.keys.pastes, 0);
    }

    void anotherWindowOfTheSameAppGetsNothing() {
        Rig rig;
        rig.windows.shown = window("firefox", "Reply to everyone", "0xdef", 4242);
        rig.keys.onPaste = [&] { rig.clipboard.read(); };
        const DeliveryResult result = rig.paster.deliver(dictation(QStringLiteral("transcript"), false));
        qInfo() << "ok" << result.ok << result.error.english();
        QCOMPARE(rig.keys.pastes, 0);
    }

    void enterWaitsForHeldModifiers() {
        Rig rig;
        rig.keys.onPaste = [&] {
            rig.clipboard.read();
            rig.keys.modifiers = true; // Kivi's shortcut pressed again for the next dictation
        };
        rig.paster.deliver(dictation(QStringLiteral("transcript"), true));
        qInfo() << "returns" << rig.keys.returns << "with a modifier down" << rig.keys.modifiersAtReturn;
        QVERIFY(!rig.keys.modifiersAtReturn);
    }

    void aTerminalKiviDoesNotKnowGetsNoEnter_data() {
        QTest::addColumn<QString>("app");
        for (const char *app : {"dev.warp.Warp", "rio", "contour", "org.contourterminal.Contour", "cool-retro-term",
                                "Hyper", "Waveterm"})
            QTest::newRow(app) << QString::fromLatin1(app);
    }
    void aTerminalKiviDoesNotKnowGetsNoEnter() {
        QFETCH(QString, app);
        Rig rig;
        FocusedWindow terminal = window("x", "shell");
        terminal.appId = app;
        rig.windows.shown = terminal;
        rig.keys.onPaste = [&] { rig.clipboard.read(); };
        rig.paster.deliver(dictation(QStringLiteral("rm -rf build"), true, terminal));
        QCOMPARE(rig.keys.returns, 0);
    }
};

QTEST_GUILESS_MAIN(PasteTimingTests)

#include "desktop_paste_timing_tests.moc"
