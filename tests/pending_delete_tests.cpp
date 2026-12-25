// A removed row waits out its undo time, then commits, unless it is put back.

#include "ui/models/pendingdelete.h"

#include "core/timings.h"

#include <QTimer>
#include <QtTest>

#include <memory>

using namespace Qt::Literals::StringLiterals;

namespace {

Kivi::Timings timingsWithUndo(int undoMs) {
    Kivi::Timings timings = Kivi::kTimings;
    timings.ui.undo = undoMs;
    return timings;
}

} // namespace

class PendingDeleteTests : public QObject {
    Q_OBJECT

private slots:
    void undoPutsTheItemBack() {
        QStringList committed;
        kivi::ui::PendingDelete pending(timingsWithUndo(30), [&](const QString &id) { committed.append(id); });
        const QVariant item = QVariantMap{{u"text"_s, u"hello"_s}};
        pending.remove(u"a"_s, item);

        const std::optional<kivi::ui::PendingDelete::Held> back = pending.undo();
        QVERIFY(back.has_value());
        QCOMPARE(back->id, u"a"_s);
        QCOMPARE(back->item, item);

        bool elapsed = false;
        QTimer::singleShot(80, &pending, [&] { elapsed = true; });
        QTRY_VERIFY(elapsed);
        QVERIFY(committed.isEmpty());
    }

    void undoRestoresTheNamedRow() {
        QStringList committed;
        kivi::ui::PendingDelete pending(timingsWithUndo(30), [&](const QString &id) { committed.append(id); });
        const QVariant first(u"one"_s);
        const QVariant second(u"two"_s);
        pending.remove(u"a"_s, first);
        pending.remove(u"b"_s, second);

        const auto back = pending.undo(u"a"_s);
        QVERIFY(back.has_value());
        QCOMPARE(back->id, u"a"_s);
        QCOMPARE(back->item, first);
        QTRY_COMPARE(committed, QStringList{u"b"_s});
    }

    void missingIdDoesNotRestoreTheLatest() {
        QStringList committed;
        kivi::ui::PendingDelete pending(timingsWithUndo(30), [&](const QString &id) { committed.append(id); });
        const QVariant waiting(u"row"_s);
        pending.remove(u"a"_s, waiting);

        const auto back = pending.undo(u"missing"_s);
        QVERIFY(!back.has_value());
        QTRY_COMPARE(committed, QStringList{u"a"_s});
    }

    void emptyUndoRestoresTheLatest() {
        QStringList committed;
        kivi::ui::PendingDelete pending(timingsWithUndo(30), [&](const QString &id) { committed.append(id); });
        const QVariant earlier(u"one"_s);
        const QVariant latest(u"two"_s);
        pending.remove(u"a"_s, earlier);
        pending.remove(u"b"_s, latest);

        const auto back = pending.undo(u""_s);
        QVERIFY(back.has_value());
        QCOMPARE(back->id, u"b"_s);
        QCOMPARE(back->item, latest);
        QTRY_COMPARE(committed, QStringList{u"a"_s});
    }

    void waitEndsAndCommitsOnce() {
        QStringList committed;
        kivi::ui::PendingDelete pending(timingsWithUndo(30), [&](const QString &id) { committed.append(id); });
        pending.remove(u"a"_s, QVariant(u"row"_s));

        QTRY_COMPARE(committed.size(), 1);
        QCOMPARE(committed.at(0), u"a"_s);

        bool elapsed = false;
        QTimer::singleShot(80, &pending, [&] { elapsed = true; });
        QTRY_VERIFY(elapsed);
        QCOMPARE(committed.size(), 1);
    }

    void leaveCommitsWithoutWaiting() {
        QStringList committed;
        kivi::ui::PendingDelete pending(timingsWithUndo(60000), [&](const QString &id) { committed.append(id); });
        pending.remove(u"a"_s, QVariant(u"one"_s));
        pending.remove(u"b"_s, QVariant(u"two"_s));
        pending.leave();
        QCOMPARE(committed, QStringList({u"a"_s, u"b"_s}));
    }

    void closeCommitsWithoutWaiting() {
        QStringList committed;
        kivi::ui::PendingDelete pending(timingsWithUndo(60000), [&](const QString &id) { committed.append(id); });
        pending.remove(u"a"_s, QVariant(u"one"_s));
        pending.remove(u"b"_s, QVariant(u"two"_s));
        pending.close();
        QCOMPARE(committed, QStringList({u"a"_s, u"b"_s}));
    }

    void signOutCommitsWithoutWaiting() {
        QStringList committed;
        kivi::ui::PendingDelete pending(timingsWithUndo(60000), [&](const QString &id) { committed.append(id); });
        pending.remove(u"a"_s, QVariant(u"one"_s));
        pending.remove(u"b"_s, QVariant(u"two"_s));
        pending.signOut();
        QCOMPARE(committed, QStringList({u"a"_s, u"b"_s}));
    }

    void secondCommitDoesNothing() {
        QStringList committed;
        kivi::ui::PendingDelete *pending = nullptr;
        kivi::ui::PendingDelete holder(timingsWithUndo(30), [&](const QString &id) {
            committed.append(id);
            pending->leave();
            pending->close();
            pending->signOut();
        });
        pending = &holder;
        pending->remove(u"a"_s, QVariant(u"row"_s));
        pending->remove(u"a"_s, QVariant(u"row"_s));
        pending->leave();
        pending->close();
        pending->signOut();

        bool elapsed = false;
        QTimer::singleShot(80, pending, [&] { elapsed = true; });
        QTRY_VERIFY(elapsed);
        QCOMPARE(committed, QStringList{u"a"_s});
    }

    void destroyCommitsWaitingItems() {
        QStringList committed;
        {
            kivi::ui::PendingDelete pending(timingsWithUndo(60000),
                                            [&](const QString &id) { committed.append(id); });
            pending.remove(u"a"_s, QVariant(u"one"_s));
            pending.remove(u"b"_s, QVariant(u"two"_s));
        }
        QCOMPARE(committed, QStringList({u"a"_s, u"b"_s}));
    }

    void callbackDeletesTheObjectAndRecordsEachIdOnce() {
        QStringList committed;
        std::unique_ptr<kivi::ui::PendingDelete> pending;
        pending = std::make_unique<kivi::ui::PendingDelete>(timingsWithUndo(60000), [&](const QString &id) {
            committed.append(id);
            pending.reset();
        });
        pending->remove(u"a"_s, QVariant(u"one"_s));
        pending->remove(u"b"_s, QVariant(u"two"_s));
        pending->leave();
        QVERIFY(!pending);
        QCOMPARE(committed, QStringList({u"a"_s, u"b"_s}));
    }
};

QTEST_GUILESS_MAIN(PendingDeleteTests)
#include "pending_delete_tests.moc"
