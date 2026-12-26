// The tray: its rows, its view model, the popover window, the StatusNotifierItem
// on a private bus, and quitting. All data and servers are fake.

#include "core/paths.h"
#include "support/files.h"
#include "ui/theme.h"
#include "ui/tray/dbus_menu.h"
#include "ui/tray/dbus_tray_backend.h"
#include "ui/tray/sni_item.h"
#include "ui/tray/tray_host.h"
#include "ui/tray/tray_lifecycle.h"
#include "ui/tray/tray_popover_model.h"
#include "ui/tray/tray_popover_window.h"
#include "ui/tray/tray_rows.h"
#include "ui/tray/tray_search.h"

#include <QDBusConnectionInterface>
#include <QDBusInterface>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusPendingCall>
#include <QFile>
#include <QFontDatabase>
#include <QLocalServer>
#include <QLocalSocket>
#include <QProcess>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickStyle>
#include <QStandardPaths>
#include <QWindow>
#include <QtTest>

using namespace kivi::ui;

using kivi::ui::Theme;

namespace {

QString at(int minute) {
    return QStringLiteral("2026-12-01T10:%1:00.000Z").arg(minute, 2, 10, QLatin1Char('0'));
}

QDateTime when(int minute) {
    return QDateTime::fromString(at(minute), Qt::ISODateWithMs);
}

Take take(const QString &id, int minute, const QString &text, const QString &status = "complete",
          const QString &mode = "dictate") {
    Take row;
    row.id = id;
    row.createdAt = when(minute);
    row.mode = mode;
    row.status = status;
    row.formattedText = text;
    row.appName = QStringLiteral("Slack");
    return row;
}

Clip clip(const QString &id, int minute, const QString &text, const QString &source = "general") {
    Clip row;
    row.id = id;
    row.createdAt = when(minute);
    row.text = text;
    row.source = source;
    return row;
}

FailedTake failedTake(const QString &id, const QString &text, bool canRetry) {
    FailedTake row;
    row.id = id;
    row.formattedText = text;
    row.appName = QStringLiteral("Zed");
    row.canRetry = canRetry;
    return row;
}

QList<FailedTake> failedTakes(int count, bool canRetry = true) {
    QList<FailedTake> takes;
    for (int i = 0; i < count; ++i)
        takes.append(failedTake(QStringLiteral("f%1").arg(i), QStringLiteral("saved words %1").arg(i), canRetry));
    return takes;
}

QStringList keys(const QVariantList &rows) {
    QStringList result;
    for (const QVariant &row : rows)
        result.append(row.toMap().value("key").toString());
    return result;
}

// A signed-in model whose "clipboard" records what was copied.
struct FakeModel {
    QStringList copied;
    bool copyWorks = true;
    Kivi::Timings timings = [] {
        Kivi::Timings timings = Kivi::kTimings;
        timings.tray.searchDebounce = 10;
        timings.tray.copyAck = 60;
        timings.tray.copyFade = 30;
        return timings;
    }();
    TrayPopoverModel model{[this](const QString &text) {
                               if (copyWorks)
                                   copied.append(text);
                               return copyWorks;
                           },
                           timings};

    FakeModel() {
        model.setSignedIn(true);
        model.setTalkKey("L Ctrl");
    }

    QString ackText(const QString &key) const { return model.copyAcks().value(key).toMap().value("text").toString(); }
};

// The popover in its real window, themed from an empty directory.
struct Popover {
    QTemporaryDir themeDir;
    Theme theme{themeDir.path(), nullptr};
    QQmlEngine engine;
    FakeModel fake;
    std::unique_ptr<TrayPopoverWindow> window;
    QStringList warnings;

    explicit Popover(const QString &appearance = "light") {
        theme.setAppearance(appearance);
        QObject::connect(&engine, &QQmlEngine::warnings, &engine, [this](const QList<QQmlError> &errors) {
            for (const QQmlError &error : errors)
                warnings.append(error.toString());
        });
        engine.rootContext()->setContextProperty("theme", &theme);
        window = std::make_unique<TrayPopoverWindow>(&engine, &fake.model);
        if (!root())
            qFatal("%s", qPrintable(warnings.join('\n')));
    }

    QQuickItem *root() { return window->view()->rootObject(); }

    QList<QQuickItem *> items(const QString &name, QQuickItem *from = nullptr) {
        QList<QQuickItem *> found;
        for (QQuickItem *child : (from ? from : root())->childItems()) {
            if (child->objectName() == name)
                found.append(child);
            found.append(items(name, child));
        }
        return found;
    }

    QQuickItem *item(const QString &name) { return items("TrayLedgerView." + name).value(0); }

    bool shows(const QString &name) {
        QQuickItem *found = item(name);
        return found && found->isVisible();
    }

    void open() {
        window->toggle(QPoint());
        QVERIFY(QTest::qWaitForWindowExposed(window->view()));
        settle();
    }

    void settle() { QTest::qWait(50); }

    void click(QQuickItem *target) {
        QVERIFY(target && target->isVisible());
        const QPointF centre = target->mapToScene(QPointF(target->width() / 2, target->height() / 2));
        QTest::mouseClick(window->view(), Qt::LeftButton, Qt::NoModifier, centre.toPoint());
    }

    void key(Qt::Key code, Qt::KeyboardModifiers modifiers = Qt::NoModifier) {
        QTest::keyClick(window->view(), code, modifiers);
    }

    QString focused() {
        QQuickItem *focus = window->view()->activeFocusItem();
        return focus ? focus->objectName() : QString();
    }
};

void fillPopulated(TrayPopoverModel &model) {
    model.setTakes({take("t1", 30, "Can we move the design review to Thursday afternoon?"),
                    take("t2", 20, "Ship the fix behind the flag first,\nthen remove it next week."),
                    take("t3", 10, "Thanks, that works for me.")});
    model.setClipboardOn(true);
    model.setClipboardEntries({clip("c1", 25, "https://example.org/notes/release-checklist")});
    model.setFailedTakes({failedTake("f0", "the numbers for the quarterly summary are", true),
                          failedTake("f1", "", false)});
}

// The watcher a desktop's tray runs.
class FakeWatcher : public QObject {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.kde.StatusNotifierWatcher")
    Q_PROPERTY(bool IsStatusNotifierHostRegistered MEMBER hostRegistered)

public:
    bool hostRegistered = true;
    QStringList registered;

public slots:
    void RegisterStatusNotifierItem(const QString &service) { registered.append(service); }

signals:
    void StatusNotifierHostRegistered();
    void StatusNotifierHostUnregistered();
};

class PrivateBus {
public:
    bool start() {
        const QString daemon = QStandardPaths::findExecutable("dbus-daemon");
        if (daemon.isEmpty())
            return false;
        m_process.start(daemon, {"--session", "--nofork", "--print-address"});
        if (!m_process.waitForStarted() || !m_process.waitForReadyRead())
            return false;
        m_address = QString::fromUtf8(m_process.readLine()).trimmed();
        return !m_address.isEmpty();
    }

    QDBusConnection connect(const QString &name) const { return QDBusConnection::connectToBus(m_address, name); }

    ~PrivateBus() {
        m_process.kill();
        m_process.waitForFinished();
    }

private:
    QProcess m_process;
    QString m_address;
};

QDBusMessage finished(QDBusPendingCall call) {
    [&] { QTRY_VERIFY(call.isFinished()); }();
    return call.reply();
}

} // namespace

class TrayTests : public QObject {
    Q_OBJECT

private slots:
    void initTestCase() {
        QQuickStyle::setStyle("Material");
        for (const char *font : {"kivireading-500", "kivireading-600", "kivireading-700", "spacegrotesk-medium",
                                 "spacegrotesk-semibold"})
            QVERIFY(QFontDatabase::addApplicationFont(QStringLiteral(":/fonts/%1.ttf").arg(font)) >= 0);
    }

    void searchWordsAreTheTellingOnes() {
        QCOMPARE(searchWords("  "), QStringList());
        QCOMPARE(searchWords("Show me the “Budget”, please"), QStringList{"budget"});
        QCOMPARE(searchWords("the a"), (QStringList{"the", "a"}));
        QCOMPARE(searchWords("..."), QStringList{"..."});
        QCOMPARE(searchWords("don’t"), QStringList{"don't"});
        // The four longest, in the order typed.
        QCOMPARE(searchWords("cat elephant giraffe ox zebra heron"),
                 (QStringList{"elephant", "giraffe", "zebra", "heron"}));
        QVERIFY(everyWordIn({"cafe", "don't"}, "We don’t meet at the Café", ""));
        QVERIFY(everyWordIn({"raw", "formatted"}, "formatted", "raw"));
        QVERIFY(!everyWordIn({"missing"}, "formatted", "raw"));
    }

    void recentRowsAreFinishedTakesAndCopiedText() {
        RecentSources sources;
        sources.takes = {take("retried", 12, "kept retry", "retried"),
                         take("suspect", 11, "kept suspect", "suspect"),
                         take("new", 9, "newest"),
                         take("edit", 8, "edited", "complete", "edit"),
                         take("both", 7, "both modes", "complete", "dictateEdit"),
                         take("other", 59, "no", "complete", "clipboard"),
                         take("failed", 58, "no", "failed"),
                         take("raw", 56, "no", "rawOnly"),
                         take("pending", 55, "no", "audioPending"),
                         take("done", 54, "no", "recovered"),
                         take("listed", 53, "no"),
                         take("old", 1, "oldest")};
        sources.failed = {failedTake("listed", "no", true)};
        sources.clipboard = {clip("copy", 10, "copied\ntext"), clip("own", 50, "no", "kivi")};

        const QList<Row> rows = recentRows(sources, {});
        QCOMPARE(keys(rowsToMaps(rows)), (QStringList{"retried", "suspect", "copy", "new"}));
        QCOMPARE(rows.at(2).app, QString("clipboard"));
        QCOMPARE(rows.at(2).preview, QString("copied text"));
        QCOMPARE(rows.at(2).text, QString("copied\ntext"));
        QCOMPARE(keys(rowsToMaps(recentRows(sources, "edited"))), (QStringList{"edit"}));
        QCOMPARE(keys(rowsToMaps(recentRows(sources, "both"))), (QStringList{"both"}));
    }

    void retriedRowsReplaceTheirTake() {
        RecentSources sources;
        sources.takes = {take("a", 1, "before the retry")};
        sources.recovered = {recoveredFromMap(QVariantMap{{"takeId", "a"},
                                                         {"retriedAt", at(5)},
                                                         {"text", "after the retry"},
                                                         {"app_name", "Zed"}})};
        const QList<Row> rows = recentRows(sources, {});
        QCOMPARE(rows.size(), 1);
        QCOMPARE(rows.at(0).text, QString("after the retry"));
        QVERIFY(rows.at(0).retried);
    }

    void blankTakesAreNotRows() {
        RecentSources sources;
        sources.takes = {take("blank", 9, "  "), take("a", 8, "one"),
                         takeFromMap(QVariantMap{{"id", "raw"},
                                                 {"created_at", at(7)},
                                                 {"mode", "dictate"},
                                                 {"status", "complete"},
                                                 {"raw_text", "only raw"}})};
        QCOMPARE(keys(rowsToMaps(recentRows(sources, {}))), (QStringList{"a", "raw"}));
    }

    void aSearchShowsUpToThirtyMatches() {
        RecentSources sources;
        for (int i = 0; i < 40; ++i)
            sources.takes.append(take(QStringLiteral("t%1").arg(i), i, "the budget draft"));
        sources.clipboard = {clip("c", 59, "Budget draft link"),
                             clip("d", 58, "something else")};
        sources.recovered = {recoveredFromMap(
            QVariantMap{{"takeId", "r"}, {"retriedAt", at(59)}, {"text", "budget draft"}})};
        QCOMPARE(recentRows(sources, {}).size(), 4);
        const QList<Row> rows = recentRows(sources, "budget draft");
        QCOMPARE(rows.size(), 30);
        QCOMPARE(keys(rowsToMaps(rows)).first(), QString("c"));
        QVERIFY(!keys(rowsToMaps(rows)).contains("r"));
        QVERIFY(!keys(rowsToMaps(rows)).contains("d"));
    }

    void failedRowsSayWhatIsLeftOfTheTake() {
        const QList<FailedTake> failed{failedTake("text", "line\none", true),
                                       failedTake("audio", "", true),
                                       failedTake("gone", "", false)};
        const QList<Row> rows = failedRows(failed, 5, recoveryFromMap({{"busy", true}, {"activeKey", "audio"}}));
        QCOMPARE(rows.at(0).preview, QString("line one"));
        QCOMPARE(rows.at(1).preview, QString("no text yet"));
        QVERIFY(rows.at(1).retrying);
        QCOMPARE(rows.at(2).preview, QString("nothing captured · unrecoverable"));
        QVERIFY(rows.at(2).unrecoverable);
    }

    void recoveryStatusReadsTheProgress() {
        QCOMPARE(recoveryStatus({}, 2), QString());
        QCOMPARE(recoveryStatus({}, 0), QString("no retry source"));
        QCOMPARE(recoveryStatus(recoveryFromMap({{"busy", true}, {"completed", 1}, {"total", 3}}), 2),
                 QString("retrying 2/3…"));
        QCOMPARE(recoveryStatus(recoveryFromMap({{"busy", true}, {"completed", 3}, {"total", 3}}), 2),
                 QString("retrying 3/3…"));
        QCOMPARE(recoveryStatus(recoveryFromMap({{"total", 2}, {"recovered", 2}}), 0), QString("2 recovered"));
        QCOMPARE(recoveryStatus(recoveryFromMap({{"total", 3}, {"recovered", 1}, {"failed", 2}}), 1),
                 QString("1 recovered · 2 still failed"));
        QCOMPARE(recoveryStatus(recoveryFromMap({{"message", "offline"}}), 1), QString("offline"));
        QCOMPARE(recoveryStatus(recoveryFromMap({{"message", "offline"}}), 0), QString("no retry source · offline"));
    }

    void emptyTextFollowsTheState() {
        FakeModel fake;
        TrayPopoverModel &model = fake.model;
        QCOMPARE(model.emptyText(), QString("nothing dictated yet — press L Ctrl anywhere"));
        model.setLoading(true);
        QCOMPARE(model.emptyText(), QString());
        model.setLoading(false);
        model.setLoadError(true);
        QCOMPARE(model.emptyText(), QString("couldn’t refresh takes"));
        QVERIFY(model.refreshFailed());
        model.setLoadError(false);
        model.setSearchQuery("zebra");
        QTRY_COMPARE(model.emptyText(), QString("no matches"));
        model.setSignedIn(false);
        QCOMPARE(model.emptyText(), QString());
        QCOMPARE(model.searchQuery(), QString());
        QCOMPARE(model.activeQuery(), QString());
    }

    void aSignedOutPopoverHasNoRows() {
        FakeModel fake;
        fillPopulated(fake.model);
        fake.model.setSignedIn(false);
        QVERIFY(fake.model.recentRows().isEmpty());
        QVERIFY(!fake.model.failedVisible());
        QSignalSpy toggle(&fake.model, &TrayPopoverModel::clipboardToggleRequested);
        fake.model.toggleClipboard();
        QCOMPARE(toggle.count(), 0);
    }

    void clipboardToggleAndTooltip() {
        FakeModel fake;
        TrayPopoverModel &model = fake.model;
        model.setClipboardEntries({clip("c", 1, "copied")});
        QCOMPARE(model.clipboardLabel(), QString("system clipboard off"));
        QVERIFY(model.recentRows().isEmpty());
        QSignalSpy toggle(&model, &TrayPopoverModel::clipboardToggleRequested);
        model.toggleClipboard();
        QCOMPARE(toggle.takeFirst().at(0).toBool(), true);
        model.setClipboardOn(true);
        QCOMPARE(model.clipboardLabel(), QString("system clipboard on"));
        QCOMPARE(model.recentRows().size(), 1);

        QCOMPARE(model.clipboardTooltip(), QString("capture and show copied text on this device"));
        model.setClipboardPersistenceError("could not save");
        QCOMPARE(model.clipboardTooltip(), QString("could not save"));
        model.setClipboardCaptureError("could not capture");
        QCOMPARE(model.clipboardTooltip(), QString("could not capture"));
    }

    void searchWaitsForAPauseAndIsBounded() {
        FakeModel fake;
        TrayPopoverModel &model = fake.model;
        model.setTakes({take("a", 1, "alpha"), take("b", 2, "beta")});
        QSignalSpy rows(&model, &TrayPopoverModel::recentRowsChanged);
        model.setSearchQuery("al");
        model.setSearchQuery(" alpha ");
        QCOMPARE(rows.count(), 0);
        QTRY_COMPARE(model.activeQuery(), QString("alpha"));
        QCOMPARE(rows.count(), 1);
        QCOMPARE(keys(model.recentRows()), QStringList{"a"});
        model.setSearchQuery(QString(600, 'x'));
        QCOMPARE(model.searchQuery().size(), 512);
        QCOMPARE(Kivi::kTimings.tray.searchDebounce, 150);
    }

    void aCopyIsAcknowledgedThenFades() {
        QCOMPARE(Kivi::kTimings.tray.copyAck, 1500);
        QCOMPARE(Kivi::kTimings.tray.copyFade, 150);
        FakeModel fake;
        fake.model.setTakes({take("a", 1, "two\nlines")});
        QStringList states;
        connect(&fake.model, &TrayPopoverModel::copyAcksChanged, this, [&] {
            const QVariantMap ack = fake.model.copyAcks().value("a").toMap();
            states << (ack.isEmpty() ? "gone" : ack.value("fading").toBool() ? "fading" : "shown");
        });
        fake.model.copyRow("a");
        QCOMPARE(fake.copied, QStringList{"two\nlines"});
        QCOMPARE(fake.ackText("a"), QString("copied — go paste it"));
        QTRY_COMPARE(states, (QStringList{"shown", "fading", "gone"}));
    }

    void aSecondCopyRestartsTheAcknowledgement() {
        FakeModel fake;
        fake.model.setTakes({take("a", 1, "text")});
        fake.model.copyRow("a");
        QTest::qWait(40);
        fake.model.copyRow("a");
        QTest::qWait(40);
        QVERIFY(!fake.model.copyAcks().value("a").toMap().value("fading").toBool());
        QTRY_VERIFY(!fake.model.copyAcks().contains("a"));
    }

    void aFailedCopyStaysUntilThePopoverCloses() {
        FakeModel fake;
        fake.copyWorks = false;
        fake.model.setTakes({take("a", 1, "text")});
        fake.model.copyRow("a");
        QTest::qWait(150);
        QCOMPARE(fake.ackText("a"), QString("couldn’t copy — try again"));
        QVERIFY(fake.model.copyAcks().value("a").toMap().value("error").toBool());
        fake.model.reset();
        QVERIFY(fake.model.copyAcks().isEmpty());
    }

    void failedListGrowsFromFiveByTwenty() {
        FakeModel fake;
        TrayPopoverModel &model = fake.model;
        model.setFailedTakes(failedTakes(5));
        QCOMPARE(model.failedTitle(), QString("failed takes"));
        QVERIFY(!model.showMoreVisible());
        model.setFailedTakes(failedTakes(40));
        QCOMPARE(model.failedTitle(), QString("failed takes · 40"));
        QCOMPARE(model.failedRows().size(), 5);
        QSignalSpy focus(&model, &TrayPopoverModel::focusRequested);
        model.showMoreFailed();
        QCOMPARE(model.failedRows().size(), 25);
        QCOMPARE(focus.takeFirst().at(0).toString(), QString("f5"));
        model.showMoreFailed();
        QCOMPARE(model.failedRows().size(), 40);
        QVERIFY(!model.showMoreVisible());
        model.reset();
        QCOMPARE(model.failedRows().size(), 5);
    }

    void retryAllIsOfferedOnlyWhenItCanRun() {
        FakeModel fake;
        TrayPopoverModel &model = fake.model;
        QSignalSpy all(&model, &TrayPopoverModel::retryAllRequested);
        model.setFailedTakes(failedTakes(1));
        QVERIFY(model.retryAllVisible());
        QCOMPARE(model.retryAllTooltip(), QString("retry 1 failed take, one at a time"));
        QCOMPARE(model.retryAllName(), QString("retry all 1 available failed takes"));
        model.setFailedTakes(failedTakes(2));
        QCOMPARE(model.retryAllTooltip(), QString("retry 2 failed takes, one at a time"));
        model.retryAll();
        QCOMPARE(all.count(), 1);

        Recovery busy;
        busy.busy = true;
        busy.total = 2;
        model.setRecoveryProgress(busy);
        QVERIFY(!model.retryAllVisible());
        QSignalSpy one(&model, &TrayPopoverModel::retryRequested);
        QSignalSpy dismiss(&model, &TrayPopoverModel::dismissFailedRequested);
        model.retry("f0");
        model.dismissFailed("f0");
        QCOMPARE(one.count() + dismiss.count(), 0);

        Recovery done;
        done.total = 2;
        done.recovered = 2;
        model.setRecoveryProgress(done);
        QVERIFY(model.recoveryDone());
        model.retry("f0");
        model.dismissFailed("f1");
        QCOMPARE(one.takeFirst().at(0).toString(), QString("f0"));
        QCOMPARE(dismiss.takeFirst().at(0).toString(), QString("f1"));

        model.setFailedTakes(failedTakes(2, false));
        QVERIFY(!model.retryAllVisible());
    }

    void searchingHidesFailedTakes() {
        FakeModel fake;
        fake.model.setFailedTakes(failedTakes(2));
        QVERIFY(fake.model.failedVisible());
        QCOMPARE(fake.model.emptyText(), QString());
        fake.model.setSearchQuery("zebra");
        QTRY_VERIFY(!fake.model.failedVisible());
        QVERIFY(fake.model.failedRows().isEmpty());
    }

    void linksDismissThePopoverThenAct() {
        FakeModel fake;
        TrayPopoverModel &model = fake.model;
        QStringList seen;
        connect(&model, &TrayPopoverModel::dismissRequested, this, [&] { seen << "dismiss"; });
        connect(&model, &TrayPopoverModel::openRequested, this, [&] { seen << "open"; });
        connect(&model, &TrayPopoverModel::historyRequested, this, [&](const QString &q) { seen << "history:" + q; });
        connect(&model, &TrayPopoverModel::settingsRequested, this, [&] { seen << "settings"; });
        connect(&model, &TrayPopoverModel::quitRequested, this, [&] { seen << "quit"; });
        model.open();
        model.setSearchQuery("  plan ");
        model.openHistory();
        model.openSettings();
        model.quit();
        QCOMPARE(seen, (QStringList{"dismiss", "open", "dismiss", "history:plan", "dismiss", "settings", "dismiss",
                                    "quit"}));
    }

    void popoverShowsRowsAndAnswersClicks() {
        Popover popover;
        fillPopulated(popover.fake.model);
        popover.open();

        QCOMPARE(popover.root()->width(), 320.0);
        QVERIFY(popover.root()->height() <= 640);
        QCOMPARE(popover.items("TrayLedgerView.RecentTakeRow").size(), 4);
        QCOMPARE(popover.items("TrayLedgerView.FailedTakeRow").size(), 2);
        QVERIFY(popover.shows("RetryAll"));
        QVERIFY(!popover.shows("SignIn"));
        QVERIFY(!popover.shows("Empty"));
        QCOMPARE(popover.item("ClipboardToggle")->property("text").toString(), QString("system clipboard on"));
        QCOMPARE(popover.item("HintKeycap")->property("label").toString(), QString("L Ctrl"));

        popover.click(popover.items("TrayLedgerView.RecentTakeRow").first());
        QCOMPARE(popover.fake.copied.size(), 1);
        QQuickItem *ack = popover.items("TrayLedgerView.CopyAck").first();
        QVERIFY(ack->isVisible());
        QCOMPARE(ack->property("text").toString(), QString("copied — go paste it"));
        QTRY_VERIFY(!popover.items("TrayLedgerView.CopyAck").first()->isVisible());

        QSignalSpy retry(&popover.fake.model, &TrayPopoverModel::retryRequested);
        popover.click(popover.items("TrayLedgerView.RetryFailedTake").first());
        QCOMPARE(retry.count(), 1);
        QVERIFY2(popover.warnings.isEmpty(), qPrintable(popover.warnings.join('\n')));
    }

    void popoverSignedOutAndNarrating() {
        Popover popover;
        popover.fake.model.setSignedIn(false);
        popover.open();
        QVERIFY(popover.shows("SignIn"));
        QVERIFY(!popover.shows("FailedPanel"));
        QVERIFY(!popover.item("ClipboardToggle")->isEnabled());
        popover.fake.model.setNarrationText("listening");
        popover.fake.model.setNarrationTone("listen");
        QVERIFY(popover.shows("Hint"));
        QVERIFY(!popover.shows("HintKeycap"));
        QCOMPARE(popover.item("Hint")->property("color").value<QColor>(),
                 popover.theme.colors().value("stateListening").value<QColor>());
        QSignalSpy open(&popover.fake.model, &TrayPopoverModel::openRequested);
        popover.click(popover.item("SignIn"));
        QCOMPARE(open.count(), 1);
        QVERIFY(!popover.window->visible());
        QVERIFY2(popover.warnings.isEmpty(), qPrintable(popover.warnings.join('\n')));
    }

    void popoverScrollsALongList() {
        Popover popover;
        popover.fake.model.setFailedTakes(failedTakes(30));
        popover.open();
        // A short screen takes the height from the list, not from the footer.
        QVERIFY(popover.root()->setProperty("availableHeight", 500));
        QTRY_COMPARE(popover.root()->height(), 500.0);
        QVERIFY(popover.root()->setProperty("availableHeight", 640));
        QQuickItem *scroll = popover.item("RowsScroll");
        QCOMPARE(popover.items("TrayLedgerView.FailedTakeRow").size(), 5);
        // Five failed rows sit under the 340 max, so the scroller sizes to them.
        QTRY_COMPARE(scroll->height(), scroll->property("contentHeight").toDouble());
        QVERIFY(scroll->height() < 340.0);
        QVERIFY(popover.root()->height() <= 640);

        // A taller screen lets that max apply once the rest of the list is shown.
        QVERIFY(popover.root()->setProperty("availableHeight", 800));
        popover.click(popover.item("ShowMoreFailedTakes"));
        QCOMPARE(popover.fake.model.failedRows().size(), 25);
        QTRY_VERIFY(scroll->property("contentHeight").toDouble() > 340.0);
        QTRY_COMPARE(scroll->height(), 340.0);
        QVERIFY(scroll->property("contentHeight").toDouble() > scroll->height());

        popover.click(popover.item("Search"));
        popover.key(Qt::Key_S);
        QCOMPARE(popover.fake.model.searchQuery(), QString("s"));
        QTRY_VERIFY(!popover.shows("FailedPanel"));
        QVERIFY(popover.shows("ClearSearch"));
        QTRY_COMPARE(scroll->height(), qMin(scroll->property("contentHeight").toDouble(), 320.0));
        popover.click(popover.item("ClearSearch"));
        QCOMPARE(popover.fake.model.searchQuery(), QString());
        QCOMPARE(popover.item("Search")->property("text").toString(), QString());
    }

    void popoverKeys() {
        Popover popover;
        fillPopulated(popover.fake.model);
        QSignalSpy quit(&popover.fake.model, &TrayPopoverModel::quitRequested);
        QSignalSpy settings(&popover.fake.model, &TrayPopoverModel::settingsRequested);

        popover.open();
        popover.key(Qt::Key_Escape);
        QVERIFY(!popover.window->visible());
        popover.open();
        popover.key(Qt::Key_Comma, Qt::ControlModifier);
        QCOMPARE(settings.count(), 1);
        popover.open();
        popover.click(popover.item("Search"));
        popover.key(Qt::Key_Q, Qt::ControlModifier);
        QCOMPARE(quit.count(), 1);
    }

    void tabCyclesThroughThePopover() {
        Popover popover;
        fillPopulated(popover.fake.model);
        popover.open();
        QStringList order;
        for (int i = 0; i < 40; ++i) {
            popover.key(Qt::Key_Tab);
            const QString name = popover.focused();
            if (order.contains(name) && name == order.first())
                break;
            order.append(name);
        }
        QCOMPARE(order.first(), QString("TrayLedgerView.Open_Click"));
        QCOMPARE(order.last(), QString("TrayLedgerView.Quit_Click"));
        for (const char *name : {"ClipboardToggle", "Search", "RecentTakeRow", "RetryAll", "FailedTakeRow",
                                 "RetryFailedTake", "DismissFailedTake", "History_Click", "Settings_Click"})
            QVERIFY2(order.contains(QStringLiteral("TrayLedgerView.") + name), name);
    }

    void focusStaysOnItsRowWhenTheListIsRebuilt() {
        Popover popover;
        fillPopulated(popover.fake.model);
        popover.open();
        QQuickItem *row = popover.items("TrayLedgerView.RecentTakeRow").at(1);
        row->forceActiveFocus(Qt::TabFocusReason);
        const QString focusKey = row->property("focusKey").toString();

        QList<Take> takes{take("t1", 30, "Can we move the design review to Thursday afternoon?"),
                          take("t2", 20, "Ship the fix behind the flag first,\nthen remove it next week."),
                          take("t3", 10, "Thanks, that works for me."),
                          take("t9", 40, "a newer take")};
        popover.fake.model.setTakes(takes);
        popover.settle();
        QCOMPARE(popover.window->view()->activeFocusItem()->property("focusKey").toString(), focusKey);

        popover.fake.model.setTakes({});
        popover.fake.model.setClipboardOn(false);
        popover.settle();
        QCOMPARE(popover.focused(), QString("TrayLedgerView.Search"));
    }

    void popoverHangsFromTheNearestCorner() {
        const QRect screen(0, 0, 1920, 1080);
        QCOMPARE(popoverEdges(QPoint(), screen), Qt::TopEdge | Qt::RightEdge);
        QCOMPARE(popoverEdges(QPoint(1800, 1060), screen), Qt::BottomEdge | Qt::RightEdge);
        QCOMPARE(popoverEdges(QPoint(40, 10), screen), Qt::TopEdge | Qt::LeftEdge);
    }

    void activationTogglesThePopover() {
        Popover popover;
        popover.window->toggle(QPoint());
        QVERIFY(popover.window->visible());
        popover.window->toggle(QPoint());
        QVERIFY(!popover.window->visible());
    }

    void trayIconRegistersWithTheDesktop() {
        PrivateBus bus;
        if (!bus.start())
            QSKIP("dbus-daemon is not installed");
        QDBusConnection desktop = bus.connect("desktop");
        QDBusConnection app = bus.connect("app");
        QVERIFY(desktop.isConnected() && app.isConnected());

        auto backend = std::make_unique<DbusTrayBackend>(app);
        DbusTrayBackend *tray = backend.get();
        TrayHost host(std::move(backend));
        QSignalSpy availability(&host, &TrayHost::trayAvailableChanged);
        QSignalSpy activations(&host, &TrayHost::activated);
        QSignalSpy commands(&host, &TrayHost::commandRequested);
        host.start();

        // No watcher: no icon and no error.
        QTest::qWait(100);
        QVERIFY(!host.trayAvailable());
        QCOMPARE(host.settingsNote(), QString("Tray unavailable on this desktop"));

        FakeWatcher watcher;
        const auto everything = QDBusConnection::ExportAllSlots | QDBusConnection::ExportAllProperties
                                | QDBusConnection::ExportAllSignals;
        QVERIFY(desktop.registerObject("/StatusNotifierWatcher", &watcher, everything));
        QVERIFY(desktop.registerService("org.kde.StatusNotifierWatcher"));
        QTRY_VERIFY(host.trayAvailable());
        QCOMPARE(watcher.registered, QStringList{tray->serviceName()});
        QCOMPARE(host.settingsNote(), QString());

        watcher.hostRegistered = false;
        emit watcher.StatusNotifierHostUnregistered();
        QTRY_VERIFY(!host.trayAvailable());
        watcher.hostRegistered = true;
        emit watcher.StatusNotifierHostRegistered();
        QTRY_VERIFY(host.trayAvailable());

        const auto call = [&](const QString &path, const QString &interface, const QString &method,
                              const QVariantList &arguments) {
            QDBusMessage message = QDBusMessage::createMethodCall(tray->serviceName(), path, interface, method);
            message.setArguments(arguments);
            return finished(desktop.asyncCall(message));
        };
        const auto property = [&](const QString &name) {
            const QDBusMessage reply = call("/StatusNotifierItem", "org.freedesktop.DBus.Properties", "Get",
                                            {"org.kde.StatusNotifierItem", name});
            return reply.arguments().value(0).value<QDBusVariant>().variant();
        };
        QCOMPARE(property("Id").toString(), QString("kivi"));
        QCOMPARE(property("IconName").toString(), QString("kivi"));
        QCOMPARE(property("ItemIsMenu").toBool(), false);
        QCOMPARE(property("Menu").value<QDBusObjectPath>().path(), QString("/MenuBar"));
        const auto toolTip = qdbus_cast<SniToolTip>(property("ToolTip").value<QDBusArgument>());
        QCOMPARE(toolTip.title, QString("Kivi"));
        QCOMPARE(toolTip.iconPixmap.size(), 5);
        QCOMPARE(toolTip.iconPixmap.first().data.size(), 16 * 16 * 4);

        call("/StatusNotifierItem", "org.kde.StatusNotifierItem", "Activate", {10, 20});
        QCOMPARE(activations.takeFirst().at(0).toPoint(), QPoint(10, 20));

        host.setSignedIn(true);
        const QDBusMessage layout = call("/MenuBar", "com.canonical.dbusmenu", "GetLayout", {0, -1, QStringList()});
        QCOMPARE(layout.signature(), QString("u(ia{sv}av)"));
        const auto top = qdbus_cast<DbusMenuLayoutItem>(layout.arguments().at(1).value<QDBusArgument>());
        QStringList labels;
        for (const QVariant &child : top.children) {
            const auto entry = qdbus_cast<DbusMenuLayoutItem>(
                child.value<QDBusVariant>().variant().value<QDBusArgument>());
            labels << entry.properties.value("label", "-").toString();
        }
        QCOMPARE(labels, (QStringList{"open kivi", "history", "settings", "-", "system clipboard off", "-",
                                      "quit kivi"}));

        const QVariant data = QVariant::fromValue(QDBusVariant(0));
        call("/MenuBar", "com.canonical.dbusmenu", "Event", {7, "clicked", data, uint(0)});
        QCOMPARE(commands.takeFirst().at(0).value<Command>(), Command::Quit);

        desktop.unregisterService("org.kde.StatusNotifierWatcher");
        QTRY_VERIFY(!host.trayAvailable());
        QVERIFY(desktop.registerService("org.kde.StatusNotifierWatcher"));
        QTRY_VERIFY(host.trayAvailable());
        QCOMPARE(watcher.registered.size(), 2);

        host.stop();
        QVERIFY(!host.trayAvailable());
        QTRY_VERIFY(!desktop.interface()->isServiceRegistered(watcher.registered.first()));
        QDBusConnection::disconnectFromBus("app");
        QDBusConnection::disconnectFromBus("desktop");
    }

    void signedOutMenuCannotToggleTheClipboard() {
        DbusMenu menu;
        QList<Command> chosen;
        menu.commandChosen = [&](Command command) { chosen << command; };
        menu.setEntries(fallbackMenu(false, false));
        menu.Event(8, "clicked", QDBusVariant(0), 0);
        QVERIFY(chosen.isEmpty());
        menu.setEntries(fallbackMenu(true, true));
        menu.Event(5, "clicked", QDBusVariant(0), 0);
        QCOMPARE(chosen, QList<Command>{Command::ToggleClipboard});
        QCOMPARE(menu.GetProperty(5, "label").variant().toString(), QString("system clipboard on"));
    }

    void quittingStopsEverythingInOrderOnce() {
        QStringList done;
        const auto step = [&](const char *name) { return [&done, name] { done << name; }; };
        QuitSteps steps{step("take"),    step("flush"), step("clipboard"), step("pill"),
                        step("hotkeys"), step("gui"),   {},
                        [&](int code) { done << QStringLiteral("exit %1").arg(code); }};
        steps.stopService = [&](const std::function<void()> &finished) {
            done << QStringLiteral("service");
            finished();
        };
        QuitSequence sequence(steps);
        sequence.run();
        sequence.run();
        QCOMPARE(done, (QStringList{"take", "flush", "clipboard", "pill", "hotkeys", "gui", "service", "exit 0"}));
        QuitSequence nothingRunning{QuitSteps{}};
        nothingRunning.run();
    }

    void quittingWaitsUntilTheServiceStops() {
        QStringList done;
        std::function<void()> finished;
        QuitSteps steps;
        steps.cancelActiveTake = [&] { done << QStringLiteral("take"); };
        steps.stopService = [&](const std::function<void()> &doneStopping) {
            done << QStringLiteral("service");
            finished = doneStopping;
        };
        steps.exit = [&](int code) { done << QStringLiteral("exit %1").arg(code); };
        QuitSequence sequence(steps);
        sequence.run();
        QCOMPARE(done, (QStringList{QStringLiteral("take"), QStringLiteral("service")}));
        QVERIFY(finished);
        finished();
        QCOMPARE(done, (QStringList{QStringLiteral("take"), QStringLiteral("service"), QStringLiteral("exit 0")}));
    }

    void shutdownReportsFalseWhenTheWaitRunsOut() {
        support::ServiceProfile profile;
        QVERIFY(QDir().mkpath(profile.dir.path() + QStringLiteral("/run")));
        QFile socket(KiviPaths::socketPath());
        QVERIFY(socket.open(QIODevice::WriteOnly));
        socket.close();

        bool answered = false;
        bool accepted = true;
        shutdownService(this, [&](bool ok) {
            accepted = ok;
            answered = true;
        });
        QTRY_VERIFY_WITH_TIMEOUT(answered, 5000);
        QVERIFY(!accepted);
    }

    void shuttingDownAServiceThatIsNotRunningSucceeds() {
        support::ServiceProfile profile;
        bool accepted = false;
        bool answered = false;
        shutdownService(this, [&](bool ok) {
            accepted = ok;
            answered = true;
        });
        QVERIFY(answered);
        QVERIFY(accepted);
    }

    void shutdownAsksTheServiceAndReportsItsAnswer_data() {
        QTest::addColumn<bool>("accepted");
        QTest::newRow("accepted") << true;
        QTest::newRow("refused") << false;
    }

    void shutdownAsksTheServiceAndReportsItsAnswer() {
        QFETCH(bool, accepted);
        support::ServiceProfile profile;
        QVERIFY(QDir().mkpath(profile.dir.path() + "/run"));
        QLocalServer service;
        QVERIFY(service.listen(KiviPaths::socketPath()));
        QStringList commands;
        connect(&service, &QLocalServer::newConnection, this, [&] {
            QLocalSocket *client = service.nextPendingConnection();
            connect(client, &QLocalSocket::readyRead, this, [&, client] {
                while (client->canReadLine()) {
                    const QJsonObject request = QJsonDocument::fromJson(client->readLine()).object();
                    const QString command = request.value(QStringLiteral("command")).toString();
                    commands << command;
                    QJsonObject reply{{QStringLiteral("id"), request.value(QStringLiteral("id"))},
                                      {QStringLiteral("ok"), command == QLatin1String("shutdown") ? accepted : true}};
                    if (command != QLatin1String("shutdown")) {
                        reply.insert(QStringLiteral("result"),
                                     QJsonObject{{QStringLiteral("protocol"), 2},
                                                 {QStringLiteral("version"), QCoreApplication::applicationVersion()}});
                    }
                    client->write(QJsonDocument(reply).toJson(QJsonDocument::Compact) + '\n');
                    client->flush();
                }
            });
        });
        bool answered = false;
        bool ok = false;
        shutdownService(this, [&](bool acceptedNow) {
            ok = acceptedNow;
            answered = true;
        });
        QTRY_VERIFY(answered);
        QCOMPARE(ok, accepted);
        QCOMPARE(commands, (QStringList{QStringLiteral("hello"), QStringLiteral("shutdown")}));
    }

    void closingTheWindowDependsOnTheTray() {
        bool tray = true;
        int quits = 0;
        QWindow window;
        CloseToTray policy(&window, [&] { return tray; }, [&] { ++quits; });
        window.show();
        QVERIFY(!window.close());
        QVERIFY(!window.isVisible());
        QCOMPARE(quits, 0);
        tray = false;
        window.show();
        QVERIFY(window.close());
        QCOMPARE(quits, 1);
    }

    // KIVI_TRAY_RENDERS=<dir> writes the popover in both appearances.
    void renders() {
        const QString out = qEnvironmentVariable("KIVI_TRAY_RENDERS");
        if (out.isEmpty())
            QSKIP("set KIVI_TRAY_RENDERS to write renders");
        QVERIFY(QDir().mkpath(out));
        for (const QString appearance : {"light", "dark"}) {
            for (const QString state : {"populated", "empty", "signed-out", "recovering", "searching"}) {
                Popover popover(appearance);
                TrayPopoverModel &model = popover.fake.model;
                if (state != "empty")
                    fillPopulated(model);
                if (state == "signed-out")
                    model.setSignedIn(false);
                if (state == "recovering") {
                    model.setFailedTakes(failedTakes(7));
                    Recovery progress;
                    progress.busy = true;
                    progress.total = 7;
                    progress.completed = 1;
                    progress.activeKey = QStringLiteral("f1");
                    model.setRecoveryProgress(progress);
                    model.setNarrationText("listening…");
                    model.setNarrationTone("listen");
                }
                if (state == "searching") {
                    model.setSearchQuery("review");
                    QTRY_COMPARE(model.activeQuery(), QString("review"));
                }
                popover.open();
                if (state == "populated")
                    popover.click(popover.items("TrayLedgerView.RecentTakeRow").first());
                if (state == "recovering")
                    popover.item("RowsScroll")->setProperty("contentY", 100);
                QTest::mouseMove(popover.window->view(), QPoint(2, 2));
                QTest::qWait(400);
                if (state == "populated")
                    model.copyRow("t1");
                QTest::qWait(30);
                const QString path = QStringLiteral("%1/popover-%2-%3.png").arg(out, state, appearance);
                QVERIFY(popover.window->view()->grabWindow().save(path));
                QVERIFY2(popover.warnings.isEmpty(), qPrintable(popover.warnings.join('\n')));
            }
        }
    }
};

QTEST_MAIN(TrayTests)
#include "tray_tests.moc"
