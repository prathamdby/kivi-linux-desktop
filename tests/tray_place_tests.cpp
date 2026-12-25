// Where the tray popover sits relative to the pointer.

#include "ui/tray/tray_popover_window.h"

#include <QtTest>

using namespace Kivi::Tray;

class TrayPlaceTests : public QObject {
    Q_OBJECT

private slots:
    void rightEdgeMeetsThePointer() {
        const QRect work(0, 0, 1920, 1080);
        QCOMPARE(popoverPosition(QPoint(1800, 1060), work, 320, 400), QPoint(1480, 652));
    }

    void clampsToTheInsetNearTheOrigin() {
        const QRect work(0, 0, 1920, 1080);
        QCOMPARE(popoverPosition(QPoint(10, 10), work, 320, 400), QPoint(4, 4));
    }

    void clampsXWhenTheWindowWouldLeaveTheLeftEdge() {
        const QRect work(0, 0, 800, 600);
        QCOMPARE(popoverPosition(QPoint(100, 500), work, 320, 200), QPoint(4, 292));
    }

    void usesTheWorkAreaOrigin() {
        const QRect work(100, 40, 800, 600);
        QCOMPARE(popoverPosition(QPoint(200, 300), work, 320, 200), QPoint(104, 92));
    }

    void clampsToTheExclusiveFarEdges() {
        const QRect work(0, 0, 1920, 1080);
        QCOMPARE(popoverPosition(QPoint(2000, 2000), work, 320, 400), QPoint(1596, 676));
    }
};

QTEST_MAIN(TrayPlaceTests)
#include "tray_place_tests.moc"
