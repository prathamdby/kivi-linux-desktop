// One page of an already loaded list, and whether older or newer rows remain.

#include "ui/models/listpage.h"

#include <QtTest>

namespace {

QVariantList numbers(int count) {
    QVariantList list;
    for (int i = 0; i < count; ++i)
        list.append(i);
    return list;
}

} // namespace

class ListPageTests : public QObject {
    Q_OBJECT

private slots:
    void numberedPageStopsAtTheLastPage() {
        kivi::ui::ListPage page(50, 200);
        page.setTotal(120);
        page.setOffset(40);

        page.resolve(0, 1, 10, false);
        QCOMPARE(page.offset(), 0);

        page.resolve(50, 0, 999, false);
        QCOMPARE(page.offset(), 0);
        page.resolve(50, 1, 999, false);
        QCOMPARE(page.offset(), 50);
        page.resolve(50, 9, 999, false);
        QCOMPARE(page.offset(), 100);
        page.resolve(50, -3, 0, false);
        QCOMPARE(page.offset(), 0);
    }

    void rollingOffsetStaysInsideTheWindow() {
        kivi::ui::ListPage page(50, 200);
        page.setTotal(350);

        page.resolve(200, 9, 40, true);
        QCOMPARE(page.offset(), 40);

        page.setTotal(100);
        page.resolve(200, 0, 40, true);
        QCOMPARE(page.offset(), 40);

        page.setTotal(350);
        page.resolve(80, 9, 400, true);
        QCOMPARE(page.offset(), 270);

        const QVariantList slice = page.rows(numbers(350));
        QCOMPARE(slice.size(), 50);
        QCOMPARE(slice.first().toInt(), 270);
        QCOMPARE(slice.last().toInt(), 319);
    }

    void earlierStopsAtTheEnd() {
        kivi::ui::ListPage page(50, 200);
        page.setTotal(500);
        page.setOffset(0);
        page.moveEarlier();
        QCOMPARE(page.offset(), 50);

        page.setOffset(280);
        page.moveEarlier();
        QCOMPARE(page.offset(), 300);
        page.moveEarlier();
        QCOMPARE(page.offset(), 300);

        page.setTotal(100);
        page.setOffset(0);
        page.moveEarlier();
        QCOMPARE(page.offset(), 0);

        kivi::ui::ListPage shortWindow(10, 40);
        shortWindow.setTotal(100);
        shortWindow.setOffset(70);
        shortWindow.moveEarlier();
        QCOMPARE(shortWindow.offset(), 60);
        shortWindow.moveEarlier();
        QCOMPARE(shortWindow.offset(), 60);
    }

    void newerStopsAtZero() {
        kivi::ui::ListPage page(50, 200);
        page.setTotal(500);
        page.setOffset(80);
        page.moveNewer();
        QCOMPARE(page.offset(), 30);
        QVERIFY(page.pager(50).newer);

        page.moveNewer();
        QCOMPARE(page.offset(), 0);
        QVERIFY(!page.pager(0).newer);
        page.moveNewer();
        QCOMPARE(page.offset(), 0);

        kivi::ui::ListPage step(25, 100);
        step.setOffset(10);
        step.moveNewer();
        QCOMPARE(step.offset(), 0);
    }

    void canLoadEarlierWhenTheWindowDoesNotCoverTheTotal() {
        kivi::ui::ListPage page(50, 200);
        page.setTotal(250);
        page.setOffset(0);
        QVERIFY(page.pager(200).earlier);
        QVERIFY(!page.pager(200).newer);

        page.setTotal(200);
        QVERIFY(!page.pager(200).earlier);

        page.setTotal(250);
        page.setOffset(50);
        QVERIFY(!page.pager(200).earlier);
        QVERIFY(page.pager(200).newer);
    }

    void emptyTotalHasNoPager() {
        kivi::ui::ListPage page(50, 200);
        page.setTotal(0);
        page.resolve(200, 4, 80, true);
        QCOMPARE(page.offset(), 0);
        const kivi::ui::ListPage::Pager state = page.pager(0);
        QVERIFY(!state.earlier);
        QVERIFY(!state.newer);
        QVERIFY(!page.pager(200).earlier);
        page.moveEarlier();
        QCOMPARE(page.offset(), 0);
    }

    void shortcutsLoadMoreWhenFetchedIsShortOfTotal() {
        kivi::ui::ListPage shortcuts(50, 50);
        shortcuts.setTotal(130);
        QCOMPARE(shortcuts.offset(), 0);

        const QVariantList onePage = numbers(50);
        QCOMPARE(shortcuts.rows(onePage).size(), 50);
        QVERIFY(shortcuts.pager(onePage.size()).earlier);
        QVERIFY(!shortcuts.pager(onePage.size()).newer);
        QVERIFY(shortcuts.pager(100).earlier);
        QVERIFY(!shortcuts.pager(130).earlier);
        QCOMPARE(shortcuts.offset(), 0);
    }
};

QTEST_GUILESS_MAIN(ListPageTests)
#include "ui_listpage_tests.moc"
