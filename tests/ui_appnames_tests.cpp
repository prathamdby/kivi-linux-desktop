#include <QtTest>

#include "ui/models/appnames.h"

using namespace Qt::StringLiterals;
using namespace kivi::ui;

class UiAppNamesTests : public QObject {
    Q_OBJECT

private slots:
    void savedNameWins() {
        QCOMPARE(appName({u"Slack"_s, u"Something"_s, u"slack.exe"_s}), u"Slack"_s);
        QCOMPARE(appName({u"  Slack  "_s, {}, u"slack.exe"_s}), u"Slack"_s);
        QCOMPARE(appName({u"slack.exe"_s, u"Slack"_s, u"other"_s}), u"slack.exe"_s);
        QCOMPARE(appName({u"Custom"_s, {}, u"slack"_s}), u"Custom"_s);
    }

    void installedNameWinsWhenNothingWasSaved() {
        QCOMPARE(appName({{}, u"Firefox"_s, u"firefox"_s}), u"Firefox"_s);
        QCOMPARE(appName({u"   "_s, u"  Firefox  "_s, u"firefox.desktop"_s}), u"Firefox"_s);
        QCOMPARE(appName({{}, u"Microsoft Office"_s, u"outlook.exe"_s}), u"Microsoft Office"_s);
    }

    void readableIdDropsThePathAndExe() {
        QCOMPARE(appName({{}, {}, u"firefox"_s}), u"firefox"_s);
        QCOMPARE(appName({{}, {}, u"C:/Apps/slack.exe"_s}), u"slack"_s);
        QCOMPARE(appName({{}, {}, u"C:\\Apps\\CODE.EXE"_s}), u"CODE"_s);
        QCOMPARE(appName({{}, {}, u"/usr/bin/code"_s}), u"code"_s);
        QCOMPARE(appName({{}, {}, u"foo.bar.exe"_s}), u"foo.bar"_s);
        QCOMPARE(appName({{}, {}, u"org.mozilla.firefox"_s}), u"firefox"_s);
    }

    void readableIdDropsTheDesktopSuffix() {
        QCOMPARE(appName({{}, {}, u"firefox.desktop"_s}), u"firefox"_s);
        QCOMPARE(appName({{}, {}, u"org.gnome.TextEditor.Desktop"_s}), u"Text Editor"_s);
        QCOMPARE(appName({{}, {}, u"/usr/share/applications/code.desktop"_s}), u"code"_s);
    }

    void readableIdTakesTheLastSegment() {
        QCOMPARE(appName({{}, {}, u"org.gnome.TextEditor"_s}), u"Text Editor"_s);
        QCOMPARE(appName({{}, {}, u"  org.gnome.TextEditor  "_s}), u"Text Editor"_s);
        QCOMPARE(appName({{}, {}, u"com.example.app"_s}), u"example"_s);
        QCOMPARE(appName({{}, {}, u"foo.id"_s}), u"foo"_s);
        QCOMPARE(appName({{}, {}, u"app"_s}), u"app"_s);
    }

    void readableIdSplitsSeparators() {
        QCOMPARE(appName({{}, {}, u"VisualStudio"_s}), u"Visual Studio"_s);
        QCOMPARE(appName({{}, {}, u"mp3Player"_s}), u"mp 3Player"_s);
        QCOMPARE(appName({{}, {}, u"code-editor"_s}), u"code editor"_s);
        QCOMPARE(appName({{}, {}, u"foo_bar"_s}), u"foo bar"_s);
        QCOMPARE(appName({{}, {}, u"code2"_s}), u"code 2"_s);
    }

    void blankIdentityIsKivi() {
        QCOMPARE(appName({}), u"kivi"_s);
        QCOMPARE(appName({u"  "_s, u" \t "_s, {}}), u"kivi"_s);
        QCOMPARE(appName({{}, {}, u".exe"_s}), u"kivi"_s);
    }
};

QTEST_GUILESS_MAIN(UiAppNamesTests)
#include "ui_appnames_tests.moc"
