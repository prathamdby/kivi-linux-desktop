// Which folder under src/ may include which.

#include <QDirIterator>
#include <QRegularExpression>
#include <QtTest>

class LayeringTests : public QObject {
    Q_OBJECT

private slots:
    // src/<folder>/layering-exceptions.txt lists the includes that still break
    // the rule, one "file included/header.h" per line. A line that no longer
    // matches anything fails too, so the lists only shrink.
    void layeringIsRespected() {
        const QMap<QString, QStringList> mayUse{
            {"core", {}},
            {"store", {"core"}},
            {"audio", {"core"}},
            {"desktop", {"core"}},
            {"take", {"core", "store", "audio"}},
            {"account", {"core", "store"}},
            {"ipc", {"core"}},
            {"service", {"core", "store", "audio", "desktop", "take", "account", "ipc"}},
            {"ui", {"core", "ipc", "desktop", "audio"}},
            {"app", {"core", "account", "take", "ipc", "desktop", "service", "ui"}},
        };
        const QString src = QStringLiteral(KIVI_TEST_DATA_DIR "/../src");
        QCOMPARE(QDir(src).entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name), mayUse.keys());

        const QRegularExpression include("^\\s*#\\s*include\\s+\"([^\"]+)\"", QRegularExpression::MultilineOption);
        QStringList problems;
        for (auto rule = mayUse.begin(); rule != mayUse.end(); ++rule) {
            const QDir folder(src + '/' + rule.key());
            QSet<QString> broken;
            for (QDirIterator it(folder.path(), {"*.cpp", "*.h"}, QDir::Files, QDirIterator::Subdirectories);
                 it.hasNext();) {
                QFile file(it.next());
                QVERIFY2(file.open(QIODevice::ReadOnly), qPrintable(file.fileName()));
                const QString name = folder.relativeFilePath(file.fileName());
                auto found = include.globalMatch(QString::fromUtf8(file.readAll()));
                while (found.hasNext()) {
                    const QString header = found.next().captured(1);
                    const QString module = header.section('/', 0, 0);
                    if (!header.contains('/') || !mayUse.contains(module))
                        problems << rule.key() + '/' + name + " includes " + header + " without its folder";
                    else if (module != rule.key() && !rule.value().contains(module))
                        broken << name + ' ' + header;
                }
            }
            QSet<QString> excepted;
            QFile list(folder.filePath("layering-exceptions.txt"));
            if (list.open(QIODevice::ReadOnly)) {
                for (const QString &line : QString::fromUtf8(list.readAll()).split('\n', Qt::SkipEmptyParts))
                    excepted << line;
            }
            for (const QString &line : broken - excepted)
                problems << rule.key() + " must not include: " + line;
            for (const QString &line : excepted - broken)
                problems << rule.key() + "/layering-exceptions.txt lists what no longer happens: " + line;
        }
        problems.sort();
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join('\n')));
    }
};

QTEST_GUILESS_MAIN(LayeringTests)
#include "layering_tests.moc"
