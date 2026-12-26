// Screen context, pill geometry, clipboard bytes and voice-send paste.

#include <QFile>
#include <QJsonArray>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QtTest>

#include "core/screen.h"
#include "desktop/a11y/decode.h"
#include "desktop/a11y/reader.h"
#include "desktop/input/wtype.h"
#include "desktop/paste.h"
#include "desktop/targets.h"
#include "desktop/wayland/wl_clipboard.h"
#include "take/wire.h"
#include "ui/pill.h"

#include "support/fake_desktop.h"
#include "support/files.h"

using namespace support;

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

QByteArray fileBytes(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

class ShownWindow : public kivi::desktop::WindowTracker {
public:
    std::optional<FocusedWindow> current() override { return shown; }
    kivi::desktop::Identity identity() const override { return kivi::desktop::Identity::Full; }
    std::optional<FocusedWindow> shown;
};

class QuietReader : public kivi::desktop::AccessibilityReader {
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

kivi::desktop::PasteTimings fastTimings() {
    kivi::desktop::PasteTimings timings;
    timings.sensitiveFocus = 20;
    timings.readersQuiet = 0;
    timings.readersMax = 5;
    timings.keyRelease = 5;
    timings.shortcutHeld = 5;
    timings.modifierRelease = 0;
    timings.confirm = 40;
    timings.settle = 0;
    return timings;
}

class ScriptedWindows : public kivi::desktop::WindowTracker {
public:
    std::optional<FocusedWindow> current() override {
        ++lookups;
        if (!script.isEmpty())
            return script.takeFirst();
        return shown;
    }
    kivi::desktop::Identity identity() const override { return kivi::desktop::Identity::Full; }

    std::optional<FocusedWindow> shown;
    QList<std::optional<FocusedWindow>> script;
    int lookups = 0;
};

class FocusReader : public kivi::desktop::AccessibilityReader {
public:
    Kivi::SensitiveFocus sensitivity(const std::optional<FocusedWindow> &, int) override { return focus; }
    Selection selection(const std::optional<FocusedWindow> &, int) override { return {}; }
    Kivi::ScreenContext screenContext(const std::optional<FocusedWindow> &, int) override { return {}; }
    FieldState focusedField(const std::optional<FocusedWindow> &, int) override { return {}; }
    bool selectText(const std::optional<FocusedWindow> &, const QString &, int, int, int) override { return false; }
    std::optional<FocusedWindow> activeWindow(int) override { return std::nullopt; }

    Kivi::SensitiveFocus focus = Kivi::SensitiveFocus::Clear;
};

class RecordingClipboard : public kivi::desktop::Clipboard {
public:
    kivi::desktop::ClipboardContent save() override { return saved; }
    bool own(const kivi::desktop::Formats &formats) override {
        owned = formats;
        owner = true;
        return ownOk;
    }
    bool clear() override {
        owner = false;
        owned.clear();
        return true;
    }
    bool owns() override { return owner; }
    bool reportsRequests() const override { return true; }
    quint64 requests() const override { return requestCount; }
    std::optional<QString> text() override { return std::nullopt; }
    void setWatched(bool) override {}
    void readByApp() { ++requestCount; }

    kivi::desktop::ClipboardContent saved{{}, true};
    kivi::desktop::Formats owned;
    bool owner = false;
    bool ownOk = true;
    quint64 requestCount = 0;
};

class RecordingKeys : public kivi::desktop::KeySender {
public:
    bool ready(Message *) override { return true; }
    bool paste(const std::optional<FocusedWindow> &, bool terminal) override {
        pastes.append(terminal);
        if (onPaste)
            onPaste();
        return pasteOk;
    }
    bool copy(const FocusedWindow &, bool) override { return true; }
    bool pressReturn(const FocusedWindow &) override {
        ++returns;
        return returnOk;
    }
    std::optional<bool> modifiersHeld() override { return false; }

    QList<bool> pastes;
    int returns = 0;
    bool pasteOk = true;
    bool returnOk = true;
    std::function<void()> onPaste;
};

QString heldText(const RecordingClipboard &clipboard) {
    const kivi::desktop::Formats &formats = clipboard.owner ? clipboard.owned : clipboard.saved.formats;
    for (const kivi::desktop::Format &format : formats) {
        if (format.mime == QLatin1String("text/plain"))
            return QString::fromUtf8(format.data);
    }
    return {};
}

struct SendRig {
    RecordingClipboard clipboard;
    RecordingKeys keys;
    ScriptedWindows windows;
    FocusReader reader;
    kivi::desktop::Paster paster{clipboard, keys, windows, reader, fastTimings()};
    FocusedWindow target = window();

    SendRig() {
        windows.shown = target;
        clipboard.saved = {kivi::desktop::textFormats(QStringLiteral("previous")), true};
    }

    void reset() {
        keys.pastes.clear();
        keys.returns = 0;
        keys.pasteOk = true;
        keys.returnOk = true;
        keys.onPaste = {};
        windows.script.clear();
        windows.shown = target;
        windows.lookups = 0;
        reader.focus = Kivi::SensitiveFocus::Clear;
        clipboard.saved = {kivi::desktop::textFormats(QStringLiteral("previous")), true};
        clipboard.owned.clear();
        clipboard.owner = false;
        clipboard.ownOk = true;
        clipboard.requestCount = 0;
    }

    Delivery voice(const QString &text, bool submit) const {
        Delivery delivery;
        delivery.text = text;
        delivery.target = target;
        delivery.pressReturn = submit;
        return delivery;
    }

    void confirmPaste() {
        keys.onPaste = [this] { clipboard.readByApp(); };
    }
};

} // namespace

class DesktopTests : public QObject {
    Q_OBJECT

private slots:
    void screenContextJsonAndRoles() {
        QCOMPARE(kivi::desktop::axRole(QStringLiteral("entry"), {}), QStringLiteral("AXTextField"));
        QCOMPARE(kivi::desktop::axRole(QStringLiteral("label"), {}), QStringLiteral("AXStaticText"));
        QCOMPARE(kivi::desktop::axRole(QStringLiteral("filler"), {}), QStringLiteral("AXGroup"));
        QCOMPARE(kivi::desktop::axRole(QStringLiteral("push button"), {}), QStringLiteral("AXButton"));
        QVERIFY(Kivi::screenContextJson(Kivi::ScreenContext()).isEmpty());

        Kivi::ScreenContext context;
        context.hasFocusedField = true;
        context.focusedField.appPid = 123;
        context.focusedField.appBundleId = QStringLiteral("telegramdesktop");
        context.focusedField.appLocalizedName = QStringLiteral("TelegramDesktop");
        context.focusedField.role = QStringLiteral("AXTextField");
        context.focusedField.title = QStringLiteral("Message");
        context.focusedField.value = QStringLiteral("hello world");
        context.focusedField.description = QStringLiteral("Type a message");
        context.focusedField.identifier = QStringLiteral("msg-input");
        context.hasCursorContext = true;
        context.cursorContext.textBefore = QStringLiteral("hello ");
        context.cursorContext.textAfter = QStringLiteral(" world");
        Kivi::ScreenNode node;
        node.bundleId = QStringLiteral("telegramdesktop");
        node.appName = QStringLiteral("TelegramDesktop");
        node.role = QStringLiteral("AXButton");
        node.title = QStringLiteral("Send");
        node.depth = 2;
        node.hasFrame = true;
        node.frame = Kivi::ScreenFrame{1, 2, 3, 4};
        node.hasIsFocused = true;
        node.isFocused = false;
        node.hasIsSelected = true;
        node.isSelected = false;
        context.screenNodes.append(node);

        const QJsonObject json = Kivi::screenContextJson(context);
        const QJsonObject field = json.value(QStringLiteral("focused_field")).toObject();
        QCOMPARE(field.value(QStringLiteral("app_pid")).toInt(), 123);
        QCOMPARE(field.value(QStringLiteral("app_bundle_id")).toString(), QStringLiteral("telegramdesktop"));
        QCOMPARE(field.value(QStringLiteral("role")).toString(), QStringLiteral("AXTextField"));
        QCOMPARE(field.value(QStringLiteral("title")).toString(), QStringLiteral("Message"));
        QCOMPARE(field.value(QStringLiteral("value")).toString(), QStringLiteral("hello world"));
        QCOMPARE(field.value(QStringLiteral("description")).toString(), QStringLiteral("Type a message"));
        QCOMPARE(field.value(QStringLiteral("identifier")).toString(), QStringLiteral("msg-input"));
        const QJsonObject cursor = json.value(QStringLiteral("cursor_context")).toObject();
        QCOMPARE(cursor.value(QStringLiteral("text_before")).toString(), QStringLiteral("hello "));
        QCOMPARE(cursor.value(QStringLiteral("text_after")).toString(), QStringLiteral(" world"));
        const QJsonArray nodes = json.value(QStringLiteral("screen_nodes")).toArray();
        QCOMPARE(nodes.size(), 1);
        const QJsonObject nodeJson = nodes.first().toObject();
        QCOMPARE(nodeJson.value(QStringLiteral("bundle_id")).toString(), QStringLiteral("telegramdesktop"));
        QCOMPARE(nodeJson.value(QStringLiteral("role")).toString(), QStringLiteral("AXButton"));
        QCOMPARE(nodeJson.value(QStringLiteral("title")).toString(), QStringLiteral("Send"));
        QCOMPARE(nodeJson.value(QStringLiteral("depth")).toInt(), 2);
        QCOMPARE(nodeJson.value(QStringLiteral("is_focused")).toBool(), false);
        QCOMPARE(nodeJson.value(QStringLiteral("is_selected")).toBool(), false);
        QCOMPARE(nodeJson.value(QStringLiteral("frame")).toObject().value(QStringLiteral("width")).toDouble(), 3.0);

        const QJsonObject eos = kivi::take::endOfSpeechMessage(QStringLiteral("trace"), QString(), QString(),
                                                               QJsonObject(), context);
        QCOMPARE(eos.value(QStringLiteral("focused_field")).toObject().value(QStringLiteral("value")).toString(),
                 QStringLiteral("hello world"));
        QCOMPARE(eos.value(QStringLiteral("cursor_context")).toObject().value(QStringLiteral("text_before")).toString(),
                 QStringLiteral("hello "));
        QCOMPARE(eos.value(QStringLiteral("screen_nodes")).toArray().size(), 1);

        QCOMPARE(kivi::desktop::axRole(QStringLiteral("text"), {}), QStringLiteral("AXTextField"));
    }

    void endOfSpeechOmitsAnEmptyManifest() {
        const QJsonObject eos = kivi::take::endOfSpeechMessage(QStringLiteral("trace"), QString(), QString(),
                                                               QJsonObject(), Kivi::ScreenContext());
        QVERIFY(!eos.contains(QStringLiteral("audio_manifest")));
    }

    void audioLevelCuesAndPillGeometry() {
        QCOMPARE(KiviPill::windowSize(1.3), QSize(90, 39));
        QCOMPARE(KiviPill::layerMargins(1.3, true, 1920), QMargins(915, 21, 0, 0));
        QCOMPARE(KiviPill::layerMargins(1.3, false, 1920), QMargins(915, 0, 0, 5));
    }

    void editRequestHelpers() {
        ScopedEnv bus("AT_SPI_BUS_ADDRESS", "unix:path=/tmp/kivi-desktop-no-bus");
        const auto reader = kivi::desktop::makeAtspiReader();
        const Selection selection = reader->selection(FocusedWindow{}, 100);
        QVERIFY(selection.text.isEmpty());
        QVERIFY(!selection.sensitive);
    }

    void pasteSafetyHelpers() {
        QTemporaryDir dir;
        const QString clip = dir.filePath(QStringLiteral("clip"));
        QVERIFY(write(clip, "plain"));
        QVERIFY(writeExecutable(dir.filePath(QStringLiteral("wl-paste")),
                                fakeWlPaste(clip, "text/plain\nimage/png\ntext/plain\n")));
        QVERIFY(writeExecutable(dir.filePath(QStringLiteral("wl-copy")), "#!/bin/bash\ncat >/dev/null\n"));
        ScopedEnv path("PATH", (dir.path() + ":" + qEnvironmentVariable("PATH")).toUtf8());
        const auto clipboard = kivi::desktop::makeWlClipboard();
        const kivi::desktop::ClipboardContent saved = clipboard->save();
        QStringList mimes;
        for (const kivi::desktop::Format &format : saved.formats)
            mimes.append(format.mime);
        QCOMPARE(mimes.size(), 2);
        QVERIFY(mimes.contains(QStringLiteral("text/plain")));
        QVERIFY(mimes.contains(QStringLiteral("image/png")));
    }

    void clipboardReadsKeepExactBytes() {
        QTemporaryDir dir;
        const QString clip = dir.filePath(QStringLiteral("clip"));
        const QString slow = dir.filePath(QStringLiteral("slow"));
        const QString log = dir.filePath(QStringLiteral("wtype.log"));
        QVERIFY(write(clip, "previous"));
        QVERIFY(writeExecutable(dir.filePath(QStringLiteral("wl-paste")), fakeWlPaste(clip)));
        QVERIFY(writeExecutable(dir.filePath(QStringLiteral("wl-copy")),
                                "#!/bin/bash\ncat > '" + clip.toUtf8() + "'\n"));
        QVERIFY(writeExecutable(dir.filePath(QStringLiteral("wtype")),
                                "#!/bin/bash\nprintf '%s\\n' \"$*\" >> '" + log.toUtf8() + "'\n"
                                "[ -f '" + slow.toUtf8() + "' ] || exit 0\n"
                                "(sleep 0.2; printf copied > '" + clip.toUtf8() + "') >/dev/null 2>&1 &\n"));
        ScopedEnv path("PATH", (dir.path() + ":" + qEnvironmentVariable("PATH")).toUtf8());

        ShownWindow windows;
        windows.shown = window();
        QuietReader reader;
        auto clipboard = kivi::desktop::makeWlClipboard();
        auto keys = kivi::desktop::makeWtypeKeys();
        kivi::desktop::Paster paster(*clipboard, *keys, windows, reader, fastTimings());

        QFile::remove(log);
        const CopyProbe unchanged = paster.copySelection(*windows.shown, false, 150);
        QCOMPARE(unchanged.outcome, CopyProbe::Nothing);
        QVERIFY(unchanged.text.isEmpty());
        QCOMPARE(fileBytes(clip), QByteArray("previous"));
        QVERIFY(QString::fromUtf8(fileBytes(log)).contains(QStringLiteral("-k c")));

        QVERIFY(write(slow, ""));
        QFile::remove(log);
        const CopyProbe copied = paster.copySelection(*windows.shown, false, 2000);
        QCOMPARE(copied.outcome, CopyProbe::Text);
        QCOMPARE(copied.text, QStringLiteral("copied"));
        QCOMPARE(fileBytes(clip), QByteArray("previous"));

        QVERIFY(write(clip, "line\n"));
        const kivi::desktop::ClipboardContent text = clipboard->save();
        QVERIFY(text.restorable());
        QCOMPARE(text.formats.first().data, QByteArray("line\n"));
        QVERIFY(write(clip, "other"));
        QVERIFY(clipboard->own(text.formats));
        QCOMPARE(fileBytes(clip), QByteArray("line\n"));

        const QByteArray image("\x89PNG\r\n\x1a\n\0\xff\n", 11);
        QVERIFY(writeExecutable(dir.filePath(QStringLiteral("wl-paste")), fakeWlPaste(clip, "image/png")));
        QVERIFY(write(clip, image));
        const kivi::desktop::ClipboardContent picture = clipboard->save();
        QCOMPARE(picture.formats.first().data, image);
        QVERIFY(write(clip, "gone"));
        QVERIFY(clipboard->own(picture.formats));
        QCOMPARE(fileBytes(clip), image);
    }

    void clipboardSelectionIgnoresUnchangedClipboard_data() {
        QTest::addColumn<QByteArray>("types");
        QTest::addColumn<int>("size");
        QByteArray sixteen = "text/html\n";
        for (int i = 0; i < 15; ++i)
            sixteen += "application/x-" + QByteArray::number(i) + "\n";
        QTest::newRow("plain text after the 16th type") << sixteen + "text/plain;charset=utf-8" << 6;
        QTest::newRow("plain text over 4 MB")
            << QByteArray("text/html\ntext/plain;charset=utf-8") << 5 * 1024 * 1024;
        QTest::newRow("plain text past 8 MB in total")
            << QByteArray("application/x-a\napplication/x-b\ntext/html\ntext/plain;charset=utf-8")
            << 3 * 1024 * 1024;
        QTest::newRow("no plain text") << QByteArray("text/html") << 6;
        QTest::newRow("image only") << QByteArray("image/png") << 6;
    }

    void clipboardSelectionIgnoresUnchangedClipboard() {
        QFETCH(QByteArray, types);
        QFETCH(int, size);
        QTemporaryDir dir;
        const QString clip = dir.filePath(QStringLiteral("clip"));
        QVERIFY(write(clip, QByteArray(size, 's')));
        QVERIFY(writeExecutable(dir.filePath(QStringLiteral("wl-paste")), fakeWlPaste(clip, types)));
        QVERIFY(writeExecutable(dir.filePath(QStringLiteral("wl-copy")), "#!/bin/bash\ncat >/dev/null\n"));
        QVERIFY(writeExecutable(dir.filePath(QStringLiteral("wtype")), "#!/bin/bash\nexit 0\n"));
        ScopedEnv path("PATH", (dir.path() + ":" + qEnvironmentVariable("PATH")).toUtf8());

        ShownWindow windows;
        windows.shown = window();
        QuietReader reader;
        auto clipboard = kivi::desktop::makeWlClipboard();
        auto keys = kivi::desktop::makeWtypeKeys();
        kivi::desktop::Paster paster(*clipboard, *keys, windows, reader, fastTimings());
        const CopyProbe probe = paster.copySelection(*windows.shown, false, 80);
        QCOMPARE(probe.outcome, CopyProbe::Nothing);
        QVERIFY(probe.text.isEmpty());
        QCOMPARE(fileBytes(clip), QByteArray(size, 's'));
    }

    void voiceSendPlatformPaste() {
        SendRig rig;
        const QString still = QStringLiteral("The active window changed. Your text is still in Kivi.");
        const QString pastedElsewhere =
            QStringLiteral("Kivi pasted the text but did not press Enter because the active window changed.");
        const QString wontPaste =
            QStringLiteral("Kivi won't paste into a password or sensitive field. Copy it from Kivi if you need it.");
        const QString pastedSensitive =
            QStringLiteral("Kivi pasted the text but did not press Enter in a password or sensitive field.");
        const QString unverified =
            QStringLiteral("Kivi couldn't verify the focused field, so it did not paste or press Enter.");
        const QString noTerminal = QStringLiteral("Kivi won't press Enter in a terminal.");

        rig.confirmPaste();
        DeliveryResult result = rig.paster.deliver(rig.voice(QStringLiteral("plain"), false));
        QVERIFY(result.ok);
        QVERIFY(result.error.isEmpty());
        QVERIFY(!result.submitted);
        QCOMPARE(rig.keys.pastes, QList<bool>{false});
        QCOMPARE(rig.keys.returns, 0);
        QCOMPARE(heldText(rig.clipboard), QStringLiteral("previous"));

        rig.reset();
        rig.confirmPaste();
        result = rig.paster.deliver(rig.voice(QStringLiteral("hello"), true));
        QVERIFY(result.ok);
        QVERIFY(result.submitted);
        QVERIFY(result.error.isEmpty());
        QCOMPARE(rig.keys.pastes, QList<bool>{false});
        QCOMPARE(rig.keys.returns, 1);
        QCOMPARE(heldText(rig.clipboard), QStringLiteral("previous"));

        rig.reset();
        result = rig.paster.deliver(rig.voice(QString(), true));
        QVERIFY(result.ok);
        QVERIFY(result.submitted);
        QVERIFY(rig.keys.pastes.isEmpty());
        QCOMPARE(rig.keys.returns, 1);
        QCOMPARE(heldText(rig.clipboard), QStringLiteral("previous"));

        rig.reset();
        rig.windows.shown = window("firefox", "Chat", "0xdef");
        result = rig.paster.deliver(rig.voice(QStringLiteral("hello"), true));
        QVERIFY(!result.ok);
        QCOMPARE(result.error.english(), still);
        QVERIFY(rig.keys.pastes.isEmpty());
        QCOMPARE(rig.keys.returns, 0);
        Delivery strict = rig.voice(QStringLiteral("hello"), false);
        strict.requireSameWindow = true;
        result = rig.paster.deliver(strict);
        QVERIFY(!result.ok);
        QCOMPARE(result.error.english(), still);
        QVERIFY(rig.keys.pastes.isEmpty());

        rig.reset();
        rig.target = window("org.keepassxc.KeePassXC", "Vault");
        rig.windows.shown = rig.target;
        result = rig.paster.deliver(rig.voice(QStringLiteral("hello"), true));
        QVERIFY(!result.ok);
        QCOMPARE(result.error.english(), wontPaste);
        QVERIFY(rig.keys.pastes.isEmpty());
        QCOMPARE(heldText(rig.clipboard), QStringLiteral("previous"));
        rig.target = window();

        rig.reset();
        rig.reader.focus = Kivi::SensitiveFocus::Sensitive;
        result = rig.paster.deliver(rig.voice(QStringLiteral("secret"), true));
        QVERIFY(!result.ok);
        QCOMPARE(result.error.english(), wontPaste);
        QVERIFY(rig.keys.pastes.isEmpty());
        QCOMPARE(heldText(rig.clipboard), QStringLiteral("previous"));
        result = rig.paster.deliver(rig.voice(QString(), true));
        QVERIFY(!result.ok);
        QCOMPARE(result.error.english(), wontPaste);
        QVERIFY(rig.keys.pastes.isEmpty());

        rig.reset();
        rig.reader.focus = Kivi::SensitiveFocus::Unknown;
        result = rig.paster.deliver(rig.voice(QStringLiteral("secret"), true));
        QVERIFY(!result.ok);
        QCOMPARE(result.error.english(), unverified);
        QVERIFY(rig.keys.pastes.isEmpty());
        QCOMPARE(heldText(rig.clipboard), QStringLiteral("previous"));
        result = rig.paster.deliver(rig.voice(QString(), true));
        QVERIFY(!result.ok);
        QCOMPARE(result.error.english(), unverified);
        QVERIFY(rig.keys.pastes.isEmpty());

        rig.reset();
        rig.reader.focus = Kivi::SensitiveFocus::Unknown;
        Delivery unverifiedSend = rig.voice(QStringLiteral("secret"), true);
        unverifiedSend.allowUnverifiedFocus = true;
        rig.confirmPaste();
        result = rig.paster.deliver(unverifiedSend);
        QVERIFY(result.ok);
        QVERIFY(result.submitted);
        QCOMPARE(rig.keys.pastes, QList<bool>{false});
        QCOMPARE(rig.keys.returns, 1);
        QCOMPARE(heldText(rig.clipboard), QStringLiteral("previous"));
        rig.reset();
        rig.reader.focus = Kivi::SensitiveFocus::Unknown;
        Delivery unverifiedReturn = rig.voice(QString(), true);
        unverifiedReturn.allowUnverifiedFocus = true;
        result = rig.paster.deliver(unverifiedReturn);
        QVERIFY(result.ok);
        QVERIFY(result.submitted);
        QVERIFY(rig.keys.pastes.isEmpty());
        QCOMPARE(rig.keys.returns, 1);

        rig.reset();
        rig.confirmPaste();
        rig.keys.onPaste = [&rig] {
            rig.clipboard.readByApp();
            rig.reader.focus = Kivi::SensitiveFocus::Sensitive;
        };
        result = rig.paster.deliver(rig.voice(QStringLiteral("secret"), true));
        QVERIFY(result.ok);
        QVERIFY(!result.submitted);
        QCOMPARE(result.error.english(), pastedSensitive);
        QCOMPARE(rig.keys.pastes, QList<bool>{false});
        QCOMPARE(rig.keys.returns, 0);
        QCOMPARE(heldText(rig.clipboard), QStringLiteral("previous"));

        rig.reset();
        rig.target = window("kitty", "shell");
        rig.windows.shown = rig.target;
        result = rig.paster.deliver(rig.voice(QStringLiteral("term"), true));
        QVERIFY(!result.ok);
        QCOMPARE(result.error.english(), noTerminal);
        QVERIFY(rig.keys.pastes.isEmpty());

        rig.reset();
        rig.target = window("kitty", "shell");
        rig.windows.shown = rig.target;
        Delivery terminalStrict = rig.voice(QStringLiteral("term"), false);
        terminalStrict.requireSameWindow = true;
        rig.confirmPaste();
        result = rig.paster.deliver(terminalStrict);
        QVERIFY(result.ok);
        QVERIFY(!result.submitted);
        QCOMPARE(rig.keys.pastes, QList<bool>{true});
        QCOMPARE(rig.keys.returns, 0);
        QCOMPARE(heldText(rig.clipboard), QStringLiteral("previous"));

        rig.reset();
        rig.target = window("kitty", "shell");
        rig.windows.shown = rig.target;
        Delivery terminalSend = rig.voice(QStringLiteral("term"), true);
        terminalSend.allowTerminalReturn = true;
        rig.confirmPaste();
        result = rig.paster.deliver(terminalSend);
        QVERIFY(result.ok);
        QVERIFY(result.submitted);
        QCOMPARE(rig.keys.pastes, QList<bool>{true});
        QCOMPARE(rig.keys.returns, 1);
        QCOMPARE(heldText(rig.clipboard), QStringLiteral("previous"));
        rig.target = window();

        rig.reset();
        rig.confirmPaste();
        rig.keys.onPaste = [&rig] {
            rig.clipboard.readByApp();
            rig.windows.shown = window("firefox", "Chat", "0xdef");
        };
        result = rig.paster.deliver(rig.voice(QStringLiteral("hello"), true));
        QVERIFY(result.ok);
        QVERIFY(!result.submitted);
        QCOMPARE(result.error.english(), pastedElsewhere);
        QCOMPARE(rig.keys.pastes, QList<bool>{false});
        QCOMPARE(rig.keys.returns, 0);
        QCOMPARE(heldText(rig.clipboard), QStringLiteral("previous"));

        rig.reset();
        rig.confirmPaste();
        rig.keys.onPaste = [&rig] {
            rig.clipboard.readByApp();
            rig.windows.shown->title = QStringLiteral("Chat*");
        };
        result = rig.paster.deliver(rig.voice(QStringLiteral("hello"), true));
        QVERIFY(result.ok);
        QVERIFY(result.submitted);
        QVERIFY(result.error.isEmpty());
        QCOMPARE(heldText(rig.clipboard), QStringLiteral("previous"));

        rig.reset();
        rig.windows.script = {window(), window("firefox", "Chat", "0xdef")};
        result = rig.paster.deliver(rig.voice(QStringLiteral("hello"), true));
        QVERIFY(!result.ok);
        QCOMPARE(result.error.english(), still);
        QVERIFY(rig.keys.pastes.isEmpty());
        QCOMPARE(heldText(rig.clipboard), QStringLiteral("previous"));

        rig.reset();
        rig.windows.script = {window(), window("firefox", "Chat", "0xdef")};
        result = rig.paster.deliver(rig.voice(QString(), true));
        QVERIFY(!result.ok);
        QCOMPARE(result.error.english(), still);
        QVERIFY(rig.keys.pastes.isEmpty());
        QCOMPARE(rig.keys.returns, 0);

        rig.reset();
        rig.windows.script = {window(), window(), window(), window("firefox", "Chat", "0xdef")};
        rig.confirmPaste();
        result = rig.paster.deliver(rig.voice(QStringLiteral("hello"), true));
        QVERIFY(result.ok);
        QVERIFY(!result.submitted);
        QCOMPARE(result.error.english(), pastedElsewhere);
        QCOMPARE(rig.keys.pastes, QList<bool>{false});
        QCOMPARE(heldText(rig.clipboard), QStringLiteral("previous"));

        rig.reset();
        rig.windows.shown = window("firefox", "Other");
        result = rig.paster.deliver(rig.voice(QStringLiteral("hello"), true));
        QVERIFY(!result.ok);
        QCOMPARE(result.error.english(), still);
        QVERIFY(rig.keys.pastes.isEmpty());

        rig.reset();
        rig.keys.pasteOk = false;
        result = rig.paster.deliver(rig.voice(QStringLiteral("hello"), true));
        QVERIFY(!result.ok);
        QVERIFY(!result.submitted);
        QCOMPARE(result.error.english(), QStringLiteral("Copied. Press Ctrl+V."));
        QCOMPARE(rig.keys.pastes, QList<bool>{false});
        QCOMPARE(rig.clipboard.owned, kivi::desktop::textFormats(QStringLiteral("hello")));

        rig.reset();
        rig.confirmPaste();
        rig.keys.returnOk = false;
        result = rig.paster.deliver(rig.voice(QStringLiteral("hello"), true));
        QVERIFY(result.ok);
        QVERIFY(!result.submitted);
        QVERIFY(result.error.english().contains(QStringLiteral("could not press Enter")));
        QCOMPARE(result.error.english(), QStringLiteral("Kivi pasted the text but could not press Enter."));
        QCOMPARE(heldText(rig.clipboard), QStringLiteral("previous"));
        QCOMPARE(rig.keys.pastes.size(), 1);
        QCOMPARE(rig.keys.returns, 1);

        rig.reset();
        Delivery missing = rig.voice(QStringLiteral("hello"), true);
        missing.target->id.clear();
        result = rig.paster.deliver(missing);
        QVERIFY(!result.ok);
        QCOMPARE(result.error.english(), QStringLiteral("Kivi needs a verified window before pressing Enter."));
        QVERIFY(rig.keys.pastes.isEmpty());
        QCOMPARE(rig.keys.returns, 0);
    }
};

QTEST_MAIN(DesktopTests)
#include "desktop_tests.moc"
