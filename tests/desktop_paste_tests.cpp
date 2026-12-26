// Paster, with fakes for the clipboard, keys, windows and accessibility.
#include "desktop/paste.h"
#include "desktop/targets.h"
#include "desktop/wayland/wl_clipboard.h"

#include "support/files.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QTest>

using namespace kivi::desktop;

namespace {

FocusedWindow window(const char *app = "firefox", const char *title = "Chat", const char *id = "0xabc",
                     qint64 pid = 4242) {
    FocusedWindow out;
    out.appId = QString::fromLatin1(app);
    out.title = QString::fromLatin1(title);
    out.id = QString::fromLatin1(id);
    out.pid = pid;
    return out;
}

QString english(const DeliveryResult &result) { return result.error.english(); }

PasteTimings fast() {
    PasteTimings timings;
    timings.sensitiveFocus = 20;
    timings.readersQuiet = 1;
    timings.readersMax = 20;
    timings.keyRelease = 40;
    timings.shortcutHeld = 200;
    timings.confirm = 50;
    timings.modifierRelease = 5;
    timings.settle = 5;
    timings.restoreDelay = 0;
    timings.lateCopy = 20;
    return timings;
}

class FakeClipboard : public Clipboard {
public:
    ClipboardContent save() override {
        ++saves;
        return saved;
    }
    bool own(const Formats &formats) override {
        ++ownCount;
        lastOwned = formats;
        if (onOwn)
            onOwn();
        if (!ownOk)
            return false;
        owned = formats;
        owner = true;
        if (managerReads)
            ++requestCount;
        return true;
    }
    bool clear() override {
        ++clears;
        owner = false;
        owned.clear();
        return true;
    }
    bool owns() override { return owner; }
    bool reportsRequests() const override { return reportRequests; }
    quint64 requests() const override { return requestCount; }
    std::optional<QString> text() override { return currentText; }
    void setWatched(bool on) override { watched = on; }

    void readByApp() { ++requestCount; }
    void steal() { owner = false; }

    ClipboardContent saved{{}, true};
    Formats owned;
    Formats lastOwned;
    std::optional<QString> currentText;
    std::function<void()> onOwn;
    bool owner = false;
    bool ownOk = true;
    bool reportRequests = true;
    bool managerReads = false;
    bool watched = false;
    quint64 requestCount = 0;
    int saves = 0;
    int ownCount = 0;
    int clears = 0;
};

class FakeKeys : public KeySender {
public:
    bool ready(Message *why) override {
        ++readyCalls;
        if (!isReady && why)
            why->source = "keys unavailable";
        return isReady;
    }
    bool paste(const std::optional<FocusedWindow> &, bool terminal) override {
        pastes.append(terminal);
        if (onPaste)
            onPaste();
        return pasteOk;
    }
    bool copy(const FocusedWindow &, bool terminal) override {
        copies.append(terminal);
        if (copyOk && onCopy)
            onCopy();
        return copyOk;
    }
    bool pressReturn(const FocusedWindow &) override {
        ++returns;
        return returnOk;
    }
    void releaseModifiers() override {
        ++releases;
        if (releasable)
            modifiers = false;
    }
    bool replacesHeldModifiers() const override { return replaces; }
    std::optional<bool> modifiersHeld() override {
        if (heldFor > 0) {
            --heldFor;
            return true;
        }
        return modifiers;
    }

    bool isReady = true;
    int readyCalls = 0;
    bool pasteOk = true;
    bool copyOk = true;
    bool returnOk = true;
    int heldFor = 0;
    int returns = 0;
    int releases = 0;
    bool releasable = false;
    bool replaces = false;
    std::optional<bool> modifiers;
    QList<bool> pastes;
    QList<bool> copies;
    std::function<void()> onPaste;
    std::function<void()> onCopy;
};

class FakeWindows : public WindowTracker {
public:
    std::optional<FocusedWindow> current() override {
        ++lookups;
        if (!script.isEmpty())
            return script.takeFirst();
        return shown;
    }
    Identity identity() const override { return Identity::Full; }

    std::optional<FocusedWindow> shown;
    QList<std::optional<FocusedWindow>> script;
    int lookups = 0;
};

class FakeReader : public AccessibilityReader {
public:
    Kivi::SensitiveFocus sensitivity(const std::optional<FocusedWindow> &, int) override {
        ++probes;
        // A real probe blocks for sensitiveFocus. Focus can move during that wait.
        if (onProbe)
            onProbe();
        return focus;
    }
    Selection selection(const std::optional<FocusedWindow> &, int) override { return {}; }
    Kivi::ScreenContext screenContext(const std::optional<FocusedWindow> &, int) override { return {}; }
    FieldState focusedField(const std::optional<FocusedWindow> &, int) override {
        ++fieldReads;
        return field;
    }
    bool selectText(const std::optional<FocusedWindow> &, const QString &, int, int, int) override { return false; }
    std::optional<FocusedWindow> activeWindow(int) override { return std::nullopt; }

    Kivi::SensitiveFocus focus = Kivi::SensitiveFocus::Clear;
    std::function<void()> onProbe;
    FieldState field;
    int probes = 0;
    int fieldReads = 0;
};

class Fixture {
public:
    FakeClipboard clipboard;
    FakeKeys keys;
    FakeWindows windows;
    FakeReader reader;
    Paster paster{clipboard, keys, windows, reader, fast()};

    Fixture() { windows.shown = window(); }

    // An edit of "old words" in the focused field, which the app will accept.
    Delivery replacement() {
        reader.field.answered = true;
        reader.field.id = QStringLiteral("field-1");
        reader.field.selection = QStringLiteral("old words");
        keys.onPaste = [this] { clipboard.readByApp(); };
        clipboard.saved = {textFormats(QStringLiteral("previous")), true};
        Delivery delivery = voice(QStringLiteral("new words"), false);
        delivery.replaces = Replaced{QStringLiteral("field-1"), QStringLiteral("old words")};
        return delivery;
    }

    Delivery voice(const QString &text, bool enter = true) const {
        Delivery delivery;
        delivery.text = text;
        delivery.target = window();
        delivery.pressReturn = enter;
        return delivery;
    }
};

} // namespace

class DesktopPasteTests : public QObject {
    Q_OBJECT

private slots:
    void replacesTheSelectionWithoutSpacing() {
        Fixture fixture;
        const Delivery delivery = fixture.replacement();
        QByteArray pasted;
        fixture.keys.onPaste = [&] {
            pasted = fixture.clipboard.owned.first().data;
            fixture.clipboard.readByApp();
        };
        const DeliveryResult result = fixture.paster.deliver(delivery);
        QVERIFY(result.ok);
        QCOMPARE(pasted, QByteArray("new words"));
        QCOMPARE(fixture.reader.fieldReads, 1);
    }

    void changedSelectionIsNotReplaced_data() {
        QTest::addColumn<bool>("answered");
        QTest::addColumn<bool>("secure");
        QTest::addColumn<QString>("id");
        QTest::addColumn<QString>("selection");
        QTest::addColumn<QString>("error");

        const QString field = QStringLiteral("field-1");
        const QString words = QStringLiteral("old words");
        const QString changed = QStringLiteral("The selection changed, so Kivi did not replace it.");
        const QString unread =
            QStringLiteral("Kivi couldn't read the field again, so it did not replace the selection.");
        QTest::newRow("other field") << true << false << QStringLiteral("field-2") << words << changed;
        QTest::newRow("other text") << true << false << field << QStringLiteral("old word") << changed;
        QTest::newRow("nothing selected") << true << false << field << QString() << changed;
        QTest::newRow("unreadable") << false << false << field << words << unread;
        QTest::newRow("password") << true << true << field << words << unread;
    }

    void changedSelectionIsNotReplaced() {
        QFETCH(bool, answered);
        QFETCH(bool, secure);
        QFETCH(QString, id);
        QFETCH(QString, selection);
        QFETCH(QString, error);
        Fixture fixture;
        const Delivery delivery = fixture.replacement();
        fixture.reader.field.answered = answered;
        fixture.reader.field.secure = secure;
        fixture.reader.field.id = id;
        fixture.reader.field.selection = selection;
        const DeliveryResult result = fixture.paster.deliver(delivery);
        QVERIFY(!result.ok);
        QCOMPARE(english(result), error);
        QVERIFY(fixture.keys.pastes.isEmpty());
        QCOMPARE(fixture.clipboard.owned, textFormats(QStringLiteral("previous")));
    }

    void replacementWithoutPastingOnlyCopies() {
        Fixture fixture;
        Delivery delivery = fixture.replacement();
        delivery.autoPaste = false;
        const DeliveryResult result = fixture.paster.deliver(delivery);
        QVERIFY(!result.ok);
        QCOMPARE(english(result), QStringLiteral("Copied. Press Ctrl+V."));
        QVERIFY(fixture.keys.pastes.isEmpty());
        QVERIFY(fixture.paster.wrote(QStringLiteral("new words")));
    }

    void pasteSafetyHelpers() {
        QCOMPARE(textFormats(QStringLiteral("héllo")).size(), 5);
        for (const Format &format : textFormats(QStringLiteral("héllo")))
            QCOMPARE(format.data, QByteArray("héllo"));
        QCOMPARE(textFormats(QStringLiteral("x"), true).last().mime, QStringLiteral("x-kde-passwordManagerHint"));
        QCOMPARE(textFormats(QStringLiteral("x"), true).last().data, QByteArray("secret"));

        FocusedWindow password = window("org.keepassxc.KeePassXC", "Vault");
        QVERIFY(isSensitiveWindow(password));
        FocusedWindow terminal = window("kitty", "shell");
        QVERIFY(isTerminalApp(terminal.appId));
        QVERIFY(!isSensitiveWindow(terminal));
        FocusedWindow titleOnly = window("", "Enter your password");
        QVERIFY(isSensitiveWindow(titleOnly));
        QVERIFY(isTerminalApp(QStringLiteral("org.wezfurlong.wezterm")));
        QVERIFY(isTerminalApp(QStringLiteral("org.gnome.Console")));
        QVERIFY(isTerminalApp(QStringLiteral("org.gnome.Ptyxis")));
        QVERIFY(isTerminalApp(QStringLiteral("xfce4-terminal")));
        QVERIFY(isTerminalApp(QStringLiteral("qterminal")));
        QVERIFY(isTerminalApp(QStringLiteral("kgx")));
        QVERIFY(!isTerminalApp(QStringLiteral("brave-origin")));
        QVERIFY(!isTerminalApp(QStringLiteral("steam")));
        QVERIFY(isKiviApp(QStringLiteral("kivi")));
        QVERIFY(isKiviApp(QString::fromLatin1(kAppId)));

        FocusedWindow expected = window("firefox", "Compose");
        FocusedWindow current = expected;
        QVERIFY(isSameApp(expected, current));
        current.pid = 4243;
        QVERIFY(!isSameApp(expected, current));
        current = expected;
        current.appId = QStringLiteral("chromium");
        QVERIFY(!isSameApp(expected, current));

        QVERIFY(isSameWindow(expected, expected));
        QVERIFY(isSameView(expected, expected));
        QVERIFY(isVerifiable(expected));
        current = expected;
        current.id = QStringLiteral("0xdef");
        QVERIFY(!isSameWindow(expected, current));
        QVERIFY(!isSameView(expected, current));
        QVERIFY(isSameApp(expected, current));
        current = expected;
        current.title = QStringLiteral("Other");
        QVERIFY(!isSameView(expected, current));
        QVERIFY(isSameWindow(expected, current));
        current = expected;
        current.title.clear();
        QVERIFY(!isSameView(expected, current));
        QVERIFY(isSameWindow(expected, current));
        QVERIFY(!isVerifiable(current));
        current = expected;
        current.pid = 4243;
        QVERIFY(!isSameWindow(expected, current));
        current = expected;
        current.appId = QStringLiteral("Firefox");
        QVERIFY(isSameWindow(expected, current));
        current.appId = QStringLiteral("chromium");
        QVERIFY(!isSameWindow(expected, current));
        current = expected;
        current.id.clear();
        QVERIFY(!isSameWindow(expected, current));
        QVERIFY(!isVerifiable(current));
    }

    void emptyDeliveryRefusesBeforeClipboard() {
        Fixture fixture;
        const DeliveryResult result = fixture.paster.deliver(Delivery{});
        QCOMPARE(result.ok, false);
        QCOMPARE(english(result), QStringLiteral("No text to paste."));
        QCOMPARE(fixture.clipboard.saves, 0);
        QCOMPARE(fixture.clipboard.ownCount, 0);
        QVERIFY(fixture.keys.pastes.isEmpty());
    }

    void copyOnlySkipsThePasteShortcut() {
        Fixture fixture;
        Delivery delivery = fixture.voice(QStringLiteral("kept"), false);
        delivery.targetIsKivi = true;
        DeliveryResult result = fixture.paster.deliver(delivery);
        QVERIFY(result.ok);
        QVERIFY(result.error.isEmpty());
        QCOMPARE(fixture.clipboard.saves, 0);
        QCOMPARE(fixture.clipboard.ownCount, 1);
        QVERIFY(fixture.keys.pastes.isEmpty());
        QVERIFY(fixture.paster.wrote(QStringLiteral("kept")));

        fixture.clipboard.ownCount = 0;
        delivery.targetIsKivi = false;
        delivery.autoPaste = false;
        result = fixture.paster.deliver(delivery);
        QVERIFY(result.ok);
        QCOMPARE(fixture.clipboard.ownCount, 1);
        QVERIFY(fixture.keys.pastes.isEmpty());
    }

    void copyFailure() {
        Fixture fixture;
        fixture.clipboard.ownOk = false;
        Delivery delivery = fixture.voice(QStringLiteral("kept"), false);
        delivery.autoPaste = false;
        const DeliveryResult result = fixture.paster.deliver(delivery);
        QCOMPARE(result.ok, false);
        QCOMPARE(english(result), QStringLiteral("Could not copy to the clipboard."));
        QVERIFY(fixture.keys.pastes.isEmpty());
    }

    void unverifiedWindowRefusesBeforeClipboard() {
        Fixture fixture;
        Delivery delivery = fixture.voice(QStringLiteral("hello"));
        delivery.target->id.clear();
        const DeliveryResult result = fixture.paster.deliver(delivery);
        QCOMPARE(result.ok, false);
        QCOMPARE(english(result), QStringLiteral("Kivi needs a verified window before pressing Enter."));
        QCOMPARE(fixture.clipboard.saves, 0);
        QCOMPARE(fixture.clipboard.ownCount, 0);
        QVERIFY(fixture.keys.pastes.isEmpty());

        delivery.pressReturn = false;
        delivery.requireSameWindow = true;
        const DeliveryResult voice = fixture.paster.deliver(delivery);
        QCOMPARE(english(voice), QStringLiteral("Kivi needs a verified window for voice send."));
        QCOMPARE(fixture.clipboard.saves, 0);
    }

    void windowChangeRefusesBeforeClipboard() {
        Fixture fixture;
        fixture.windows.shown = window("firefox", "Chat", "0xdef");
        const DeliveryResult result = fixture.paster.deliver(fixture.voice(QStringLiteral("hello")));
        QCOMPARE(result.ok, false);
        QCOMPARE(english(result), QStringLiteral("The active window changed. Your text is still in Kivi."));
        QCOMPARE(fixture.clipboard.saves, 0);
        QCOMPARE(fixture.clipboard.ownCount, 0);
        QVERIFY(fixture.keys.pastes.isEmpty());
        QCOMPARE(fixture.reader.probes, 0);
    }

    void sensitiveWindowRefusesBeforeClipboard() {
        Fixture fixture;
        fixture.windows.shown = window("org.keepassxc.KeePassXC", "Vault");
        Delivery delivery = fixture.voice(QStringLiteral("hello"));
        delivery.target = fixture.windows.shown;
        const DeliveryResult result = fixture.paster.deliver(delivery);
        QCOMPARE(result.ok, false);
        QCOMPARE(english(result),
                 QStringLiteral("Kivi won't paste into a password or sensitive field. Copy it from Kivi if you need it."));
        QCOMPARE(fixture.clipboard.saves, 0);
        QVERIFY(fixture.keys.pastes.isEmpty());
        QCOMPARE(fixture.reader.probes, 0);
    }

    void passwordFieldRefusesBeforeClipboard() {
        Fixture fixture;
        fixture.reader.focus = Kivi::SensitiveFocus::Sensitive;
        const DeliveryResult result = fixture.paster.deliver(fixture.voice(QStringLiteral("secret")));
        QCOMPARE(result.ok, false);
        QCOMPARE(english(result),
                 QStringLiteral("Kivi won't paste into a password or sensitive field. Copy it from Kivi if you need it."));
        QCOMPARE(fixture.clipboard.saves, 0);
        QVERIFY(fixture.keys.pastes.isEmpty());
        QCOMPARE(fixture.reader.probes, 1);

        const DeliveryResult enter = fixture.paster.deliver(fixture.voice(QString()));
        QCOMPARE(enter.ok, false);
        QCOMPARE(english(enter),
                 QStringLiteral("Kivi won't paste into a password or sensitive field. Copy it from Kivi if you need it."));
        QVERIFY(fixture.keys.returns == 0);
    }

    void plainPasteRefusesAPasswordField() {
        // Windows refuses every paste there, not only voice send.
        Fixture fixture;
        fixture.reader.focus = Kivi::SensitiveFocus::Sensitive;
        const DeliveryResult result = fixture.paster.deliver(fixture.voice(QStringLiteral("secret"), false));
        QCOMPARE(fixture.reader.probes, 1);
        QVERIFY(!result.ok);
        QCOMPARE(fixture.clipboard.saves, 0);
        QVERIFY(fixture.keys.pastes.isEmpty());
    }

    void missingWindowStillRefusesAPasswordField() {
        // Accessibility is then asked about whatever window is active.
        Fixture fixture;
        fixture.windows.shown = std::nullopt;
        fixture.reader.focus = Kivi::SensitiveFocus::Sensitive;
        fixture.keys.onPaste = [&] { fixture.clipboard.readByApp(); };
        Delivery delivery;
        delivery.text = QStringLiteral("secret");
        const DeliveryResult result = fixture.paster.deliver(delivery);
        QCOMPARE(fixture.reader.probes, 1);
        QVERIFY(!result.ok);
        QVERIFY(fixture.keys.pastes.isEmpty());
    }

    void kivisOwnWindowIsNeverTypedInto() {
        Fixture fixture;
        fixture.windows.shown = window("kivi", "Kivi", "0x1", 7);
        fixture.keys.onPaste = [&] { fixture.clipboard.readByApp(); };
        Delivery delivery;
        delivery.text = QStringLiteral("dictated");
        DeliveryResult result = fixture.paster.deliver(delivery);
        QVERIFY(!result.ok);
        QCOMPARE(english(result), QStringLiteral("Copied. Press Ctrl+V."));
        QCOMPARE(fixture.clipboard.lastOwned, textFormats(QStringLiteral("dictated")));
        QVERIFY(fixture.keys.pastes.isEmpty());

        delivery = {};
        delivery.pressReturn = true;
        delivery.target = fixture.windows.shown;
        result = fixture.paster.deliver(delivery);
        QVERIFY(!result.submitted);
        QCOMPARE(fixture.keys.returns, 0);
        const CopyProbe probe = fixture.paster.copySelection(window("kivi", "Kivi", "0x1", 7), true, 30);
        QCOMPARE(probe.outcome, CopyProbe::Unknown);
        QVERIFY(fixture.keys.copies.isEmpty());
    }

    // Some desktops cannot see every app; dictation still reaches it.
    void anUnknownWindowIsPastedIntoWithoutEnter() {
        Fixture fixture;
        fixture.windows.shown = std::nullopt;
        fixture.keys.onPaste = [&] { fixture.clipboard.readByApp(); };
        fixture.clipboard.saved = {textFormats(QStringLiteral("previous")), true};
        Delivery delivery;
        delivery.text = QStringLiteral("dictated");
        const DeliveryResult result = fixture.paster.deliver(delivery);
        QVERIFY(result.ok);
        QCOMPARE(fixture.keys.pastes.size(), 1);
        QCOMPARE(fixture.keys.returns, 0);
        QCOMPARE(fixture.clipboard.owned, textFormats(QStringLiteral("previous")));
    }

    void anUnconfirmedPasteIntoAnUnknownWindowStaysCopied() {
        Fixture fixture;
        fixture.windows.shown = std::nullopt;
        Delivery delivery;
        delivery.text = QStringLiteral("dictated");
        const DeliveryResult result = fixture.paster.deliver(delivery);
        QCOMPARE(english(result), QStringLiteral("Copied. Press Ctrl+V."));
        QCOMPARE(fixture.clipboard.owned, textFormats(QStringLiteral("dictated")));
    }

    void aPasswordFieldInAnUnknownWindowIsNotPastedInto() {
        Fixture fixture;
        fixture.windows.shown = std::nullopt;
        fixture.reader.focus = Kivi::SensitiveFocus::Sensitive;
        Delivery delivery;
        delivery.text = QStringLiteral("dictated");
        QVERIFY(!fixture.paster.deliver(delivery).ok);
        QCOMPARE(fixture.clipboard.ownCount, 0);
        QVERIFY(fixture.keys.pastes.isEmpty());
    }

    void aWindowLostBeforeTypingIsNotPastedInto() {
        Fixture fixture;
        fixture.clipboard.onOwn = [&] { fixture.windows.shown = std::nullopt; };
        fixture.clipboard.saved = {textFormats(QStringLiteral("previous")), true};
        Delivery delivery;
        delivery.text = QStringLiteral("dictated");
        delivery.target = fixture.windows.shown;
        const DeliveryResult result = fixture.paster.deliver(delivery);
        QCOMPARE(english(result), QStringLiteral("The active window changed. Your text is still in Kivi."));
        QVERIFY(fixture.keys.pastes.isEmpty());
    }

    void unverifiedFocusRefusesBeforeClipboard() {
        Fixture fixture;
        fixture.reader.focus = Kivi::SensitiveFocus::Unknown;
        const DeliveryResult result = fixture.paster.deliver(fixture.voice(QStringLiteral("secret")));
        QCOMPARE(result.ok, false);
        QCOMPARE(english(result),
                 QStringLiteral("Kivi couldn't verify the focused field, so it did not paste or press Enter."));
        QCOMPARE(fixture.clipboard.saves, 0);
        QVERIFY(fixture.keys.pastes.isEmpty());

        const DeliveryResult enter = fixture.paster.deliver(fixture.voice(QString()));
        QCOMPARE(english(enter),
                 QStringLiteral("Kivi couldn't verify the focused field, so it did not paste or press Enter."));
        QCOMPARE(fixture.keys.returns, 0);
    }

    void unverifiedFocusAllowedPastes() {
        Fixture fixture;
        fixture.reader.focus = Kivi::SensitiveFocus::Unknown;
        fixture.keys.onPaste = [&] { fixture.clipboard.readByApp(); };
        Delivery delivery = fixture.voice(QStringLiteral("secret"));
        delivery.allowUnverifiedFocus = true;
        fixture.clipboard.saved = {textFormats(QStringLiteral("previous")), true};
        const DeliveryResult result = fixture.paster.deliver(delivery);
        QVERIFY(result.ok);
        QVERIFY(result.submitted);
        QVERIFY(result.error.isEmpty());
        QCOMPARE(fixture.keys.pastes, QList<bool>{false});
        QCOMPARE(fixture.keys.returns, 1);
        QCOMPARE(fixture.clipboard.owned, textFormats(QStringLiteral("previous")));

        delivery = fixture.voice(QString());
        delivery.allowUnverifiedFocus = true;
        const DeliveryResult sent = fixture.paster.deliver(delivery);
        QVERIFY(sent.ok);
        QVERIFY(sent.submitted);
        QCOMPARE(fixture.keys.returns, 2);
        QCOMPARE(fixture.keys.pastes, QList<bool>{false});
    }

    void terminalEnterRefusesBeforeClipboard() {
        Fixture fixture;
        fixture.windows.shown = window("kitty", "shell");
        Delivery delivery = fixture.voice(QStringLiteral("term"));
        delivery.target = fixture.windows.shown;
        const DeliveryResult result = fixture.paster.deliver(delivery);
        QCOMPARE(result.ok, false);
        QCOMPARE(english(result), QStringLiteral("Kivi won't press Enter in a terminal."));
        QCOMPARE(fixture.clipboard.saves, 0);
        QVERIFY(fixture.keys.pastes.isEmpty());
        QCOMPARE(fixture.reader.probes, 0);

        delivery.pressReturn = false;
        delivery.requireSameWindow = true;
        fixture.keys.onPaste = [&] { fixture.clipboard.readByApp(); };
        fixture.clipboard.saved = {textFormats(QStringLiteral("previous")), true};
        const DeliveryResult pasted = fixture.paster.deliver(delivery);
        QVERIFY(pasted.ok);
        QVERIFY(!pasted.submitted);
        QCOMPARE(fixture.keys.pastes, QList<bool>{true});
        QCOMPARE(fixture.keys.returns, 0);
    }

    void terminalPasteCanPressEnter() {
        Fixture fixture;
        fixture.windows.shown = window("kitty", "shell");
        fixture.keys.onPaste = [&] { fixture.clipboard.readByApp(); };
        Delivery delivery = fixture.voice(QStringLiteral("term"));
        delivery.target = fixture.windows.shown;
        delivery.allowTerminalReturn = true;
        fixture.clipboard.saved = {textFormats(QStringLiteral("previous")), true};
        const DeliveryResult result = fixture.paster.deliver(delivery);
        QVERIFY(result.ok);
        QVERIFY(result.submitted);
        QCOMPARE(fixture.keys.pastes, QList<bool>{true});
        QCOMPARE(fixture.keys.returns, 1);
        QCOMPARE(fixture.clipboard.owned, textFormats(QStringLiteral("previous")));
    }

    void confirmedPasteRestoresEveryFormat() {
        Fixture fixture;
        fixture.keys.onPaste = [&] { fixture.clipboard.readByApp(); };
        Formats previous = textFormats(QStringLiteral("previous"));
        previous.append({QStringLiteral("text/html"), QByteArray("<b>old</b>")});
        previous.append({QStringLiteral("image/png"), QByteArray("\x89PNG\0", 5)});
        fixture.clipboard.saved = {previous, true};
        const DeliveryResult result = fixture.paster.deliver(fixture.voice(QStringLiteral("hello"), false));
        QVERIFY(result.ok);
        QVERIFY(result.error.isEmpty());
        QCOMPARE(fixture.keys.pastes, QList<bool>{false});
        QCOMPARE(fixture.keys.returns, 0);
        QCOMPARE(fixture.clipboard.owned, previous);
        QVERIFY(fixture.paster.wrote(QStringLiteral("hello")));
        QVERIFY(fixture.paster.wrote(QStringLiteral("previous")));
    }

    void voiceSendPressesEnterAfterAConfirmedPaste() {
        Fixture fixture;
        fixture.keys.onPaste = [&] { fixture.clipboard.readByApp(); };
        fixture.clipboard.saved = {textFormats(QStringLiteral("previous")), true};
        const DeliveryResult result = fixture.paster.deliver(fixture.voice(QStringLiteral("hello")));
        QVERIFY(result.ok);
        QVERIFY(result.submitted);
        QVERIFY(result.error.isEmpty());
        QCOMPARE(fixture.keys.pastes, QList<bool>{false});
        QCOMPARE(fixture.keys.returns, 1);
        QCOMPARE(fixture.clipboard.owned, textFormats(QStringLiteral("previous")));
    }

    void enterOnlyDoesNotTouchTheClipboard() {
        Fixture fixture;
        fixture.clipboard.saved = {textFormats(QStringLiteral("previous")), true};
        const DeliveryResult result = fixture.paster.deliver(fixture.voice(QString()));
        QVERIFY(result.ok);
        QVERIFY(result.submitted);
        QCOMPARE(fixture.clipboard.saves, 0);
        QCOMPARE(fixture.clipboard.ownCount, 0);
        QCOMPARE(fixture.keys.returns, 1);
        QVERIFY(fixture.keys.pastes.isEmpty());
    }

    void readReceiptTimeoutLeavesTheTranscript() {
        Fixture fixture;
        fixture.clipboard.saved = {textFormats(QStringLiteral("previous")), true};
        const DeliveryResult result = fixture.paster.deliver(fixture.voice(QStringLiteral("hello")));
        QCOMPARE(result.ok, false);
        QCOMPARE(english(result), QStringLiteral("Copied. Press Ctrl+V."));
        QCOMPARE(fixture.keys.returns, 0);
        QCOMPARE(fixture.keys.pastes, QList<bool>{false});
        QVERIFY(fixture.clipboard.owner);
        QCOMPARE(fixture.clipboard.owned, textFormats(QStringLiteral("hello")));
    }

    void managerReadIsNotTheAppRequest() {
        Fixture fixture;
        fixture.clipboard.managerReads = true;
        fixture.clipboard.saved = {textFormats(QStringLiteral("previous")), true};
        const DeliveryResult result = fixture.paster.deliver(fixture.voice(QStringLiteral("hello"), false));
        QCOMPARE(result.ok, false);
        QCOMPARE(english(result), QStringLiteral("Copied. Press Ctrl+V."));
        QCOMPARE(fixture.keys.pastes, QList<bool>{false});
        QVERIFY(fixture.clipboard.requestCount > 0);
    }

    void pasteWithoutAReadReceiptLeavesTheTranscript() {
        Fixture fixture;
        fixture.clipboard.reportRequests = false;
        fixture.keys.onPaste = [&] { fixture.clipboard.readByApp(); };
        fixture.clipboard.saved = {textFormats(QStringLiteral("previous")), true};
        const DeliveryResult result = fixture.paster.deliver(fixture.voice(QStringLiteral("hello")));
        QCOMPARE(result.ok, false);
        QCOMPARE(english(result), QStringLiteral("Copied. Press Ctrl+V."));
        QCOMPARE(fixture.keys.returns, 0);
        QCOMPARE(fixture.keys.pastes, QList<bool>{false});
        QCOMPARE(fixture.clipboard.owned, textFormats(QStringLiteral("hello")));
    }

    void windowChangeAfterOwningRestores() {
        Fixture fixture;
        fixture.windows.script = {window(), window("firefox", "Chat", "0xdef")};
        fixture.clipboard.saved = {textFormats(QStringLiteral("previous")), true};
        const DeliveryResult result = fixture.paster.deliver(fixture.voice(QStringLiteral("hello")));
        QCOMPARE(result.ok, false);
        QCOMPARE(english(result), QStringLiteral("The active window changed. Your text is still in Kivi."));
        QVERIFY(fixture.keys.pastes.isEmpty());
        QCOMPARE(fixture.clipboard.owned, textFormats(QStringLiteral("previous")));
    }

    void windowChangeAfterPasteSkipsEnter() {
        Fixture fixture;
        fixture.keys.onPaste = [&] {
            fixture.clipboard.readByApp();
            fixture.windows.shown = window("firefox", "Chat", "0xdef");
        };
        fixture.clipboard.saved = {textFormats(QStringLiteral("previous")), true};
        const DeliveryResult result = fixture.paster.deliver(fixture.voice(QStringLiteral("hello")));
        QVERIFY(result.ok);
        QVERIFY(!result.submitted);
        QCOMPARE(english(result),
                 QStringLiteral("Kivi pasted the text but did not press Enter because the active window changed."));
        QCOMPARE(fixture.keys.pastes, QList<bool>{false});
        QCOMPARE(fixture.keys.returns, 0);
        QCOMPARE(fixture.clipboard.owned, textFormats(QStringLiteral("previous")));
    }

    void titleChangeAfterPasteStillEnters() {
        Fixture fixture;
        fixture.keys.onPaste = [&] {
            fixture.clipboard.readByApp();
            fixture.windows.shown = window("firefox", "Chat*");
        };
        fixture.clipboard.saved = {textFormats(QStringLiteral("previous")), true};
        const DeliveryResult result = fixture.paster.deliver(fixture.voice(QStringLiteral("hello")));
        QVERIFY(result.ok);
        QVERIFY(result.submitted);
        QVERIFY(result.error.isEmpty());
        QCOMPARE(fixture.keys.returns, 1);
    }

    void titleChangeBeforePasteRefuses() {
        Fixture fixture;
        fixture.windows.shown = window("firefox", "Other");
        const DeliveryResult result = fixture.paster.deliver(fixture.voice(QStringLiteral("hello")));
        QCOMPARE(result.ok, false);
        QCOMPARE(english(result), QStringLiteral("The active window changed. Your text is still in Kivi."));
        QCOMPARE(fixture.clipboard.saves, 0);
    }

    void newerCopyIsNotOverwritten() {
        Fixture fixture;
        fixture.keys.onPaste = [&] {
            fixture.clipboard.readByApp();
            fixture.clipboard.steal();
        };
        fixture.clipboard.saved = {textFormats(QStringLiteral("previous")), true};
        const DeliveryResult result = fixture.paster.deliver(fixture.voice(QStringLiteral("hello"), false));
        QVERIFY(result.ok);
        QCOMPARE(fixture.clipboard.ownCount, 1);
        QVERIFY(!fixture.clipboard.owner);
    }

    void partialSnapshotPutsBackWhatWasRead() {
        Fixture fixture;
        fixture.keys.onPaste = [&] { fixture.clipboard.readByApp(); };
        fixture.clipboard.saved = {textFormats(QStringLiteral("previous")), false};
        const DeliveryResult result = fixture.paster.deliver(fixture.voice(QStringLiteral("hello"), false));
        QVERIFY(result.ok);
        QCOMPARE(fixture.clipboard.owned, textFormats(QStringLiteral("previous")));
    }

    void unreadSnapshotIsNeitherRestoredNorCleared() {
        Fixture fixture;
        fixture.keys.onPaste = [&] { fixture.clipboard.readByApp(); };
        fixture.clipboard.saved = {{}, false};
        const DeliveryResult result = fixture.paster.deliver(fixture.voice(QStringLiteral("hello"), false));
        QVERIFY(result.ok);
        QCOMPARE(fixture.clipboard.clears, 0);
        QCOMPARE(fixture.clipboard.owned, textFormats(QStringLiteral("hello"), true));
    }

    void emptyClipboardIsClearedOnRestore() {
        Fixture fixture;
        fixture.keys.onPaste = [&] { fixture.clipboard.readByApp(); };
        fixture.clipboard.saved = {{}, true};
        const DeliveryResult result = fixture.paster.deliver(fixture.voice(QStringLiteral("hello"), false));
        QVERIFY(result.ok);
        QCOMPARE(fixture.clipboard.clears, 1);
        QVERIFY(!fixture.clipboard.owner);
    }

    void pasteShortcutFailureLeavesTheTranscript() {
        Fixture fixture;
        fixture.keys.pasteOk = false;
        fixture.clipboard.saved = {textFormats(QStringLiteral("previous")), true};
        const DeliveryResult result = fixture.paster.deliver(fixture.voice(QStringLiteral("hello")));
        QCOMPARE(result.ok, false);
        QCOMPARE(english(result), QStringLiteral("Copied. Press Ctrl+V."));
        QCOMPARE(fixture.keys.returns, 0);
        QCOMPARE(fixture.clipboard.owned, textFormats(QStringLiteral("hello")));
    }

    void keysNotReadyLeavesTheTranscript() {
        Fixture fixture;
        fixture.keys.isReady = false;
        const DeliveryResult result = fixture.paster.deliver(fixture.voice(QStringLiteral("hello"), false));
        QCOMPARE(result.ok, false);
        QCOMPARE(english(result), QStringLiteral("Copied. Press Ctrl+V."));
        QCOMPARE(fixture.clipboard.saves, 0);
        QVERIFY(fixture.keys.pastes.isEmpty());
        QVERIFY(fixture.clipboard.owner);
    }

    void enterFailureKeepsThePaste() {
        Fixture fixture;
        fixture.keys.onPaste = [&] { fixture.clipboard.readByApp(); };
        fixture.keys.returnOk = false;
        fixture.clipboard.saved = {textFormats(QStringLiteral("previous")), true};
        const DeliveryResult result = fixture.paster.deliver(fixture.voice(QStringLiteral("hello")));
        QVERIFY(result.ok);
        QVERIFY(!result.submitted);
        QCOMPARE(english(result), QStringLiteral("Kivi pasted the text but could not press Enter."));
        QCOMPARE(fixture.keys.pastes, QList<bool>{false});
        QCOMPARE(fixture.keys.returns, 1);
        QCOMPARE(fixture.clipboard.owned, textFormats(QStringLiteral("previous")));
    }

    void passwordFieldAfterPasteSkipsEnter() {
        Fixture fixture;
        fixture.keys.onPaste = [&] {
            fixture.clipboard.readByApp();
            fixture.reader.focus = Kivi::SensitiveFocus::Sensitive;
        };
        fixture.clipboard.saved = {textFormats(QStringLiteral("previous")), true};
        const DeliveryResult result = fixture.paster.deliver(fixture.voice(QStringLiteral("secret")));
        QVERIFY(result.ok);
        QVERIFY(!result.submitted);
        QCOMPARE(english(result),
                 QStringLiteral("Kivi pasted the text but did not press Enter in a password or sensitive field."));
        QCOMPARE(fixture.keys.returns, 0);
        QCOMPARE(fixture.clipboard.owned, textFormats(QStringLiteral("previous")));
    }

    void heldKeysDelayTheShortcut() {
        Fixture fixture;
        fixture.keys.heldFor = 2;
        fixture.keys.onPaste = [&] { fixture.clipboard.readByApp(); };
        fixture.clipboard.saved = {textFormats(QStringLiteral("previous")), true};
        const DeliveryResult result = fixture.paster.deliver(fixture.voice(QStringLiteral("hello"), false));
        QVERIFY(result.ok);
        QCOMPARE(fixture.keys.pastes, QList<bool>{false});
        QVERIFY(fixture.keys.heldFor == 0);
    }

    void heldHotkeyTimeoutLeavesTheTranscript() {
        Fixture fixture;
        fixture.paster.setHotkeyHeld([] { return true; });
        fixture.clipboard.saved = {textFormats(QStringLiteral("previous")), true};
        const DeliveryResult result = fixture.paster.deliver(fixture.voice(QStringLiteral("hello")));
        QCOMPARE(result.ok, false);
        QCOMPARE(english(result), QStringLiteral("Copied. Press Ctrl+V."));
        QVERIFY(fixture.keys.pastes.isEmpty());
        QCOMPARE(fixture.keys.returns, 0);
    }

    void aHeldShortcutKeepsTheTextQueued() {
        Fixture fixture;
        QElapsedTimer clock;
        clock.start();
        fixture.paster.setHotkeyHeld([&] { return clock.elapsed() < 120; });
        fixture.keys.onPaste = [&] { fixture.clipboard.readByApp(); };
        const DeliveryResult result = fixture.paster.deliver(fixture.voice(QStringLiteral("hello"), false));
        QVERIFY(result.ok);
        QCOMPARE(fixture.keys.pastes, QList<bool>{false});
        QVERIFY(clock.elapsed() >= 120);
    }

    void heldKeysDoNotDelayASenderThatReplacesThem() {
        Fixture fixture;
        fixture.keys.replaces = true;
        fixture.keys.modifiers = true;
        fixture.paster.setHotkeyHeld([] { return true; });
        fixture.keys.onPaste = [&] { fixture.clipboard.readByApp(); };
        const DeliveryResult result = fixture.paster.deliver(fixture.voice(QStringLiteral("hello"), false));
        QVERIFY(result.ok);
        QCOMPARE(fixture.keys.pastes, QList<bool>{false});
    }

    void heldModifiersAreLetGoWhereTheyCanBe() {
        Fixture fixture;
        fixture.keys.releasable = true;
        fixture.keys.modifiers = true;
        fixture.keys.onPaste = [&] { fixture.clipboard.readByApp(); };
        const DeliveryResult result = fixture.paster.deliver(fixture.voice(QStringLiteral("hello"), false));
        QVERIFY(result.ok);
        QCOMPARE(fixture.keys.releases, 1);
        QCOMPARE(fixture.keys.pastes, QList<bool>{false});
    }

    void ownFailureDoesNotPretendToHaveCopied() {
        Fixture fixture;
        fixture.clipboard.ownOk = false;
        fixture.clipboard.saved = {textFormats(QStringLiteral("previous")), true};
        const DeliveryResult result = fixture.paster.deliver(fixture.voice(QStringLiteral("hello"), false));
        QCOMPARE(result.ok, false);
        QCOMPARE(english(result), QStringLiteral("Could not copy the text to the clipboard for pasting."));
        QVERIFY(fixture.keys.pastes.isEmpty());
        QVERIFY(!fixture.paster.wrote(QStringLiteral("hello")));
    }

    void wroteIgnoresTrailingSpace() {
        Fixture fixture;
        QVERIFY(fixture.paster.copy(QStringLiteral("hello  ")));
        QVERIFY(fixture.paster.wrote(QStringLiteral("hello")));
        QVERIFY(fixture.paster.wrote(QStringLiteral("hello\n")));
        QVERIFY(fixture.paster.wrote(QString::fromUtf8("hello\u00a0")));
        QVERIFY(!fixture.paster.wrote(QStringLiteral("hello!")));
        QVERIFY(fixture.paster.copy(QString::fromUtf8("caf\u00e9")));
        QVERIFY(fixture.paster.wrote(QString::fromUtf8("cafe\u0301 ")));
    }

    void releasedShortcutWaitsForOtherKeys() {
        PasteTimings timings = fast();
        timings.modifierRelease = 180;
        FakeClipboard clipboard;
        FakeKeys keys;
        FakeWindows windows;
        windows.shown = window();
        FakeReader reader;
        Paster waiting(clipboard, keys, windows, reader, timings);
        int held = 1;
        waiting.setHotkeyHeld([&] { return held-- > 0; });
        keys.onPaste = [&] { clipboard.readByApp(); };
        clipboard.saved = {textFormats(QStringLiteral("previous")), true};
        QElapsedTimer clock;
        clock.start();
        const DeliveryResult result = waiting.deliver(Fixture().voice(QStringLiteral("hello"), false));
        const qint64 waited = clock.elapsed();
        QVERIFY(result.ok);
        QVERIFY2(waited >= 150, qPrintable(QString::number(waited)));

        timings.modifierRelease = 400;
        Paster plain(clipboard, keys, windows, reader, timings);
        keys.onPaste = [&] { clipboard.readByApp(); };
        clock.restart();
        QVERIFY(plain.deliver(Fixture().voice(QStringLiteral("again"), false)).ok);
        QVERIFY2(clock.elapsed() < 200, qPrintable(QString::number(clock.elapsed())));
    }

    void wroteDoesNotRememberACopyThatDidNotLand() {
        Fixture fixture;
        fixture.clipboard.ownOk = false;
        QVERIFY(!fixture.paster.copy(QStringLiteral("hello")));
        QVERIFY(!fixture.paster.wrote(QStringLiteral("hello")));
    }

    void copySelectionRefusesWithoutSendingKeys() {
        Fixture fixture;
        fixture.clipboard.saved = {textFormats(QStringLiteral("before")), true};
        CopyProbe probe = fixture.paster.copySelection(window("org.keepassxc.KeePassXC", "Vault"), true, 30);
        QCOMPARE(probe.outcome, CopyProbe::Unknown);
        QVERIFY(fixture.keys.copies.isEmpty());
        QCOMPARE(fixture.clipboard.saves, 0);

        probe = fixture.paster.copySelection(window("kitty", "shell"), false, 30);
        QCOMPARE(probe.outcome, CopyProbe::Unknown);
        QVERIFY(fixture.keys.copies.isEmpty());

        fixture.keys.isReady = false;
        probe = fixture.paster.copySelection(window(), true, 30);
        QCOMPARE(probe.outcome, CopyProbe::Unknown);
        QCOMPARE(fixture.clipboard.saves, 0);
        fixture.keys.isReady = true;

        fixture.paster.setHotkeyHeld([] { return true; });
        probe = fixture.paster.copySelection(window(), true, 30);
        QCOMPARE(probe.outcome, CopyProbe::Unknown);
        QCOMPARE(fixture.clipboard.saves, 0);

        Fixture other;
        other.windows.shown = std::nullopt;
        probe = other.paster.copySelection(window(), true, 30);
        QCOMPARE(probe.outcome, CopyProbe::Unknown);
        QVERIFY(other.keys.copies.isEmpty());
        QCOMPARE(other.clipboard.saves, 0);

        other.windows.shown = window("chromium", "Other", "0xdef", 99);
        probe = other.paster.copySelection(window(), true, 30);
        QCOMPARE(probe.outcome, CopyProbe::Unknown);
        QVERIFY(other.keys.copies.isEmpty());
    }

    void copySelectionRestoresAndRemembers() {
        Fixture fixture;
        fixture.clipboard.saved = {textFormats(QStringLiteral("before")), true};
        fixture.clipboard.currentText = QStringLiteral("selected");
        fixture.keys.onCopy = [&] { emit fixture.clipboard.copied(); };
        const CopyProbe probe = fixture.paster.copySelection(window(), false, 200);
        QCOMPARE(probe.outcome, CopyProbe::Text);
        QCOMPARE(probe.text, QStringLiteral("selected"));
        QCOMPARE(fixture.keys.copies, QList<bool>{false});
        QCOMPARE(fixture.clipboard.owned, textFormats(QStringLiteral("before")));
        QVERIFY(fixture.paster.wrote(QStringLiteral("selected")));
        QVERIFY(fixture.paster.wrote(QStringLiteral("before")));
    }

    void copySelectionNothingWhenUnchanged() {
        Fixture fixture;
        fixture.clipboard.saved = {textFormats(QStringLiteral("before")), true};
        const CopyProbe probe = fixture.paster.copySelection(window(), false, 30);
        QCOMPARE(probe.outcome, CopyProbe::Nothing);
        QCOMPARE(fixture.keys.copies, QList<bool>{false});
        QCOMPARE(fixture.clipboard.ownCount, 0);
        QCOMPARE(fixture.clipboard.clears, 0);
    }

    void copySelectionLeavesAnUnreadSnapshot() {
        Fixture fixture;
        fixture.clipboard.saved = {{}, false};
        fixture.clipboard.currentText = QStringLiteral("selected");
        fixture.keys.onCopy = [&] { emit fixture.clipboard.copied(); };
        const CopyProbe probe = fixture.paster.copySelection(window(), false, 200);
        QCOMPARE(probe.outcome, CopyProbe::Text);
        QCOMPARE(fixture.clipboard.ownCount, 0);
        QCOMPARE(fixture.clipboard.clears, 0);
    }

    void copySelectionFromATerminalUsesShift() {
        Fixture fixture;
        fixture.windows.shown = window("foot", "shell");
        fixture.clipboard.currentText = QStringLiteral("selected");
        fixture.keys.onCopy = [&] { emit fixture.clipboard.copied(); };
        fixture.clipboard.saved = {{}, true};
        const CopyProbe probe = fixture.paster.copySelection(fixture.windows.shown.value(), true, 200);
        QCOMPARE(probe.outcome, CopyProbe::Text);
        QCOMPARE(fixture.keys.copies, QList<bool>{true});
        QCOMPARE(fixture.clipboard.clears, 1);
    }

    void focusChangeDuringTheProbeSkipsTheChord() {
        // The probe after the clipboard is taken is the one before the chord.
        Fixture fixture;
        fixture.clipboard.saved = {textFormats(QStringLiteral("previous")), true};
        fixture.reader.onProbe = [&] {
            if (fixture.clipboard.ownCount > 0)
                fixture.windows.shown = window("kitty", "shell", "0xdef", 99);
        };
        Delivery delivery = fixture.voice(QStringLiteral("secret"), false);
        delivery.requireSameWindow = true;
        const DeliveryResult result = fixture.paster.deliver(delivery);
        QCOMPARE(fixture.keys.pastes, QList<bool>{});
        QCOMPARE(fixture.keys.returns, 0);
        QCOMPARE(english(result), QStringLiteral("The active window changed. Your text is still in Kivi."));
        QCOMPARE(fixture.clipboard.owned, textFormats(QStringLiteral("previous")));
    }

    void focusChangeDuringTheProbeSkipsEnter() {
        // Enter's probe is the one after the app has read the paste.
        Fixture fixture;
        fixture.clipboard.saved = {textFormats(QStringLiteral("previous")), true};
        bool pasted = false;
        fixture.keys.onPaste = [&] {
            fixture.clipboard.readByApp();
            pasted = true;
        };
        fixture.reader.onProbe = [&] {
            if (pasted)
                fixture.windows.shown = window("kitty", "shell", "0xdef", 99);
        };
        const DeliveryResult result = fixture.paster.deliver(fixture.voice(QStringLiteral("hello")));
        QCOMPARE(fixture.keys.pastes, QList<bool>{false});
        QCOMPARE(fixture.keys.returns, 0);
        QCOMPARE(english(result),
                 QStringLiteral("Kivi pasted the text but did not press Enter because the active window changed."));
        QCOMPARE(fixture.clipboard.owned, textFormats(QStringLiteral("previous")));
    }

    void focusChangeDuringTheProbeSkipsEnterAlone() {
        Fixture fixture;
        fixture.reader.onProbe = [&] {
            if (fixture.keys.readyCalls > 0)
                fixture.windows.shown = window("kitty", "shell", "0xdef", 99);
        };
        const DeliveryResult result = fixture.paster.deliver(fixture.voice(QString()));
        QCOMPARE(fixture.keys.returns, 0);
        QCOMPARE(fixture.keys.pastes, QList<bool>{});
        QCOMPARE(english(result), QStringLiteral("The active window changed. Your text is still in Kivi."));
    }

    void fallbackPasteLeavesTheTranscript() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString bin = dir.filePath(QStringLiteral("bin"));
        QVERIFY(QDir().mkpath(bin));
        const QString store = dir.filePath(QStringLiteral("store"));
        QVERIFY(support::write(store, "previous"));
        QVERIFY(support::writeExecutable(
            bin + QStringLiteral("/wl-copy"),
            "#!/bin/bash\ncat > '" + store.toUtf8() + "'\nprintf '%s\\n' \"$*\" >> '" + dir.filePath(QStringLiteral("copy.log")).toUtf8()
                + "'\nexit 0\n"));
        QVERIFY(support::writeExecutable(
            bin + QStringLiteral("/wl-paste"),
            "#!/bin/bash\nif [ \"$1\" = \"--list-types\" ]; then echo text/plain; exit 0; fi\ncat '" + store.toUtf8()
                + "'\nexit 0\n"));
        QVERIFY(support::writeExecutable(bin + QStringLiteral("/wtype"), "#!/bin/bash\nexit 0\n"));
        const support::ScopedEnv path("PATH", (bin + QLatin1Char(':') + QString::fromUtf8(qgetenv("PATH"))).toUtf8());

        auto clipboard = makeWlClipboard();
        QVERIFY(clipboard);
        QVERIFY(!clipboard->reportsRequests());
        FakeKeys keys;
        FakeWindows windows;
        windows.shown = window();
        FakeReader reader;
        Paster paster(*clipboard, keys, windows, reader, fast());
        const DeliveryResult result = paster.deliver(Fixture().voice(QStringLiteral("hello")));

        QCOMPARE(result.ok, false);
        QCOMPARE(english(result), QStringLiteral("Copied. Press Ctrl+V."));
        QCOMPARE(keys.returns, 0);
        QFile stored(store);
        QVERIFY(stored.open(QIODevice::ReadOnly));
        QCOMPARE(stored.readAll(), QByteArray("hello"));
    }
};

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    DesktopPasteTests tests;
    return QTest::qExec(&tests, argc, argv);
}

#include "desktop_paste_tests.moc"
