#include "desktop/style_apps.h"

#include "support/files.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QtTest>

using namespace Qt::StringLiterals;
using namespace kivi::desktop;

namespace {

void writeEntry(const QString &path, const QByteArray &contents, bool executable = false) {
    QDir().mkpath(QFileInfo(path).path());
    QVERIFY(support::write(path, contents));
    if (executable)
        QVERIFY(QFile::setPermissions(path, QFile::permissions(path) | QFileDevice::ExeOwner));
}

QByteArray entry(const QByteArray &name, const QByteArray &exec, const QByteArray &extra = {}) {
    return "[Desktop Entry]\nType=Application\nName=" + name + "\nExec=" + exec + "\n" + extra;
}

} // namespace

class DesktopStyleAppsTests : public QObject {
    Q_OBJECT

private slots:
    void appKeysFoldAcrossPlatforms() {
        QCOMPARE(styleAppKey(u"com.slack"_s), u"slack"_s);
        QCOMPARE(styleAppKey(u"Slack.exe"_s), u"slack"_s);
        QCOMPARE(styleAppKey(u"WhatsApp.Root.exe"_s), u"whatsapp"_s);
        QCOMPARE(styleAppKey(u"org.telegram.messenger"_s), u"telegram"_s);
        QCOMPARE(styleAppKey(u"code.desktop"_s), u"code"_s);
        QCOMPARE(styleAppKey(u"cursor"_s), u"cursor"_s);
        QVERIFY(styleAppIsKivi(u"Kivi"_s));
        QVERIFY(styleAppIsKivi(u"ai.sarvam.kivi.linux"_s));
        QVERIFY(!styleAppIsKivi(u"kiwi"_s));
    }

    void discoveryReadsDesktopEntries() {
        QTemporaryDir dir;
        const QString user = dir.filePath(u"user"_s);
        const QString system = dir.filePath(u"system"_s);
        writeEntry(user + u"/slack.desktop"_s,
                  entry("Slack", "env BAMF=1 \"/usr/lib/slack/slack\" %U",
                        "StartupWMClass=Slack\nIcon=slack\n[Desktop Action new]\nName=Other\n"));
        writeEntry(user + u"/masked.desktop"_s, entry("Masked", "masked", "Hidden=true\n"));
        writeEntry(system + u"/masked.desktop"_s, entry("Masked", "masked"));
        writeEntry(system + u"/nodisplay.desktop"_s, entry("No Display", "x", "NoDisplay=true\n"));
        writeEntry(system + u"/link.desktop"_s, "[Desktop Entry]\nType=Link\nName=Link\n");
        writeEntry(system + u"/kivi.desktop"_s, entry("Kivi", "kivi"));
        writeEntry(system + u"/pwa.desktop"_s, entry("Web App", "chrome --app-id=abc"));
        writeEntry(system + u"/un.desktop"_s, entry("Uninstall Thing", "thing"));
        writeEntry(system + u"/com.slack.Slack.desktop"_s,
                  entry("Slack (Flatpak)", "flatpak run com.slack.Slack", "StartupWMClass=slack\n"));
        writeEntry(system + u"/kde/okular.desktop"_s, entry("Okular", "okular %f"));

        const QList<StyleInstalledApp> apps = styleInstalledApps({user, system});
        QCOMPARE(apps.size(), 2);
        QCOMPARE(apps[0].name, u"Okular"_s);
        QCOMPARE(apps[0].id, u"kde-okular"_s);
        QCOMPARE(apps[1].id, u"slack"_s);
        QCOMPARE(apps[1].name, u"Slack"_s);
        QCOMPARE(apps[1].icon, u"slack"_s);
        QCOMPARE(apps[1].program, u"slack"_s);
        QCOMPARE(styleRunningApps(apps, {u"Slack"_s, u"foot"_s}).size(), 1);

        writeEntry(user + u"/zed-nightly.desktop"_s, entry("Zed Nightly", "zed", "StartupWMClass=zed\n"));
        writeEntry(system + u"/zed.desktop"_s, entry("Zed", "zed", "StartupWMClass=zed\n"));
        const QList<StyleInstalledApp> again = styleInstalledApps({user, system});
        QCOMPARE(again.size(), 3);
        QCOMPARE(again.last().name, u"Zed"_s);
    }

    void discoveryListsADesktopFileThrough1048576Bytes() {
        QTemporaryDir dir;
        writeEntry(dir.filePath(u"empty.desktop"_s), QByteArray());
        const auto sized = [&dir](const char *name, const char *program, int bytes) {
            const QByteArray body = entry(name, program);
            writeEntry(dir.filePath(QString::fromLatin1(name).toLower() + u".desktop"_s),
                      body + QByteArray(bytes - body.size(), ' '));
        };
        sized("Ok", "ok", 524288);
        sized("Mid", "mid", 524289);
        sized("Cap", "cap", 1048576);
        sized("Over", "over", 1048577);

        const QList<StyleInstalledApp> apps = styleInstalledApps({dir.path()});
        QStringList names;
        for (const StyleInstalledApp &app : apps)
            names.append(app.name);
        QCOMPARE(names, QStringList({u"Cap"_s, u"Mid"_s, u"Ok"_s}));
    }

    void aChosenFileMustBeAnApp() {
        QTemporaryDir dir;
        writeEntry(dir.filePath(u"slack"_s), "#!/bin/sh\n", true);
        writeEntry(dir.filePath(u"tool.sh"_s), "#!/bin/sh\n", true);
        writeEntry(dir.filePath(u"kivi"_s), "#!/bin/sh\n", true);
        writeEntry(dir.filePath(u"notes.txt"_s), "text");
        writeEntry(dir.filePath(u"org.example.Draw.desktop"_s), entry("Draw", "draw"));
        writeEntry(dir.filePath(u"bad.desktop"_s), "nothing");
        const QList<StyleInstalledApp> installed{{u"slack"_s, u"Slack"_s, {}, u"slack"_s}};

        QCOMPARE(styleChosenApp(dir.filePath(u"slack"_s), installed)->name, u"Slack"_s);
        QCOMPARE(styleChosenApp(dir.filePath(u"tool.sh"_s), installed)->id, u"tool.sh"_s);
        QCOMPARE(styleChosenApp(dir.filePath(u"org.example.Draw.desktop"_s), installed)->name, u"Draw"_s);
        for (const char *name : {"kivi", "notes.txt", "bad.desktop", "missing"})
            QVERIFY2(!styleChosenApp(dir.filePath(QLatin1String(name)), installed), name);
    }

    void anExecutableNothingNamesHasNoName() {
        QTemporaryDir dir;
        writeEntry(dir.filePath(u"tool.sh"_s), "#!/bin/sh\n", true);
        QCOMPARE(styleChosenApp(dir.filePath(u"tool.sh"_s), {})->name, QString());
    }
};

QTEST_GUILESS_MAIN(DesktopStyleAppsTests)
#include "desktop_style_apps_tests.moc"
