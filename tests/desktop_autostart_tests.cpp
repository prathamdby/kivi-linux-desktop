// The login entry.

#include "desktop/autostart.h"
#include "ui/models/text.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QtTest>

#include <optional>

#include "support/files.h"

using namespace Qt::StringLiterals;

namespace {

bool writeFile(const QString &path, const QByteArray &data) {
    QDir().mkpath(QFileInfo(path).absolutePath());
    return support::write(path, data);
}

QByteArray readFile(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

} // namespace

class DesktopAutostartTests : public QObject {
    Q_OBJECT

private slots:
    void autostartWritesAndRemovesTheEntry() {
        support::ScopedEnv desktop("XDG_CURRENT_DESKTOP", "KDE");
        QTemporaryDir dir;
        const kivi::desktop::AutostartPaths paths{dir.path() + u"/config"_s, dir.path() + u"/kivi"_s};
        QCOMPARE(kivi::desktop::autostartRead(paths).registered, std::optional<bool>(false));
        QVERIFY(kivi::desktop::autostartSet(paths, true, u"/opt/My Apps/kivi"_s).isEmpty());
        QCOMPARE(QFileInfo(kivi::desktop::autostartFile(paths)).fileName(), u"io.github.prathamdby.kivi.desktop"_s);
        const QByteArray entry = readFile(kivi::desktop::autostartFile(paths));
        QVERIFY(entry.contains("Exec=\"/opt/My Apps/kivi\" --launched-at-login\n"));
        QCOMPARE(kivi::desktop::autostartRecordedChoice(paths), kivi::desktop::AutostartChoice::On);
        QVERIFY(kivi::desktop::autostartSet(paths, false, u"/usr/bin/kivi"_s).isEmpty());
        QVERIFY(!QFileInfo::exists(kivi::desktop::autostartFile(paths)));
        QCOMPARE(kivi::desktop::autostartRecordedChoice(paths), kivi::desktop::AutostartChoice::Off);
        QVERIFY(kivi::desktop::autostartLaunchedAtLogin({u"kivi"_s, u"--launched-at-login"_s}));
        QVERIFY(kivi::desktop::autostartLaunchedAtLogin({u"kivi"_s, u" --Launched-At-Login "_s}));
        QVERIFY(!kivi::desktop::autostartLaunchedAtLogin({u"kivi"_s}));
    }

    void autostartHonoursEntriesTurnedOffElsewhere() {
        support::ScopedEnv desktop("XDG_CURRENT_DESKTOP", "KDE");
        QTemporaryDir dir;
        const kivi::desktop::AutostartPaths paths{dir.path() + u"/config"_s, dir.path() + u"/kivi"_s};
        for (const char *line :
             {"Hidden=true", "X-GNOME-Autostart-enabled=false", "NotShowIn=KDE;", "OnlyShowIn=GNOME;"}) {
            QVERIFY(writeFile(kivi::desktop::autostartFile(paths),
                               QByteArray("[Desktop Entry]\nExec=kivi\n") + line + "\n"));
            QCOMPARE(kivi::desktop::autostartRead(paths).registered, std::optional<bool>(false));
        }
        QVERIFY(kivi::desktop::autostartRegisterOnce(paths, u"/usr/bin/kivi"_s, false));
        QCOMPARE(kivi::desktop::autostartRecordedChoice(paths), kivi::desktop::AutostartChoice::Off);
    }

    void autostartDefaultsOnOnlyForNewUsers() {
        QTemporaryDir dir;
        const kivi::desktop::AutostartPaths fresh{dir.path() + u"/new"_s, dir.path() + u"/new-kivi"_s};
        QVERIFY(kivi::desktop::autostartRegisterOnce(fresh, u"/usr/bin/kivi"_s, false));
        QCOMPARE(kivi::desktop::autostartRead(fresh).registered, std::optional<bool>(true));
        const kivi::desktop::AutostartPaths existing{dir.path() + u"/old"_s, dir.path() + u"/old-kivi"_s};
        QVERIFY(kivi::desktop::autostartRegisterOnce(existing, u"/usr/bin/kivi"_s, true));
        QCOMPARE(kivi::desktop::autostartRead(existing).registered, std::optional<bool>(false));
        QCOMPARE(kivi::desktop::autostartRecordedChoice(existing), kivi::desktop::AutostartChoice::Off);
    }

    void autostartReportsFailures() {
        QTemporaryDir dir;
        QVERIFY(writeFile(dir.path() + u"/blocked"_s, "not a directory"));
        const kivi::desktop::AutostartPaths paths{dir.path() + u"/blocked"_s, dir.path() + u"/kivi"_s};
        QCOMPARE(kivi::ui::shown(kivi::desktop::autostartSet(paths, true, u"/usr/bin/kivi"_s)),
                 u"Couldn't change open at restart. Try again or check your startup apps."_s);

        QTemporaryDir readable;
        const kivi::desktop::AutostartPaths unreadable{readable.path() + u"/config"_s, readable.path() + u"/kivi"_s};
        QVERIFY(QDir().mkpath(kivi::desktop::autostartFile(unreadable)));
        const kivi::desktop::AutostartRead read = kivi::desktop::autostartRead(unreadable);
        QVERIFY(!read.registered.has_value());
        QCOMPARE(kivi::ui::shown(read.error), u"Couldn't read startup settings."_s);
    }

    void aPercentInThePathIsNotAFieldCode() {
        QCOMPARE(kivi::desktop::autostartExecLine(u"/opt/50%f/kivi"_s),
                 u"\"/opt/50%%f/kivi\" --launched-at-login"_s);
    }
};

QTEST_GUILESS_MAIN(DesktopAutostartTests)
#include "desktop_autostart_tests.moc"
