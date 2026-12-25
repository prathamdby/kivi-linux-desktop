// Focused window, clipboard, paste, screen reading and theme.

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonObject>
#include <QLocalServer>
#include <QLocalSocket>
#include <QTemporaryDir>
#include <QThread>
#include <QtTest>

#include "audio/cues.h"
#include "service/daemon.h"
#include "ui/pill.h"
#include "audio/playback.h"
#include "desktop/platform.h"
#include "take/protocol.h"
#include "desktop/screencontext.h"
#include "ui/theme.h"

#include "support/atspi.h"
#include "support/fake_desktop.h"
#include "support/fake_servers.h"
#include "support/files.h"
#include "support/window.h"

using namespace support;

class DesktopTests : public QObject {
    Q_OBJECT

private slots:
    void screenContextJsonAndRoles() {
        QCOMPARE(Kivi::atspiRoleToAx(QStringLiteral("entry")), QStringLiteral("AXTextField"));
        QCOMPARE(Kivi::atspiRoleToAx(QStringLiteral("text")), QStringLiteral("AXTextArea"));
        QCOMPARE(Kivi::atspiRoleToAx(QStringLiteral("label")), QStringLiteral("AXStaticText"));
        QCOMPARE(Kivi::atspiRoleToAx(QStringLiteral("filler")), QStringLiteral("AXGroup"));
        QCOMPARE(Kivi::atspiRoleToAx(QStringLiteral("push button")), QStringLiteral("AXButton"));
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

        const QJsonObject eos = Kivi::buildEndOfSpeechJson(QStringLiteral("trace"), QString(), QString(),
                                                           QJsonObject(), false, context);
        QCOMPARE(eos.value(QStringLiteral("focused_field")).toObject().value(QStringLiteral("value")).toString(),
                 QStringLiteral("hello world"));
        QCOMPARE(eos.value(QStringLiteral("cursor_context")).toObject().value(QStringLiteral("text_before")).toString(),
                 QStringLiteral("hello "));
        QCOMPARE(eos.value(QStringLiteral("screen_nodes")).toArray().size(), 1);
    }

    void activeWindowParsingAndTerminals() {
        const ActiveWindow window = parseActiveWindow(QJsonObject{
            {QStringLiteral("class"), QStringLiteral("Alacritty")},
            {QStringLiteral("title"), QStringLiteral("zsh")},
            {QStringLiteral("address"), QStringLiteral("0xabc")},
            {QStringLiteral("pid"), 1234},
        });
        QVERIFY(window.valid);
        QCOMPARE(window.className, QStringLiteral("Alacritty"));
        QCOMPARE(window.title, QStringLiteral("zsh"));
        QCOMPARE(window.address, QStringLiteral("0xabc"));
        QCOMPARE(window.pid, qint64(1234));
        QVERIFY(!parseActiveWindow(QJsonObject()).valid);
        QVERIFY(isTerminalClass(QStringLiteral("Alacritty")));
        QVERIFY(isTerminalClass(QStringLiteral("org.wezfurlong.wezterm")));
        QVERIFY(isTerminalClass(QStringLiteral("org.gnome.Console")));
        QVERIFY(isTerminalClass(QStringLiteral("org.gnome.Ptyxis")));
        QVERIFY(isTerminalClass(QStringLiteral("xfce4-terminal")));
        QVERIFY(isTerminalClass(QStringLiteral("qterminal")));
        QVERIFY(isTerminalClass(QStringLiteral("kgx")));
        QVERIFY(!isTerminalClass(QStringLiteral("brave-origin")));
        QVERIFY(!isTerminalClass(QStringLiteral("steam")));
    }

    void audioLevelCuesAndPillGeometry() {
        QCOMPARE(KiviPill::windowSize(1.3), QSize(90, 39));
        QCOMPARE(KiviPill::layerMargins(1.3, true, 1920), QMargins(915, 21, 0, 0));
        QCOMPARE(KiviPill::layerMargins(1.3, false, 1920), QMargins(915, 0, 0, 5));
    }

    void editRequestHelpers() {
        Kivi::ScreenTarget empty;
        bool sensitive = true;
        QVERIFY(Kivi::captureSelectedText(empty, 100, &sensitive).isEmpty());
        QVERIFY(!sensitive);
    }

    void themeFallsBack() {
        QTemporaryDir dir;
        Theme theme(dir.path());
        QCOMPARE(theme.accent(), QColor("#BBD987"));
        QCOMPARE(theme.accentForeground(), QColor("#06070E"));
        QCOMPARE(theme.background(), QColor("#0C0E0C"));
        QCOMPARE(theme.foreground(), QColor("#E9E7DD"));
        QCOMPARE(theme.colors().value("sideBackground").value<QColor>(), QColor("#000000"));
        QCOMPARE(theme.colors().value("stateListening").value<QColor>(), QColor("#F8A86C"));
        QCOMPARE(theme.displayFont(), QStringLiteral("Space Grotesk SemiBold"));
        QVERIFY(!theme.light());
        QCOMPARE(theme.radius(), 0);
    }

    void themeReadsThePalette() {
        QTemporaryDir dir;
        QVERIFY(QDir(dir.path()).mkpath("theme"));
        QVERIFY(write(dir.path() + "/theme/colors.toml", "mode = \"light\"\n"
                                                         "theme_type = \"dark\"\n"
                                                         "accent = \"#112233\"\n"
                                                         "bg = #fafafa # paper\n"
                                                         "foreground = '#202020'\n"
                                                         "color1 = \"#aa0000\"\n"));

        Theme theme(dir.path());
        QCOMPARE(theme.accent(), QColor("#3F6220"));
        QCOMPARE(theme.accentForeground(), QColor("#FFFFFF"));
        QCOMPARE(theme.background(), QColor("#F6F3EA"));
        QCOMPARE(theme.foreground(), QColor("#20241F"));
        QCOMPARE(theme.colors().value("sideBackground").value<QColor>(), QColor("#F0ECE1"));
        QCOMPARE(theme.colors().value("sideRowSelected").value<QColor>(), QColor("#E2DCCF"));
        QCOMPARE(theme.colors().value("accentText").value<QColor>(), QColor("#254922"));
        QCOMPARE(theme.colors().value("accentWash").value<QColor>(), QColor("#E3EFD2"));
        QCOMPARE(theme.colors().value("danger").value<QColor>(), QColor("#B23A22"));
        QVERIFY(theme.light());
        QVERIFY(contrastRatio(theme.colors().value("accentText").value<QColor>(),
                              theme.colors().value("accentWash").value<QColor>()) >= 4.5);

        const auto verifyPalette = [&](const QVariantMap &palette) {
            const auto color = [&](const char *key) { return palette.value(key).value<QColor>(); };
            QVERIFY(contrastRatio(color("foreground"), color("background")) >= 7.0);
            QVERIFY(contrastRatio(color("accent"), color("background")) >= 4.5);
            QVERIFY(contrastRatio(color("accentForeground"), color("accent")) >= 4.5);
            QVERIFY(contrastRatio(color("accentText"), color("surface1")) >= 4.5);
            QVERIFY(contrastRatio(color("muted"), color("surface1")) >= 4.5);
            QVERIFY(contrastRatio(color("muted"), color("sideRowSelected")) >= 4.5);
            QVERIFY(contrastRatio(color("danger"), color("surface1")) >= 4.5);
            QVERIFY(contrastRatio(color("sideText"), color("sideBackground")) >= 7.0);
            QVERIFY(contrastRatio(color("sideSecondary"), color("sideBackground")) >= 4.5);
            QVERIFY(contrastRatio(color("border1"), color("surface1")) >= 1.25);
        };
        verifyPalette(theme.colors());

        theme.setAppearance(QStringLiteral("dark"));
        QCOMPARE(theme.appearance(), QStringLiteral("dark"));
        QVERIFY(!theme.light());
        QCOMPARE(theme.background(), QColor("#0C0E0C"));
        verifyPalette(theme.colors());
        theme.setAppearance(QStringLiteral("light"));
        QVERIFY(theme.light());
        theme.setAppearance(QStringLiteral("bogus"));
        QCOMPARE(theme.appearance(), QStringLiteral("system"));
        QVERIFY(theme.light());
    }

    void themeAsksHyprlandAgainOnlyWhenItReloads() {
        QTemporaryDir dir, hypr;
        const QString command = fakeHyprctl(hypr.path());
        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":4}"));
        QLocalServer events;
        QVERIFY(events.listen(hypr.filePath("events.sock")));

        Theme theme(dir.path(), nullptr, command, events.fullServerName());
        QTRY_VERIFY(events.hasPendingConnections());
        QLocalSocket *hyprland = events.nextPendingConnection();
        QTRY_COMPARE(lines(hypr.filePath("calls")), 2);
        QTRY_COMPARE(theme.radius(), 4);

        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":10}"));
        QTest::qWait(300);
        QCOMPARE(lines(hypr.filePath("calls")), 2);
        hyprland->write("activewindow>>kitty,~\nconfigrel");
        hyprland->flush();
        QTest::qWait(100);
        QCOMPARE(lines(hypr.filePath("calls")), 2);
        hyprland->write("oaded>>\n");
        QTRY_COMPARE(theme.radius(), 10);
        QCOMPARE(lines(hypr.filePath("calls")), 3);
    }

    void themeReachesHyprlandOnceItListens() {
        QTemporaryDir dir, hypr;
        const QString command = fakeHyprctl(hypr.path());
        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":4}"));
        Theme theme(dir.path(), nullptr, command, hypr.filePath("events.sock"));
        QTRY_COMPARE(theme.radius(), 4);

        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":8}"));
        QLocalServer events;
        QVERIFY(events.listen(hypr.filePath("events.sock")));
        QTRY_VERIFY_WITH_TIMEOUT(events.hasPendingConnections(), 5000);
        QTRY_COMPARE(theme.radius(), 8);
    }

    void pasteSafetyHelpers() {
        QCOMPARE(parseClipboardTypes(QByteArrayLiteral("text/plain\nimage/png\ntext/plain\n")).size(), 2);
        ActiveWindow passwordManager;
        passwordManager.className = QStringLiteral("org.keepassxc.KeePassXC");
        passwordManager.valid = true;
        QVERIFY(isSensitivePasteTarget(passwordManager));
        ActiveWindow terminal;
        terminal.className = QStringLiteral("kitty");
        terminal.title = QStringLiteral("shell");
        terminal.valid = true;
        QVERIFY(!isSensitivePasteTarget(terminal));
        ActiveWindow titleOnly;
        titleOnly.title = QStringLiteral("Enter your password");
        titleOnly.valid = true;
        QVERIFY(isSensitivePasteTarget(titleOnly));
        ActiveWindow expected;
        expected.className = QStringLiteral("firefox");
        expected.title = QStringLiteral("Compose");
        expected.pid = 4242;
        expected.valid = true;
        ActiveWindow current = expected;
        QVERIFY(pasteTargetsMatch(expected, current));
        current.pid = 4243;
        QVERIFY(!pasteTargetsMatch(expected, current));
        current = expected;
        current.className = QStringLiteral("chromium");
        QVERIFY(!pasteTargetsMatch(expected, current));

        ActiveWindow addressed = expected;
        addressed.address = QStringLiteral("0xabc");
        QVERIFY(pasteTargetsMatchStrict(addressed, addressed));
        QVERIFY(pasteTargetsMatchStable(addressed, addressed));
        QVERIFY(pasteTargetsMatch(addressed, addressed));
        current = addressed;
        current.address = QStringLiteral("0xdef");
        QVERIFY(!pasteTargetsMatchStrict(addressed, current));
        QVERIFY(!pasteTargetsMatchStable(addressed, current));
        current = addressed;
        current.title = QStringLiteral("Other");
        QVERIFY(!pasteTargetsMatchStrict(addressed, current));
        QVERIFY(pasteTargetsMatchStable(addressed, current));
        current = addressed;
        current.title.clear();
        QVERIFY(!pasteTargetsMatchStrict(addressed, current));
        QVERIFY(pasteTargetsMatchStable(addressed, current));
        current = addressed;
        current.pid = 4243;
        QVERIFY(!pasteTargetsMatchStrict(addressed, current));
        current = addressed;
        current.className = QStringLiteral("chromium");
        QVERIFY(!pasteTargetsMatchStrict(addressed, current));
        current = addressed;
        current.address.clear();
        QVERIFY(!pasteTargetsMatchStrict(addressed, current));
    }

    void clipboardReadsKeepExactBytes() {
        QTemporaryDir dir;
        const QString clipboardFile = dir.path() + "/clipboard";
        const QString slowCopy = dir.path() + "/slow-copy";
        QVERIFY(writeExecutable(dir.path() + "/wl-paste", fakeWlPaste(clipboardFile)));
        QVERIFY(writeExecutable(dir.path() + "/wl-copy",
                                "#!/bin/bash\ncat > '" + clipboardFile.toUtf8() + "'\n"));
        QVERIFY(writeExecutable(dir.path() + "/wtype",
                                "#!/bin/bash\n[ -f '" + slowCopy.toUtf8() + "' ] || exit 0\n"
                                "(sleep 0.2; printf copied > '" + clipboardFile.toUtf8() + "') >/dev/null 2>&1 &\n"));
        ScopedEnv pathEnv("PATH", (dir.path() + ":" + qEnvironmentVariable("PATH")).toUtf8());
        auto clipboard = [&] {
            QFile file(clipboardFile);
            return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
        };

        QVERIFY(write(clipboardFile, "previous"));
        QCOMPARE(captureClipboardSelection(ActiveWindow{}), QString());
        QCOMPARE(clipboard(), QByteArray("previous"));

        QVERIFY(write(slowCopy, ""));
        QCOMPARE(captureClipboardSelection(ActiveWindow{}, 2000), QStringLiteral("copied"));
        QCOMPARE(clipboard(), QByteArray("previous"));

        QVERIFY(write(clipboardFile, "line\n"));
        QVERIFY(restoreClipboardSnapshot(snapshotClipboard()));
        QCOMPARE(clipboard(), QByteArray("line\n"));

        const QByteArray image("\x89PNG\r\n\x1a\n\0\xff\n", 11);
        QVERIFY(writeExecutable(dir.path() + "/wl-paste", fakeWlPaste(clipboardFile, "image/png")));
        QVERIFY(write(clipboardFile, image));
        QVERIFY(restoreClipboardSnapshot(snapshotClipboard()));
        QCOMPARE(clipboard(), image);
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
        const QString clipboardFile = dir.path() + "/clipboard";
        QVERIFY(write(clipboardFile, QByteArray(size, 's')));
        QVERIFY(writeExecutable(dir.path() + "/wl-paste", fakeWlPaste(clipboardFile, types)));
        QVERIFY(writeExecutable(dir.path() + "/wl-copy", "#!/bin/bash\ncat >/dev/null\n"));
        QVERIFY(writeExecutable(dir.path() + "/wtype", "#!/bin/bash\n"));
        ScopedEnv pathEnv("PATH", (dir.path() + ":" + qEnvironmentVariable("PATH")).toUtf8());
        QVERIFY(captureClipboardSelection(ActiveWindow{}).isEmpty());
    }

    void voiceSendPlatformPaste() {
        QTemporaryDir dir;
        QVERIFY(QDir(dir.path()).mkpath("bin"));
        const QString bin = dir.path() + "/bin";
        const QString hyprFile = dir.path() + "/activewindow.json";
        const QString hyprAfter = dir.path() + "/activewindow-after.json";
        const QString hyprTitleAfter = dir.path() + "/activewindow-title-after.json";
        const QString hyprSwitchAfter = dir.path() + "/activewindow-switch-after.json";
        const QString hyprCount = dir.path() + "/hypr-count";
        const QString hyprThreshold = dir.path() + "/hypr-threshold";
        const QString clipboardFile = dir.path() + "/clipboard";
        const QString wtypeLog = dir.path() + "/wtype.log";
        const QString failPaste = dir.path() + "/fail-paste";
        const QString failReturn = dir.path() + "/fail-return";
        const QString mutateAfter = dir.path() + "/mutate-after-paste";
        const QString mutateTitleAfter = dir.path() + "/mutate-title-after-paste";
        QVERIFY(write(hyprFile, R"({"address":"0xabc","class":"firefox","title":"Chat","pid":4242})"));
        QVERIFY(write(hyprAfter, R"({"address":"0xdef","class":"firefox","title":"Chat","pid":4242})"));
        QVERIFY(write(hyprTitleAfter, R"({"address":"0xabc","class":"firefox","title":"Chat*","pid":4242})"));
        QVERIFY(write(clipboardFile, "previous"));
        QVERIFY(writeExecutable(
            bin + "/hyprctl",
            "#!/bin/bash\n"
            "if [ -f '" + hyprThreshold.toUtf8() + "' ]; then\n"
            "  n=$(cat '" + hyprCount.toUtf8() + "' 2>/dev/null || echo 0)\n"
            "  n=$((n+1))\n"
            "  echo $n > '" + hyprCount.toUtf8() + "'\n"
            "  threshold=$(cat '" + hyprThreshold.toUtf8() + "')\n"
            "  if [ \"$n\" -ge \"$threshold\" ]; then cat '" + hyprSwitchAfter.toUtf8() + "'; exit 0; fi\n"
            "fi\n"
            "cat '" + hyprFile.toUtf8() + "'\n"));
        QVERIFY(writeExecutable(bin + "/wl-paste", fakeWlPaste(clipboardFile)));
        QVERIFY(writeExecutable(bin + "/wl-copy",
                                "#!/bin/bash\ncat > '" + clipboardFile.toUtf8() + "'\nexit 0\n"));
        QVERIFY(writeExecutable(
            bin + "/wtype",
            "#!/bin/bash\nprintf '%s\\n' \"$*\" >> '" + wtypeLog.toUtf8() + "'\n"
            "case \"$*\" in\n"
            "  *Return*) if [ -f '" + failReturn.toUtf8() + "' ]; then exit 1; fi ;;\n"
            "  *) if [ -f '" + failPaste.toUtf8() + "' ]; then exit 1; fi ;;\n"
            "esac\n"
            "if [[ \"$*\" == *\"-k v\"* ]] && [ -f '" + mutateAfter.toUtf8() + "' ]; then\n"
            "  cp '" + hyprAfter.toUtf8() + "' '" + hyprFile.toUtf8() + "'\n"
            "fi\n"
            "if [[ \"$*\" == *\"-k v\"* ]] && [ -f '" + mutateTitleAfter.toUtf8() + "' ]; then\n"
            "  cp '" + hyprTitleAfter.toUtf8() + "' '" + hyprFile.toUtf8() + "'\n"
            "fi\nexit 0\n"));

        MockAtspiBus atspi;
        QString atspiError;
        QVERIFY2(atspi.start(&atspiError), qPrintable(atspiError));
        ScopedEnv pathEnv("PATH", (bin + ":" + qEnvironmentVariable("PATH")).toUtf8());
        ScopedEnv atspiEnv("AT_SPI_BUS_ADDRESS", atspi.address().toUtf8());
        auto readText = [](const QString &path) {
            QFile file(path);
            return file.open(QIODevice::ReadOnly) ? QString::fromUtf8(file.readAll()) : QString();
        };
        auto clearWtype = [&] { QFile::remove(wtypeLog); };
        auto resetTarget = [&] {
            QVERIFY(write(hyprFile, R"({"address":"0xabc","class":"firefox","title":"Chat","pid":4242})"));
        };
        auto armSwitch = [&](int threshold, const QByteArray &after) {
            QVERIFY(write(hyprSwitchAfter, after));
            QVERIFY(write(hyprThreshold, QByteArray::number(threshold)));
            QFile::remove(hyprCount);
        };
        auto disarmSwitch = [&] {
            QFile::remove(hyprThreshold);
            QFile::remove(hyprSwitchAfter);
            QFile::remove(hyprCount);
        };

        ActiveWindow target = activeWindow();
        QVERIFY(target.valid);
        QCOMPARE(target.address, QStringLiteral("0xabc"));
        QCOMPARE(target.className, QStringLiteral("firefox"));
        const Kivi::ScreenTarget probeTarget{4242, QStringLiteral("firefox"), QStringLiteral("firefox"),
                                             QStringLiteral("Chat")};
        QVERIFY(Kivi::probeSensitiveFocus(probeTarget, 1000) == Kivi::SensitiveFocus::Clear);
        atspi.mock.setFocusedRole(QStringLiteral("password"));
        QVERIFY(Kivi::probeSensitiveFocus(probeTarget, 1000) == Kivi::SensitiveFocus::Sensitive);
        atspi.mock.setFocused(false);
        QVERIFY(Kivi::probeSensitiveFocus(probeTarget, 1000) == Kivi::SensitiveFocus::Unknown);
        atspi.mock.setFocused(true);
        atspi.mock.setFocusedRole(QStringLiteral("text"));

        PasteOptions options;
        options.submit = true;
        options.settleMs = 0;

        clearWtype();
        PasteResult result = pasteToActiveApp(QStringLiteral("plain"), true, target, false);
        QVERIFY(result.ok);
        QVERIFY(result.pasted);
        QVERIFY(!result.submitted);
        QCOMPARE(result.code, QStringLiteral("pasted"));
        QCOMPARE(readText(clipboardFile), QStringLiteral("previous"));
        QStringList wtypeLines = readText(wtypeLog).split('\n', Qt::SkipEmptyParts);
        QCOMPARE(wtypeLines.size(), 1);
        QVERIFY(wtypeLines.first().contains(QStringLiteral("-k v")));
        QVERIFY(!wtypeLines.first().contains(QStringLiteral("Return")));

        clearWtype();
        result = pasteToActiveApp(QStringLiteral("hello"), true, target, false, options);
        QVERIFY(result.ok);
        QVERIFY(result.pasted);
        QVERIFY(result.submitted);
        QCOMPARE(result.code, QStringLiteral("pasted"));
        QCOMPARE(readText(clipboardFile), QStringLiteral("previous"));
        wtypeLines = readText(wtypeLog).split('\n', Qt::SkipEmptyParts);
        QCOMPARE(wtypeLines.size(), 2);
        QVERIFY(wtypeLines.at(0).contains(QStringLiteral("-k v")));
        QCOMPARE(wtypeLines.at(1), returnKeyArgs());

        clearWtype();
        QVERIFY(write(clipboardFile, "previous"));
        result = pasteToActiveApp(QString(), true, target, false, options);
        QVERIFY(result.ok);
        QVERIFY(!result.pasted);
        QVERIFY(result.submitted);
        QCOMPARE(result.code, QStringLiteral("sent"));
        QCOMPARE(readText(clipboardFile), QStringLiteral("previous"));
        wtypeLines = readText(wtypeLog).split('\n', Qt::SkipEmptyParts);
        QCOMPARE(wtypeLines.size(), 1);
        QCOMPARE(wtypeLines.first(), returnKeyArgs());

        clearWtype();
        QVERIFY(write(hyprFile, R"({"address":"0xdef","class":"firefox","title":"Chat","pid":4242})"));
        result = pasteToActiveApp(QStringLiteral("hello"), true, target, false, options);
        QVERIFY(!result.ok);
        QCOMPARE(result.code, QStringLiteral("target_changed"));
        QVERIFY(!QFile::exists(wtypeLog));
        PasteOptions strictOnly;
        strictOnly.requireStrictTarget = true;
        strictOnly.settleMs = 0;
        result = pasteToActiveApp(QStringLiteral("hello"), true, target, false, strictOnly);
        QVERIFY(!result.ok);
        QCOMPARE(result.code, QStringLiteral("target_changed"));
        QVERIFY(!QFile::exists(wtypeLog));
        resetTarget();

        clearWtype();
        QVERIFY(write(hyprFile, R"({"address":"0xabc","class":"org.keepassxc.KeePassXC","title":"Vault","pid":4242})"));
        target = activeWindow();
        result = pasteToActiveApp(QStringLiteral("hello"), true, target, false, options);
        QVERIFY(!result.ok);
        QCOMPARE(result.code, QStringLiteral("sensitive_target"));
        QVERIFY(!QFile::exists(wtypeLog));
        resetTarget();
        target = activeWindow();

        clearWtype();
        QVERIFY(write(clipboardFile, "previous"));
        atspi.mock.setFocusedRole(QStringLiteral("password"));
        atspi.mock.setFocused(true);
        result = pasteToActiveApp(QStringLiteral("secret"), true, target, false, options);
        QVERIFY(!result.ok);
        QCOMPARE(result.code, QStringLiteral("sensitive_target"));
        QVERIFY(!QFile::exists(wtypeLog));
        QCOMPARE(readText(clipboardFile), QStringLiteral("previous"));
        result = pasteToActiveApp(QString(), true, target, false, options);
        QVERIFY(!result.ok);
        QCOMPARE(result.code, QStringLiteral("sensitive_target"));
        QVERIFY(!QFile::exists(wtypeLog));
        atspi.mock.setFocusedRole(QStringLiteral("text"));
        atspi.mock.setFocused(false);
        clearWtype();
        QVERIFY(write(clipboardFile, "previous"));
        result = pasteToActiveApp(QStringLiteral("secret"), true, target, false, options);
        QVERIFY(!result.ok);
        QCOMPARE(result.code, QStringLiteral("sensitive_unverified"));
        QVERIFY(!QFile::exists(wtypeLog));
        QCOMPARE(readText(clipboardFile), QStringLiteral("previous"));
        result = pasteToActiveApp(QString(), true, target, false, options);
        QVERIFY(!result.ok);
        QCOMPARE(result.code, QStringLiteral("sensitive_unverified"));
        QVERIFY(!QFile::exists(wtypeLog));
        PasteOptions unverifiedOptions = options;
        unverifiedOptions.allowUnverifiedFocus = true;
        clearWtype();
        QVERIFY(write(clipboardFile, "previous"));
        result = pasteToActiveApp(QStringLiteral("secret"), true, target, false, unverifiedOptions);
        QVERIFY(result.ok);
        QVERIFY(result.pasted);
        QVERIFY(result.submitted);
        QCOMPARE(result.code, QStringLiteral("pasted"));
        QCOMPARE(readText(clipboardFile), QStringLiteral("previous"));
        wtypeLines = readText(wtypeLog).split('\n', Qt::SkipEmptyParts);
        QCOMPARE(wtypeLines.size(), 2);
        QCOMPARE(wtypeLines.at(1), returnKeyArgs());
        clearWtype();
        result = pasteToActiveApp(QString(), true, target, false, unverifiedOptions);
        QVERIFY(result.ok);
        QVERIFY(result.submitted);
        QCOMPARE(result.code, QStringLiteral("sent"));
        wtypeLines = readText(wtypeLog).split('\n', Qt::SkipEmptyParts);
        QCOMPARE(wtypeLines.size(), 1);
        QCOMPARE(wtypeLines.first(), returnKeyArgs());
        atspi.mock.setFocused(true);

        clearWtype();
        QVERIFY(write(clipboardFile, "previous"));
        PasteOptions settleOptions = options;
        settleOptions.settleMs = 200;
        settleOptions.allowUnverifiedFocus = true;
        QThread *roleSwitcher = QThread::create([&] {
            for (int i = 0; i < 400; ++i) {
                if (!readText(wtypeLog).isEmpty()) {
                    atspi.mock.setFocusedRole(QStringLiteral("password"));
                    return;
                }
                QThread::msleep(5);
            }
        });
        roleSwitcher->start();
        result = pasteToActiveApp(QStringLiteral("secret"), true, target, false, settleOptions);
        roleSwitcher->wait();
        delete roleSwitcher;
        QVERIFY(result.ok);
        QVERIFY(result.pasted);
        QVERIFY(!result.submitted);
        QCOMPARE(result.code, QStringLiteral("sensitive_target"));
        wtypeLines = readText(wtypeLog).split('\n', Qt::SkipEmptyParts);
        QCOMPARE(wtypeLines.size(), 1);
        QVERIFY(wtypeLines.first().contains(QStringLiteral("-k v")));
        QVERIFY(!wtypeLines.first().contains(QStringLiteral("Return")));
        QCOMPARE(readText(clipboardFile), QStringLiteral("previous"));
        atspi.mock.setFocusedRole(QStringLiteral("text"));
        atspi.mock.setFocused(true);

        clearWtype();
        QVERIFY(write(hyprFile, R"({"address":"0xabc","class":"kitty","title":"shell","pid":4242})"));
        target = activeWindow();
        result = pasteToActiveApp(QStringLiteral("term"), true, target, false, options);
        QVERIFY(!result.ok);
        QCOMPARE(result.code, QStringLiteral("terminal_target"));
        QVERIFY(!QFile::exists(wtypeLog));
        result = pasteToActiveApp(QStringLiteral("term"), true, target, false, strictOnly);
        QVERIFY(result.ok);
        QVERIFY(result.pasted);
        QVERIFY(!result.submitted);
        wtypeLines = readText(wtypeLog).split('\n', Qt::SkipEmptyParts);
        QCOMPARE(wtypeLines.size(), 1);
        QVERIFY(wtypeLines.first().contains(QStringLiteral("-M shift")));
        QVERIFY(!wtypeLines.first().contains(QStringLiteral("Return")));
        clearWtype();
        PasteOptions terminalOptions = options;
        terminalOptions.allowTerminalSubmit = true;
        result = pasteToActiveApp(QStringLiteral("term"), true, target, false, terminalOptions);
        QVERIFY(result.ok);
        QVERIFY(result.pasted);
        QVERIFY(result.submitted);
        wtypeLines = readText(wtypeLog).split('\n', Qt::SkipEmptyParts);
        QCOMPARE(wtypeLines.size(), 2);
        QVERIFY(wtypeLines.at(0).contains(QStringLiteral("-M shift")));
        QVERIFY(wtypeLines.at(0).contains(QStringLiteral("-k v")));
        QCOMPARE(wtypeLines.at(1), returnKeyArgs());
        resetTarget();
        target = activeWindow();

        clearWtype();
        QVERIFY(write(mutateAfter, "mutate"));
        result = pasteToActiveApp(QStringLiteral("hello"), true, target, false, options);
        QVERIFY(result.ok);
        QVERIFY(result.pasted);
        QVERIFY(!result.submitted);
        QCOMPARE(result.code, QStringLiteral("target_changed"));
        wtypeLines = readText(wtypeLog).split('\n', Qt::SkipEmptyParts);
        QCOMPARE(wtypeLines.size(), 1);
        QVERIFY(wtypeLines.first().contains(QStringLiteral("-k v")));
        QCOMPARE(readText(clipboardFile), QStringLiteral("previous"));
        QFile::remove(mutateAfter);
        resetTarget();
        target = activeWindow();

        clearWtype();
        QVERIFY(write(clipboardFile, "previous"));
        QVERIFY(write(mutateTitleAfter, "mutate"));
        result = pasteToActiveApp(QStringLiteral("hello"), true, target, false, options);
        QVERIFY(result.ok);
        QVERIFY(result.pasted);
        QVERIFY(result.submitted);
        QCOMPARE(result.code, QStringLiteral("pasted"));
        QCOMPARE(readText(clipboardFile), QStringLiteral("previous"));
        wtypeLines = readText(wtypeLog).split('\n', Qt::SkipEmptyParts);
        QCOMPARE(wtypeLines.size(), 2);
        QFile::remove(mutateTitleAfter);
        resetTarget();
        target = activeWindow();

        clearWtype();
        QVERIFY(write(clipboardFile, "previous"));
        armSwitch(3, QByteArrayLiteral("{\"address\":\"0xdef\",\"class\":\"firefox\",\"title\":\"Chat\",\"pid\":4242}"));
        result = pasteToActiveApp(QStringLiteral("hello"), true, target, false, options);
        QVERIFY(!result.ok);
        QCOMPARE(result.code, QStringLiteral("target_changed"));
        QVERIFY(!QFile::exists(wtypeLog));
        QCOMPARE(readText(clipboardFile), QStringLiteral("previous"));
        disarmSwitch();
        resetTarget();
        target = activeWindow();

        clearWtype();
        armSwitch(2, QByteArrayLiteral("{\"address\":\"0xdef\",\"class\":\"firefox\",\"title\":\"Chat\",\"pid\":4242}"));
        result = pasteToActiveApp(QString(), true, target, false, options);
        QVERIFY(!result.ok);
        QCOMPARE(result.code, QStringLiteral("target_changed"));
        QVERIFY(!QFile::exists(wtypeLog));
        disarmSwitch();
        resetTarget();
        target = activeWindow();

        clearWtype();
        QVERIFY(write(clipboardFile, "previous"));
        armSwitch(5, QByteArrayLiteral("{\"address\":\"0xdef\",\"class\":\"firefox\",\"title\":\"Chat\",\"pid\":4242}"));
        result = pasteToActiveApp(QStringLiteral("hello"), true, target, false, options);
        QVERIFY(result.ok);
        QVERIFY(result.pasted);
        QVERIFY(!result.submitted);
        QCOMPARE(result.code, QStringLiteral("target_changed"));
        wtypeLines = readText(wtypeLog).split('\n', Qt::SkipEmptyParts);
        QCOMPARE(wtypeLines.size(), 1);
        QVERIFY(wtypeLines.first().contains(QStringLiteral("-k v")));
        QCOMPARE(readText(clipboardFile), QStringLiteral("previous"));
        disarmSwitch();
        resetTarget();
        target = activeWindow();

        clearWtype();
        QVERIFY(write(hyprFile, R"({"address":"0xabc","class":"firefox","title":"Other","pid":4242})"));
        result = pasteToActiveApp(QStringLiteral("hello"), true, target, false, options);
        QVERIFY(!result.ok);
        QCOMPARE(result.code, QStringLiteral("target_changed"));
        QVERIFY(!QFile::exists(wtypeLog));
        resetTarget();
        target = activeWindow();

        clearWtype();
        QVERIFY(write(failPaste, "fail"));
        result = pasteToActiveApp(QStringLiteral("hello"), true, target, false, options);
        QVERIFY(!result.ok);
        QVERIFY(!result.pasted);
        QVERIFY(!result.submitted);
        QCOMPARE(result.code, QStringLiteral("paste_failed"));
        QCOMPARE(readText(clipboardFile), QStringLiteral("previous"));
        wtypeLines = readText(wtypeLog).split('\n', Qt::SkipEmptyParts);
        QCOMPARE(wtypeLines.size(), 1);
        QVERIFY(wtypeLines.first().contains(QStringLiteral("-k v")));
        QFile::remove(failPaste);

        clearWtype();
        QVERIFY(write(failReturn, "fail"));
        result = pasteToActiveApp(QStringLiteral("hello"), true, target, false, options);
        QVERIFY(result.ok);
        QVERIFY(result.pasted);
        QVERIFY(!result.submitted);
        QCOMPARE(result.code, QStringLiteral("return_failed"));
        QVERIFY(result.message.contains(QStringLiteral("could not press Enter")));
        QCOMPARE(readText(clipboardFile), QStringLiteral("previous"));
        wtypeLines = readText(wtypeLog).split('\n', Qt::SkipEmptyParts);
        QCOMPARE(wtypeLines.size(), 2);
        QFile::remove(failReturn);

        clearWtype();
        ActiveWindow unverified = target;
        unverified.address.clear();
        result = pasteToActiveApp(QStringLiteral("hello"), true, unverified, false, options);
        QVERIFY(!result.ok);
        QCOMPARE(result.code, QStringLiteral("target_unverified"));
        QVERIFY(!QFile::exists(wtypeLog));
    }
};

QTEST_MAIN(DesktopTests)
#include "desktop_tests.moc"
