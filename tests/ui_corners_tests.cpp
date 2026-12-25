// Named corners. No page reads the desktop radius or writes a bare number.

#include <QDirIterator>
#include <QFile>
#include <QRegularExpression>
#include <QtTest>

class UiCornersTests : public QObject {
    Q_OBJECT

private slots:
    void qmlUsesNamedCorners() {
        const QString folder = QStringLiteral(KIVI_TEST_DATA_DIR "/../src/ui/qml");
        const QRegularExpression assignment(
            "^[ \\t]*(?:[A-Za-z_][\\w.]*\\.)?(?:radius|roundedScale)\\s*:\\s*(.+)$",
            QRegularExpression::MultilineOption);
        const QRegularExpression allowedHalf("\\b(?:height|width)\\s*/\\s*2\\b");
        const QRegularExpression number("\\d");
        QStringList problems;
        for (QDirIterator it(folder, {"*.qml"}, QDir::Files, QDirIterator::Subdirectories); it.hasNext();) {
            QFile file(it.next());
            QVERIFY2(file.open(QIODevice::ReadOnly), qPrintable(file.fileName()));
            const QString relative = QDir(folder).relativeFilePath(file.fileName());
            const QString code = QString::fromUtf8(file.readAll());
            const QStringList lines = code.split('\n');
            for (int i = 0; i < lines.size(); ++i) {
                if (lines.at(i).contains(QStringLiteral("theme.radius")))
                    problems << relative + ':' + QString::number(i + 1) + " reads theme.radius";
                const QRegularExpressionMatch match = assignment.match(lines.at(i));
                if (!match.hasMatch())
                    continue;
                const QString value = match.captured(1).remove(allowedHalf);
                if (number.match(value).hasMatch())
                    problems << relative + ':' + QString::number(i + 1) + " gives a control a bare radius number";
            }
        }
        problems.sort();
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join('\n')));
    }
};

QTEST_GUILESS_MAIN(UiCornersTests)
#include "ui_corners_tests.moc"
