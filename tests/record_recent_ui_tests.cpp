// Record Recent section: Windows copy, rows, and keys. Layout rules live elsewhere.

#include "core/record_copy.h"
#include "ui/theme.h"

#include <QAccessible>
#include <QDir>
#include <QImage>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQmlExpression>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QRegularExpression>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTimeZone>
#include <QtTest>

using namespace Kivi;

namespace {

const QString kWeek = QStringLiteral("You\u2019ve used this week\u2019s words. They reset on Monday.");
const QString kMonth = QStringLiteral("You\u2019ve used this month\u2019s words. They renew next month.");
const QString kAudio = QStringLiteral("You\u2019ve used this month\u2019s talking time. It renews next month.");
const QString kOrg = QStringLiteral("Your workspace is turned off. Ask its admin to turn it back on.");
const QString kFallback = QStringLiteral("Kivi can\u2019t take new words right now. Settings \u25b8 Plan says why.");
const QString kOffline = QStringLiteral("Takes stay on this PC. Retry them when you\u2019re back online.");
const QString kEmptyPreview = QStringLiteral("No words in this take.");
const QString kRetriedTip = QStringLiteral("Kivi couldn\u2019t finish this take at first. It was retried and is done now.");

QQuickItem *createItem(QQmlEngine &engine, const QString &url, const QVariantMap &props, const QSize &size) {
    QQmlComponent component(&engine, QUrl(url));
    if (component.isError()) {
        qWarning() << component.errors();
        return nullptr;
    }
    QObject *object = component.beginCreate(engine.rootContext());
    if (!object)
        return nullptr;
    component.completeCreate();
    for (auto it = props.cbegin(); it != props.cend(); ++it)
        object->setProperty(it.key().toUtf8().constData(), it.value());
    auto *item = qobject_cast<QQuickItem *>(object);
    if (!item)
        return nullptr;
    item->setWidth(size.width());
    item->setHeight(size.height());
    return item;
}

QQuickItem *createThemedHost(QQmlEngine &engine, QQuickItem *parent, int width, int height) {
    QQmlComponent component(&engine);
    component.setData("import QtQuick\nimport QtQuick.Controls.Material\n"
                      "Item { Material.theme: theme.light ? Material.Light : Material.Dark; "
                      "Material.accent: theme.accent }",
                      QUrl());
    auto *host = qobject_cast<QQuickItem *>(component.create(engine.rootContext()));
    if (!host)
        return nullptr;
    host->setParent(parent);
    host->setParentItem(parent);
    host->setSize(QSizeF(width, height));
    return host;
}

QQuickItem *findItem(QQuickItem *root, const QString &name) {
    if (!root)
        return nullptr;
    if (root->objectName() == name)
        return root;
    for (QQuickItem *child : root->childItems()) {
        if (QQuickItem *found = findItem(child, name))
            return found;
    }
    return nullptr;
}

QString textOf(QQuickItem *item) {
    return item ? item->property("text").toString() : QString();
}

QString toolTipText(QObject *item) {
    if (!item)
        return {};
    QQmlExpression expr(qmlContext(item), item, QStringLiteral("ToolTip.text"));
    const QVariant value = expr.evaluate();
    return value.toString();
}

QString accessibleText(QQuickItem *item, QAccessible::Text kind) {
    if (!item)
        return {};
    QAccessibleInterface *iface = QAccessible::queryAccessibleInterface(item);
    return iface ? iface->text(kind) : QString();
}

QAccessible::Role accessibleRole(QQuickItem *item) {
    QAccessibleInterface *iface = item ? QAccessible::queryAccessibleInterface(item) : nullptr;
    return iface ? iface->role() : QAccessible::NoRole;
}

QString focusName(QQuickItem *item) {
    while (item) {
        if (!item->objectName().isEmpty())
            return item->objectName();
        item = item->parentItem();
    }
    return {};
}

QString plainRich(const QString &text) {
    QString plain = text;
    plain.remove(QRegularExpression(QStringLiteral("<[^>]+>")));
    plain.replace(QStringLiteral("&amp;"), QStringLiteral("&"));
    plain.replace(QStringLiteral("&lt;"), QStringLiteral("<"));
    plain.replace(QStringLiteral("&gt;"), QStringLiteral(">"));
    plain.replace(QStringLiteral("&quot;"), QStringLiteral("\""));
    return plain;
}

QImage grabItem(QQuickWindow &window, QQuickItem *item) {
    if (!item)
        return {};
    const QImage frame = window.grabWindow();
    if (frame.isNull())
        return {};
    const qreal dpr = frame.devicePixelRatio();
    const QPointF origin = item->mapToScene(QPointF(0, 0));
    return frame.copy(qRound(origin.x() * dpr), qRound(origin.y() * dpr), qRound(item->width() * dpr),
                      qRound(item->height() * dpr));
}

bool inkAt(const QImage &image, int x, int y, const QColor &background) {
    if (image.isNull() || x < 0 || y < 0 || x >= image.width() || y >= image.height())
        return false;
    const QColor pixel = image.pixelColor(x, y);
    return qAbs(pixel.red() - background.red()) + qAbs(pixel.green() - background.green())
               + qAbs(pixel.blue() - background.blue())
           > 48;
}

bool shortcutListsTab(QObject *root) {
    const auto kids = root->findChildren<QObject *>();
    for (QObject *kid : kids) {
        const QVariant sequences = kid->property("sequences");
        if (!sequences.isValid())
            continue;
        const auto listed = sequences.toList();
        const QList<QVariant> values = listed.isEmpty() ? QList<QVariant>{sequences} : listed;
        for (const QVariant &value : values) {
            if (value.toString().contains(QStringLiteral("Tab"), Qt::CaseInsensitive))
                return true;
        }
    }
    return false;
}

QVariant callKey(QObject *item, int key, int modifiers) {
    QVariant result;
    const bool invoked = QMetaObject::invokeMethod(item, "handleKey", Q_RETURN_ARG(QVariant, result),
                                                   Q_ARG(QVariant, key), Q_ARG(QVariant, modifiers));
    if (!invoked)
        return QVariant();
    return result;
}

QVariantMap finishedRow(const QString &id, const QString &preview, const QString &copyText = QString()) {
    return {{QStringLiteral("kind"), QStringLiteral("finished")},
            {QStringLiteral("id"), id},
            {QStringLiteral("appLabel"), QStringLiteral("Slack")},
            {QStringLiteral("preview"), preview},
            {QStringLiteral("timeLabel"), QStringLiteral("9:05\u202fAM")},
            {QStringLiteral("timeTip"), QString()},
            {QStringLiteral("copyText"), copyText},
            {QStringLiteral("captureId"), QStringLiteral("cap-") + id},
            {QStringLiteral("retried"), false}};
}

QVariantMap unfinishedRow(const QString &id) {
    return {{QStringLiteral("kind"), QStringLiteral("unfinished")},
            {QStringLiteral("id"), id},
            {QStringLiteral("appLabel"), QStringLiteral("Chrome")},
            {QStringLiteral("title"), QStringLiteral("We couldn\u2019t finish this take.")},
            {QStringLiteral("line"), QStringLiteral("Your recording is safe on this PC. Retry to get the words.")},
            {QStringLiteral("timeLabel"), QStringLiteral("Yesterday")},
            {QStringLiteral("savedText"), QStringLiteral("saved words")},
            {QStringLiteral("captureId"), QStringLiteral("cap-") + id},
            {QStringLiteral("showRetry"), true},
            {QStringLiteral("showClear"), true}};
}

class UiHarness {
public:
    QTemporaryDir dir;
    Theme theme;
    QQmlEngine engine;
    QQuickWindow window;

    explicit UiHarness(const QString &appearance = QStringLiteral("dark"))
        : theme(dir.path()) {
        theme.setAppearance(appearance);
        engine.rootContext()->setContextProperty(QStringLiteral("theme"), &theme);
        window.setColor(theme.background());
    }

    QQuickItem *host(int width, int height) {
        window.resize(width, height);
        auto *item = createThemedHost(engine, window.contentItem(), width, height);
        window.show();
        return item;
    }
};

} // namespace

class RecordRecentUiTests : public QObject {
    Q_OBJECT

private slots:
    void initTestCase() { QQuickStyle::setStyle(QStringLiteral("Material")); }

    void limitCalloutStrings() {
        RecordUsage hidden;
        QVERIFY(recordLimitText(hidden).isNull());
        hidden.reason = QStringLiteral("weekly_word_limit_exceeded");
        QVERIFY(recordLimitText(hidden).isNull());

        RecordUsage open;
        open.loaded = true;
        open.allowed = true;
        QVERIFY(recordLimitText(open).isNull());
        open.hasWeeklyRemaining = true;
        open.weeklyRemaining = 12;
        open.hasWordsRemaining = true;
        open.wordsRemaining = 4;
        QVERIFY(recordLimitText(open).isNull());

        RecordUsage weekly = open;
        weekly.reason = QStringLiteral("weekly_word_limit_exceeded");
        weekly.allowed = false;
        QCOMPARE(recordLimitText(weekly), kWeek);
        RecordUsage month = weekly;
        month.reason = QStringLiteral("monthly_word_limit_exceeded");
        QCOMPARE(recordLimitText(month), kMonth);
        RecordUsage audio = weekly;
        audio.reason = QStringLiteral("monthly_audio_limit_exceeded");
        audio.hasWeeklyRemaining = true;
        audio.weeklyRemaining = 0;
        QCOMPARE(recordLimitText(audio), kAudio);
        RecordUsage org = weekly;
        org.reason = QStringLiteral("org_disabled");
        QCOMPARE(recordLimitText(org), kOrg);

        RecordUsage fallback;
        fallback.loaded = true;
        fallback.allowed = false;
        QCOMPARE(recordLimitText(fallback), kFallback);

        RecordUsage weekLeft = open;
        weekLeft.reason.clear();
        weekLeft.weeklyRemaining = 0;
        QCOMPARE(recordLimitText(weekLeft), kWeek);
        RecordUsage monthLeft = open;
        monthLeft.reason.clear();
        monthLeft.weeklyRemaining = 3;
        monthLeft.wordsRemaining = 0;
        QCOMPARE(recordLimitText(monthLeft), kMonth);
        RecordUsage negative = open;
        negative.reason.clear();
        negative.weeklyRemaining = -1;
        QCOMPARE(recordLimitText(negative), kWeek);
    }

    void offlineHintAndRetryCopy() {
        QCOMPARE(recordOfflineHint(), kOffline);
        QCOMPARE(kRecordCopiedAckMs, 1400);

        RecordFailedTakeCopy take;
        RecordRetryRow automatic = recordRetryRow(take, RecordRetryStage::RetryingAutomatically, true, true);
        QCOMPARE(automatic.title, QStringLiteral("Kivi is trying this take again"));
        QCOMPARE(automatic.line, QStringLiteral("Retrying once on its own. Sending your recording\u2026"));
        RecordRetryRow waiting = recordRetryRow(take, RecordRetryStage::Waiting, false, false);
        QCOMPARE(waiting.title, QStringLiteral("Waiting to retry this take"));
        QCOMPARE(waiting.line, QStringLiteral("It starts when the take being retried now finishes."));
        RecordRetryRow retrying = recordRetryRow(take, RecordRetryStage::Retrying, true, false);
        QCOMPARE(retrying.title, QStringLiteral("Retrying this take"));
        QCOMPARE(retrying.line, QStringLiteral("Sending your recording\u2026"));

        RecordRetryRow still = recordRetryRow(take, RecordRetryStage::None, true, false);
        QCOMPARE(still.title, QStringLiteral("Still couldn\u2019t finish this take."));
        QCOMPARE(still.line, QStringLiteral("Try again in a moment."));
        RecordRetryRow offline = recordRetryRow(take, RecordRetryStage::None, true, true);
        QCOMPARE(offline.title, QStringLiteral("Still couldn\u2019t finish. You\u2019re offline."));
        QCOMPARE(offline.line, QStringLiteral("Retry when you\u2019re back online."));

        take.canRetry = true;
        RecordRetryRow offered = recordRetryRow(take, RecordRetryStage::None, false, false);
        QCOMPARE(offered.title, QStringLiteral("We couldn\u2019t finish this take."));
        QCOMPARE(offered.line, QStringLiteral("Your recording is safe on this PC. Retry to get the words."));

        take.formattedText = QStringLiteral("  hello\n\nworld\t ");
        RecordRetryRow saved = recordRetryRow(take, RecordRetryStage::None, false, false);
        QCOMPARE(saved.title, QStringLiteral("We couldn\u2019t finish this take."));
        QCOMPARE(saved.line, QStringLiteral("hello world"));

        take = {};
        take.partialRecording = true;
        take.audioDescription = QStringLiteral("partial recording \u00b7 kivi closed before it finished");
        RecordRetryRow partial = recordRetryRow(take, RecordRetryStage::None, false, false);
        QCOMPARE(partial.title, QStringLiteral("Nothing was recorded in this take."));
        QCOMPARE(partial.line, take.audioDescription);

        take.partialRecording = false;
        take.incompleteAudio = true;
        take.audioDescription = QStringLiteral("incomplete recording \u00b7 some audio is missing");
        QCOMPARE(recordRetryRow(take, RecordRetryStage::None, false, false).line, take.audioDescription);

        take = {};
        RecordRetryRow nothing = recordRetryRow(take, RecordRetryStage::None, false, false);
        QCOMPARE(nothing.title, QStringLiteral("Nothing was recorded in this take."));
        QCOMPARE(nothing.line, QStringLiteral("There\u2019s nothing to try again with."));

        QVERIFY(recordRetryChip(RecordRetryStage::None).isNull());
        QCOMPARE(recordRetryChip(RecordRetryStage::Waiting), QStringLiteral("Waiting"));
        QCOMPARE(recordRetryChip(RecordRetryStage::Retrying), QStringLiteral("Retrying"));
        QCOMPARE(recordRetryChip(RecordRetryStage::RetryingAutomatically), QStringLiteral("Retrying"));
    }

    void summaryMoreAndRetryAllCopy() {
        QCOMPARE(recordRetrySummaryTitle(1), QStringLiteral("1 take to retry"));
        QCOMPARE(recordRetrySummaryTitle(2), QStringLiteral("2 takes to retry"));
        QCOMPARE(recordRetrySummaryTitle(100000), QStringLiteral("1,00,000 takes to retry"));
        QCOMPARE(recordRetrySummaryLine(false), QStringLiteral("Kivi kept what you said."));
        QCOMPARE(recordRetrySummaryLine(true), QStringLiteral("Retry when you\u2019re back online."));
        QCOMPARE(recordRetryToggleTitle(false, 1), QStringLiteral("View"));
        QCOMPARE(recordRetryToggleTitle(false, 2), QStringLiteral("View all"));
        QCOMPARE(recordRetryToggleTitle(true, 1), QStringLiteral("Hide"));
        QCOMPARE(recordRetryMoreTitle(21), QStringLiteral("21 more in History"));
        QCOMPARE(recordRetryMoreTitle(1000), QStringLiteral("1,000 more in History"));
        QCOMPARE(recordRetryMoreTitle(100000), QStringLiteral("1,00,000 more in History"));

        QCOMPARE(recordRetryAllProgress(0, 3), QStringLiteral("Retrying 1 of 3"));
        QCOMPARE(recordRetryAllProgress(2, 3), QStringLiteral("Retrying 3 of 3"));
        QCOMPARE(recordRetryAllProgress(5, 3), QStringLiteral("Retrying 3 of 3"));
        QCOMPARE(recordRetryAllTooltip(1), QStringLiteral("1 take to retry"));
        QCOMPARE(recordRetryAllTooltip(4), QStringLiteral("4 takes to retry"));
        QCOMPARE(recordRetryAllSummary(1, 0), QStringLiteral("It\u2019s back in Recent."));
        QCOMPARE(recordRetryAllSummary(2, 0), QStringLiteral("All 2 are back in Recent."));
        QCOMPARE(recordRetryAllSummary(1, 1), QStringLiteral("1 take is back in Recent. 1 still couldn\u2019t finish."));
        QCOMPARE(recordRetryAllSummary(3, 2), QStringLiteral("3 takes are back in Recent. 2 still couldn\u2019t finish."));

        QVERIFY(recordHistoryStatus(RecordRetryStage::None).isNull());
        QCOMPARE(recordHistoryStatus(RecordRetryStage::Waiting),
                 QStringLiteral("Waiting to retry. It starts when the take being retried now finishes."));
        QCOMPARE(recordHistoryStatus(RecordRetryStage::Retrying),
                 QStringLiteral("Retrying \u00b7 sending your recording\u2026"));
        QCOMPARE(recordHistoryStatus(RecordRetryStage::RetryingAutomatically),
                 QStringLiteral("Kivi is trying this again on its own \u00b7 sending your recording\u2026"));
        QCOMPARE(recordHistoryLine(true, false), QStringLiteral("Kivi couldn\u2019t finish this take."));
        QCOMPARE(recordHistoryLine(false, false),
                 QStringLiteral("Kivi couldn\u2019t finish this take, and no audio was kept to try again."));
        QCOMPARE(recordHistoryLine(true, true),
                 QStringLiteral("Still couldn\u2019t finish. Check your internet, then try again."));
    }

    void timeFormatAndPreview() {
        const QTimeZone local = QTimeZone::LocalTime;
        const QDateTime morning(QDate(2026, 12, 25), QTime(9, 5), local);
        const QDateTime midnight(QDate(2026, 12, 25), QTime(0, 0), local);
        const QDateTime noon(QDate(2026, 12, 25), QTime(12, 0), local);
        const QDateTime evening(QDate(2026, 12, 25), QTime(23, 7), local);
        QCOMPARE(recordTime(morning), QStringLiteral("9:05\u202fAM"));
        QCOMPARE(recordTime(midnight), QStringLiteral("12:00\u202fAM"));
        QCOMPARE(recordTime(noon), QStringLiteral("12:00\u202fPM"));
        QCOMPARE(recordTime(evening), QStringLiteral("11:07\u202fPM"));
        QVERIFY(recordTime(morning).contains(QChar(0x202f)));
        QVERIFY(!recordTime(morning).contains(QLatin1Char(' ')));

        const QDate today(2026, 12, 25);
        QCOMPARE(recordDayTitle(today, today), QStringLiteral("Today"));
        QCOMPARE(recordDayTitle(today.addDays(-1), today), QStringLiteral("Yesterday"));
        QCOMPARE(recordDayTitle(today.addDays(-2), today), QStringLiteral("Wednesday"));
        QCOMPARE(recordDayTitle(today.addDays(-6), today), QStringLiteral("Saturday"));
        QCOMPARE(recordDayTitle(today.addDays(-7), today), QStringLiteral("18 December"));
        QCOMPARE(recordDayTitle(QDate(2025, 12, 25), today), QStringLiteral("25 December 2025"));
        QCOMPARE(recordRowTime(morning, morning), QStringLiteral("9:05\u202fAM"));
        const QDateTime yesterday = morning.addDays(-1);
        QCOMPARE(recordRowTime(yesterday, morning), QStringLiteral("Yesterday"));
        const QDateTime tomorrow = morning.addDays(1);
        QCOMPARE(recordRowTime(tomorrow, morning), QStringLiteral("26 Dec"));
        QVERIFY(recordRowTimeTip(morning, morning).isNull());
        QCOMPARE(recordRowTimeTip(yesterday, morning), QStringLiteral("Yesterday, 9:05\u202fAM"));

        QCOMPARE(recordNumber(0), QStringLiteral("0"));
        QCOMPARE(recordNumber(999), QStringLiteral("999"));
        QCOMPARE(recordNumber(1000), QStringLiteral("1,000"));
        QCOMPARE(recordNumber(10000), QStringLiteral("10,000"));
        QCOMPARE(recordNumber(100000), QStringLiteral("1,00,000"));
        QCOMPARE(recordNumber(1234567), QStringLiteral("12,34,567"));
        QCOMPARE(recordNumber(-1000), QStringLiteral("-1,000"));
        QCOMPARE(recordPlural(1, QStringLiteral("take"), QStringLiteral("takes")), QStringLiteral("1 take"));
        QCOMPARE(recordPlural(0, QStringLiteral("take"), QStringLiteral("takes")), QStringLiteral("0 takes"));

        QCOMPARE(recordPreview(QString()), QString());
        QCOMPARE(recordPreview(QStringLiteral("  a\t\nb  ")), QStringLiteral("a b"));
        QCOMPARE(recordPreview(QStringLiteral("a\u2028b\u2029c")), QStringLiteral("a b c"));
        QVERIFY(recordCopyText(QStringLiteral("   ")).isNull());
        QCOMPARE(recordCopyText(QStringLiteral("  hello  ")), QStringLiteral("  hello  "));
        QVERIFY(recordSavedText(QString(), QString()).isNull());
        QCOMPARE(recordSavedText(QStringLiteral("   "), QStringLiteral("raw")), QStringLiteral("raw"));
        QCOMPARE(recordSavedText(QStringLiteral("formatted"), QStringLiteral("raw")), QStringLiteral("formatted"));

        QLocale::setDefault(QLocale(QLocale::Danish, QLocale::Denmark));
        QCOMPARE(recordTime(morning), QStringLiteral("9:05\u202fAM"));
        QCOMPARE(recordDayTitle(today.addDays(-7), today), QStringLiteral("18 December"));
        QLocale::setDefault(QLocale(QLocale::English, QLocale::UnitedStates));
    }

    void headerOfflineAndLimitCallout() {
        UiHarness ui;
        QQuickItem *host = ui.host(720, 160);
        QVERIFY(host);
        QQuickItem *header = createItem(ui.engine, QStringLiteral("qrc:/record/RecordHomeHeader.qml"), {}, QSize(640, 48));
        QVERIFY(header);
        header->setParentItem(host);
        QTest::qWait(40);
        auto *title = findItem(header, QStringLiteral("recordHomeTitle"));
        QVERIFY(title);
        QCOMPARE(textOf(title), QStringLiteral("Home"));
        QCOMPARE(accessibleText(title, QAccessible::Name), QStringLiteral("Home"));
        QVERIFY(!findItem(header, QStringLiteral("recordHelp")));
        auto *offline = findItem(header, QStringLiteral("Record.Offline"));
        QVERIFY(offline);
        QVERIFY(!offline->isVisible());
        header->setProperty("offline", true);
        QTest::qWait(20);
        QVERIFY(offline->isVisible());
        QCOMPARE(offline->property("hint").toString(), recordOfflineHint());
        QCOMPARE(accessibleText(offline, QAccessible::Name), QStringLiteral("Offline"));
        QCOMPARE(textOf(findItem(offline, QStringLiteral("recordOfflineText"))), QStringLiteral("Offline"));

        QQuickItem *callout = createItem(ui.engine, QStringLiteral("qrc:/record/RecordLimitCallout.qml"), {}, QSize(640, 48));
        QVERIFY(callout);
        callout->setParentItem(host);
        QVERIFY(!callout->isVisible());
        callout->setProperty("message", kFallback);
        QTest::qWait(20);
        QVERIFY(callout->isVisible());
        QCOMPARE(callout->objectName(), QStringLiteral("Record.LimitCallout"));
        QCOMPARE(textOf(findItem(callout, QStringLiteral("recordLimitText"))), kFallback);
        QCOMPARE(accessibleText(callout, QAccessible::Name), kFallback);
        QVERIFY(findItem(callout, QStringLiteral("recordLimitIcon")));
        callout->setParentItem(nullptr);
        header->setParentItem(nullptr);
        delete callout;
        delete header;
    }

    void recentSectionShowsRowsAndActions() {
        UiHarness ui;
        QQuickItem *host = ui.host(800, 520);
        QVERIFY(host);
        QVariantMap retried = finishedRow(QStringLiteral("done"), QStringLiteral("Hello from Slack"), QStringLiteral("Hello from Slack"));
        retried.insert(QStringLiteral("retried"), true);
        retried.insert(QStringLiteral("timeTip"), QStringLiteral("Yesterday, 9:05\u202fAM"));
        QVariantMap empty = finishedRow(QStringLiteral("empty"), QString());
        QVariantMap failed = unfinishedRow(QStringLiteral("fail"));
        QVariantList rows{retried, empty, failed};
        QQuickItem *section = createItem(ui.engine, QStringLiteral("qrc:/record/RecordRecentSection.qml"),
                                         {{QStringLiteral("rows"), rows},
                                          {QStringLiteral("retryable"), true},
                                          {QStringLiteral("retryAllCount"), 2},
                                          {QStringLiteral("moreCount"), 21}},
                                         QSize(760, 420));
        QVERIFY(section);
        section->setParentItem(host);
        QTest::qWait(60);
        section->setHeight(std::max(420.0, section->implicitHeight()));
        QCOMPARE(section->objectName(), QStringLiteral("Record.Recent"));
        QCOMPARE(textOf(findItem(section, QStringLiteral("recordRecentHeading"))), QStringLiteral("Recent"));
        QCOMPARE(section->property("copiedAckMs").toInt(), 1400);

        auto *retryAll = findItem(section, QStringLiteral("Record.RetryAll"));
        QVERIFY(retryAll && retryAll->isVisible());
        QCOMPARE(textOf(retryAll), QStringLiteral("Retry all"));
        QCOMPARE(retryAll->property("Accessible.description").toString(), QString());
        QCOMPARE(accessibleText(retryAll, QAccessible::Description), QStringLiteral("2 takes to retry"));
        auto *allTakes = findItem(section, QStringLiteral("Record.AllTakes"));
        QVERIFY(allTakes && allTakes->isVisible());
        QCOMPARE(textOf(allTakes), QStringLiteral("All takes"));
        auto *busy = findItem(section, QStringLiteral("Record.RetryAllBusy"));
        QVERIFY(busy && !busy->isVisible());

        auto *done = findItem(section, QStringLiteral("Record.Row.done"));
        QVERIFY(done);
        QCOMPARE(textOf(findItem(done, QStringLiteral("recordFinishedPreview"))), QStringLiteral("Hello from Slack"));
        auto *badge = findItem(done, QStringLiteral("recordFinishedRetried"));
        QVERIFY(badge && badge->isVisible());
        QCOMPARE(accessibleText(badge, QAccessible::Name), QStringLiteral("Retried"));
        QVERIFY(accessibleText(done, QAccessible::Name).contains(QStringLiteral("Slack")));
        QVERIFY(accessibleText(done, QAccessible::Name).contains(QStringLiteral("retried")));
        QVERIFY(accessibleText(done, QAccessible::Name).contains(QStringLiteral("Hello from Slack")));
        auto *copy = findItem(done, QStringLiteral("Record.Copy.done"));
        QVERIFY(copy && copy->isVisible());
        QCOMPARE(accessibleText(copy, QAccessible::Name), QStringLiteral("Copy take"));

        auto *blank = findItem(section, QStringLiteral("Record.Row.empty"));
        QVERIFY(blank);
        auto *blankPreview = findItem(blank, QStringLiteral("recordFinishedPreview"));
        QCOMPARE(textOf(blankPreview), kEmptyPreview);
        QVERIFY(blankPreview->property("font").value<QFont>().italic());
        QVERIFY(!findItem(blank, QStringLiteral("Record.Copy.empty")));
        QVERIFY(!accessibleText(blank, QAccessible::Name).contains(kEmptyPreview));

        auto *fail = findItem(section, QStringLiteral("Record.Row.fail"));
        QVERIFY(fail);
        QCOMPARE(textOf(findItem(fail, QStringLiteral("recordUnfinishedTitle"))),
                 QStringLiteral("We couldn\u2019t finish this take."));
        QVERIFY(findItem(fail, QStringLiteral("recordUnfinishedBadge"))->isVisible());
        auto *retry = findItem(fail, QStringLiteral("Record.Retry.fail"));
        auto *clear = findItem(fail, QStringLiteral("Record.Clear.fail"));
        QVERIFY(retry && retry->isVisible());
        QVERIFY(clear && clear->isVisible());
        QCOMPARE(accessibleText(retry, QAccessible::Name), QStringLiteral("Retry this take"));
        QCOMPARE(accessibleText(clear, QAccessible::Name), QStringLiteral("Clear this take"));

        auto *more = findItem(section, QStringLiteral("Record.RetryMoreInHistory"));
        QVERIFY(more && more->isVisible());
        QCOMPARE(textOf(more), QStringLiteral("21 more in History"));

        QSignalSpy retryAllSpy(section, SIGNAL(retryAllRequested()));
        QTest::mouseClick(&ui.window, Qt::LeftButton, Qt::NoModifier,
                          retryAll->mapToScene(QPointF(retryAll->width() / 2, retryAll->height() / 2)).toPoint());
        QCOMPARE(retryAllSpy.count(), 1);
        QSignalSpy allSpy(section, SIGNAL(allTakesRequested()));
        QTest::mouseClick(&ui.window, Qt::LeftButton, Qt::NoModifier,
                          allTakes->mapToScene(QPointF(allTakes->width() / 2, allTakes->height() / 2)).toPoint());
        QCOMPARE(allSpy.count(), 1);
        QSignalSpy copySpy(section, SIGNAL(copyRequested(QString,QString)));
        QTest::mouseClick(&ui.window, Qt::LeftButton, Qt::NoModifier,
                          copy->mapToScene(QPointF(copy->width() / 2, copy->height() / 2)).toPoint());
        QCOMPARE(copySpy.count(), 1);
        QCOMPARE(copySpy.at(0).at(0).toString(), QStringLiteral("done"));
        QCOMPARE(copySpy.at(0).at(1).toString(), QStringLiteral("Hello from Slack"));
        QSignalSpy retrySpy(section, SIGNAL(retryRequested(QString)));
        QTest::mouseClick(&ui.window, Qt::LeftButton, Qt::NoModifier,
                          retry->mapToScene(QPointF(retry->width() / 2, retry->height() / 2)).toPoint());
        QCOMPARE(retrySpy.count(), 1);
        QCOMPARE(retrySpy.at(0).at(0).toString(), QStringLiteral("fail"));
        QSignalSpy clearSpy(section, SIGNAL(clearRequested(QString)));
        QTest::mouseClick(&ui.window, Qt::LeftButton, Qt::NoModifier,
                          clear->mapToScene(QPointF(clear->width() / 2, clear->height() / 2)).toPoint());
        QCOMPARE(clearSpy.count(), 1);
        QSignalSpy moreSpy(section, SIGNAL(moreInHistoryRequested()));
        QTest::mouseClick(&ui.window, Qt::LeftButton, Qt::NoModifier,
                          more->mapToScene(QPointF(more->width() / 2, more->height() / 2)).toPoint());
        QCOMPARE(moreSpy.count(), 1);

        section->setProperty("retryAllRunning", true);
        section->setProperty("retryAllBusyText", QStringLiteral("Retrying 1 of 2"));
        QTest::qWait(30);
        QVERIFY(!retryAll->isVisible());
        QVERIFY(busy->isVisible());
        QCOMPARE(textOf(findItem(section, QStringLiteral("recordRetryAllBusyText"))), QStringLiteral("Retrying 1 of 2"));
        QVERIFY(!retry->isVisible());
        QVERIFY(clear->isVisible());
        section->setProperty("retryAllBusyText", QString());
        section->setProperty("retryAllRunning", true);
        QTest::qWait(20);
        QCOMPARE(textOf(findItem(section, QStringLiteral("recordRetryAllBusyText"))), QStringLiteral("Retrying"));

        failed.insert(QStringLiteral("chip"), QStringLiteral("Waiting"));
        failed.insert(QStringLiteral("busy"), true);
        rows = {retried, failed};
        section->setProperty("rows", rows);
        section->setProperty("retryAllRunning", false);
        QTest::qWait(40);
        fail = findItem(section, QStringLiteral("Record.Row.fail"));
        QVERIFY(fail);
        QCOMPARE(textOf(findItem(fail, QStringLiteral("recordUnfinishedChip"))), QStringLiteral("Waiting"));
        QVERIFY(!findItem(fail, QStringLiteral("Record.Retry.fail"))->isVisible());
        QVERIFY(!findItem(fail, QStringLiteral("Record.Clear.fail"))->isVisible());

        section->setProperty("copiedId", QStringLiteral("fail"));
        QTest::qWait(20);
        QCOMPARE(textOf(findItem(fail, QStringLiteral("recordUnfinishedTime"))), QStringLiteral("Copied"));
        section->setProperty("copiedId", QStringLiteral("done"));
        QTest::qWait(20);
        QCOMPARE(textOf(findItem(findItem(section, QStringLiteral("Record.Row.done")), QStringLiteral("recordFinishedTime"))),
                 QStringLiteral("9:05\u202fAM"));

        section->setParentItem(nullptr);
        delete section;
    }

    void clicksMenusAndCopyAck() {
        UiHarness ui;
        QQuickItem *host = ui.host(800, 280);
        QVERIFY(host);
        QQuickItem *row = createItem(ui.engine, QStringLiteral("qrc:/record/RecordFinishedRow.qml"),
                                     {{QStringLiteral("rowId"), QStringLiteral("t1")},
                                      {QStringLiteral("appLabel"), QStringLiteral("Slack")},
                                      {QStringLiteral("preview"), QStringLiteral("Words")},
                                      {QStringLiteral("copyText"), QStringLiteral("Words")},
                                      {QStringLiteral("captureId"), QStringLiteral("cap-1")},
                                      {QStringLiteral("timeLabel"), QStringLiteral("9:05\u202fAM")}},
                                     QSize(720, 64));
        QVERIFY(row);
        row->setParentItem(host);
        QTest::qWait(30);
        QSignalSpy selected(row, SIGNAL(clicked(QString)));
        QSignalSpy opened(row, SIGNAL(openInHistoryRequested(QString,QString)));
        QTest::mouseClick(&ui.window, Qt::LeftButton, Qt::NoModifier, row->mapToScene(QPointF(160, 24)).toPoint());
        QCOMPARE(selected.count(), 0);
        QTest::qWait(450);
        QCOMPARE(selected.count(), 1);
        QCOMPARE(selected.at(0).at(0).toString(), QStringLiteral("t1"));
        QTest::mouseDClick(&ui.window, Qt::LeftButton, Qt::NoModifier, row->mapToScene(QPointF(160, 24)).toPoint());
        QCOMPARE(opened.count(), 1);
        QCOMPARE(opened.at(0).at(0).toString(), QStringLiteral("t1"));
        QCOMPARE(opened.at(0).at(1).toString(), QStringLiteral("cap-1"));
        QTest::qWait(450);
        QCOMPARE(selected.count(), 1);

        QObject *copyItem = row->findChild<QObject *>(QStringLiteral("CopyMenuItem"));
        QVERIFY(copyItem);
        QSignalSpy copied(row, SIGNAL(copyRequested(QString,QString)));
        QVERIFY(QMetaObject::invokeMethod(copyItem, "triggered"));
        QCOMPARE(copied.count(), 1);
        QObject *openItem = row->findChild<QObject *>(QStringLiteral("OpenInHistoryMenuItem"));
        QVERIFY(openItem);
        QVERIFY(QMetaObject::invokeMethod(openItem, "triggered"));
        QCOMPARE(opened.count(), 2);

        QQuickItem *failed = createItem(ui.engine, QStringLiteral("qrc:/record/RecordUnfinishedRow.qml"),
                                        {{QStringLiteral("rowId"), QStringLiteral("f1")},
                                         {QStringLiteral("title"), QStringLiteral("We couldn\u2019t finish this take.")},
                                         {QStringLiteral("line"), QStringLiteral("saved words")},
                                         {QStringLiteral("savedText"), QStringLiteral("saved words")},
                                         {QStringLiteral("timeLabel"), QStringLiteral("Yesterday")},
                                         {QStringLiteral("captureId"), QStringLiteral("cap-f")}},
                                        QSize(720, 72));
        QVERIFY(failed);
        failed->setParentItem(host);
        failed->setY(80);
        QTest::qWait(20);
        QSignalSpy failCopy(failed, SIGNAL(copyRequested(QString,QString)));
        QTest::mouseClick(&ui.window, Qt::LeftButton, Qt::NoModifier, failed->mapToScene(QPointF(160, 24)).toPoint());
        QTest::qWait(450);
        QCOMPARE(failCopy.count(), 1);
        QCOMPARE(failCopy.at(0).at(1).toString(), QStringLiteral("saved words"));
        QObject *savedItem = failed->findChild<QObject *>(QStringLiteral("CopyWhatWasSavedMenuItem"));
        QVERIFY(savedItem);
        QCOMPARE(savedItem->property("text").toString(), QStringLiteral("Copy what was saved"));

        QQuickItem *section = createItem(ui.engine, QStringLiteral("qrc:/record/RecordRecentSection.qml"),
                                         {{QStringLiteral("rows"), QVariantList{finishedRow(QStringLiteral("t1"), QStringLiteral("Words"), QStringLiteral("Words"))}},
                                          {QStringLiteral("copiedAckMs"), 80}},
                                         QSize(720, 80));
        QVERIFY(section);
        QCOMPARE(section->property("copiedAckMs").toInt(), 80);
        section->setProperty("copiedAckMs", 1400);
        QCOMPARE(section->property("copiedAckMs").toInt(), 1400);
        section->setProperty("copiedAckMs", 80);
        section->setParentItem(host);
        QSignalSpy expired(section, SIGNAL(copiedAckExpired()));
        section->setProperty("copiedId", QStringLiteral("t1"));
        QTest::qWait(40);
        QCOMPARE(section->property("copiedId").toString(), QStringLiteral("t1"));
        QTest::qWait(80);
        QCOMPARE(section->property("copiedId").toString(), QString());
        QCOMPARE(expired.count(), 1);

        section->setProperty("copiedAckMs", 100);
        QVERIFY(QMetaObject::invokeMethod(section, "markCopied", Q_ARG(QVariant, QStringLiteral("a"))));
        QTest::qWait(40);
        QVERIFY(QMetaObject::invokeMethod(section, "markCopied", Q_ARG(QVariant, QStringLiteral("b"))));
        QTest::qWait(70);
        QCOMPARE(section->property("copiedId").toString(), QStringLiteral("b"));
        QTest::qWait(80);
        QCOMPARE(section->property("copiedId").toString(), QString());

        row->setParentItem(nullptr);
        failed->setParentItem(nullptr);
        section->setParentItem(nullptr);
        delete row;
        delete failed;
        delete section;
    }

    void keysRespectTheTextGuard() {
        UiHarness ui;
        QQuickItem *host = ui.host(800, 360);
        QVERIFY(host);
        QVariantList rows{finishedRow(QStringLiteral("a"), QStringLiteral("One"), QStringLiteral("One")),
                          finishedRow(QStringLiteral("b"), QStringLiteral("Two"), QStringLiteral("Two")),
                          unfinishedRow(QStringLiteral("c"))};
        QQuickItem *section = createItem(ui.engine, QStringLiteral("qrc:/record/RecordRecentSection.qml"),
                                         {{QStringLiteral("rows"), rows}}, QSize(760, 280));
        QVERIFY(section);
        section->setParentItem(host);
        QTest::qWait(40);

        QSignalSpy moved(section, SIGNAL(selectionMoved(QString)));
        QCOMPARE(callKey(section, Qt::Key_Down, Qt::NoModifier).toBool(), true);
        QCOMPARE(section->property("selectedId").toString(), QStringLiteral("a"));
        QCOMPARE(callKey(section, Qt::Key_Down, Qt::NoModifier).toBool(), true);
        QCOMPARE(section->property("selectedId").toString(), QStringLiteral("b"));
        QCOMPARE(callKey(section, Qt::Key_Down, Qt::NoModifier).toBool(), true);
        QCOMPARE(section->property("selectedId").toString(), QStringLiteral("c"));
        QCOMPARE(callKey(section, Qt::Key_Down, Qt::NoModifier).toBool(), true);
        QCOMPARE(section->property("selectedId").toString(), QStringLiteral("c"));
        QCOMPARE(callKey(section, Qt::Key_Up, Qt::NoModifier).toBool(), true);
        QCOMPARE(section->property("selectedId").toString(), QStringLiteral("b"));
        section->setProperty("selectedId", QString());
        QCOMPARE(callKey(section, Qt::Key_Up, Qt::NoModifier).toBool(), true);
        QCOMPARE(section->property("selectedId").toString(), QStringLiteral("a"));
        const QString stayed = section->property("selectedId").toString();
        QCOMPARE(callKey(section, Qt::Key_Down, Qt::ControlModifier).toBool(), false);
        QCOMPARE(callKey(section, Qt::Key_Up, Qt::ControlModifier).toBool(), false);
        QCOMPARE(section->property("selectedId").toString(), stayed);

        QSignalSpy copied(section, SIGNAL(copySelectedRequested(QString,QString)));
        QCOMPARE(callKey(section, Qt::Key_Return, Qt::NoModifier).toBool(), true);
        QCOMPARE(copied.count(), 1);
        QCOMPARE(copied.at(0).at(1).toString(), QStringLiteral("One"));
        QCOMPARE(callKey(section, Qt::Key_Return, Qt::ShiftModifier).toBool(), false);
        QCOMPARE(callKey(section, Qt::Key_C, Qt::ControlModifier).toBool(), true);
        QCOMPARE(copied.count(), 2);
        QCOMPARE(callKey(section, Qt::Key_C, Qt::NoModifier).toBool(), false);

        QSignalSpy opened(section, SIGNAL(openSelectedRequested(QString,QString)));
        QCOMPARE(callKey(section, Qt::Key_Space, Qt::NoModifier).toBool(), true);
        QCOMPARE(opened.count(), 1);
        QCOMPARE(opened.at(0).at(1).toString(), QStringLiteral("cap-a"));
        QCOMPARE(callKey(section, Qt::Key_Space, Qt::ControlModifier).toBool(), false);

        QSignalSpy escaped(section, SIGNAL(escapePressed()));
        QCOMPARE(callKey(section, Qt::Key_Escape, Qt::NoModifier).toBool(), true);
        QCOMPARE(section->property("selectedId").toString(), QString());
        QCOMPARE(escaped.count(), 1);
        QCOMPARE(callKey(section, Qt::Key_Escape, Qt::NoModifier).toBool(), false);
        QSignalSpy tabbed(section, SIGNAL(tabPressed()));
        section->setProperty("selectedId", QStringLiteral("b"));
        QCOMPARE(callKey(section, Qt::Key_Tab, Qt::NoModifier).toBool(), false);
        QCOMPARE(section->property("selectedId").toString(), QString());
        QCOMPARE(tabbed.count(), 1);

        section->setProperty("selectedId", QStringLiteral("c"));
        QCOMPARE(callKey(section, Qt::Key_Return, Qt::NoModifier).toBool(), true);
        QCOMPARE(copied.last().at(1).toString(), QStringLiteral("saved words"));
        section->setProperty("selectedId", QString());
        QCOMPARE(callKey(section, Qt::Key_Return, Qt::NoModifier).toBool(), false);
        QCOMPARE(callKey(section, Qt::Key_Space, Qt::NoModifier).toBool(), false);

        section->setProperty("textFocused", true);
        section->setProperty("selectedId", QStringLiteral("a"));
        const int moves = moved.count();
        QCOMPARE(callKey(section, Qt::Key_Down, Qt::NoModifier).toBool(), false);
        QCOMPARE(callKey(section, Qt::Key_Return, Qt::NoModifier).toBool(), false);
        QCOMPARE(callKey(section, Qt::Key_Space, Qt::NoModifier).toBool(), false);
        QCOMPARE(callKey(section, Qt::Key_Escape, Qt::NoModifier).toBool(), false);
        QCOMPARE(callKey(section, Qt::Key_Tab, Qt::NoModifier).toBool(), false);
        QCOMPARE(callKey(section, Qt::Key_C, Qt::ControlModifier).toBool(), false);
        QCOMPARE(section->property("selectedId").toString(), QStringLiteral("a"));
        QCOMPARE(moved.count(), moves);
        auto *down = section->findChild<QObject *>(QStringLiteral("recordKeyDown"));
        QVERIFY(down);
        QCOMPARE(down->property("enabled").toBool(), false);

        section->setProperty("textFocused", false);
        QQmlComponent fieldComponent(&ui.engine);
        fieldComponent.setData("import QtQuick\nimport QtQuick.Controls\nTextField { objectName: 'guardField'; width: 160; text: 'typing' }",
                               QUrl());
        auto *field = qobject_cast<QQuickItem *>(fieldComponent.create(ui.engine.rootContext()));
        QVERIFY(field);
        field->setParentItem(host);
        field->forceActiveFocus();
        QTest::qWait(40);
        QCOMPARE(section->property("textItemFocused").toBool(), true);
        QCOMPARE(down->property("enabled").toBool(), false);
        QCOMPARE(callKey(section, Qt::Key_Down, Qt::NoModifier).toBool(), false);
        QCOMPARE(section->property("selectedId").toString(), QStringLiteral("a"));
        field->setParentItem(nullptr);
        delete field;
        ui.window.contentItem()->forceActiveFocus();
        QTest::qWait(30);
        section->setProperty("rows", QVariantList{});
        section->setProperty("textFocused", false);
        QCOMPARE(callKey(section, Qt::Key_Down, Qt::NoModifier).toBool(), false);

        section->setParentItem(nullptr);
        delete section;
    }

    void emptySectionStaysHidden() {
        UiHarness ui;
        QQuickItem *host = ui.host(640, 120);
        QVERIFY(host);
        QQuickItem *section = createItem(ui.engine, QStringLiteral("qrc:/record/RecordRecentSection.qml"), {}, QSize(640, 80));
        QVERIFY(section);
        section->setParentItem(host);
        QTest::qWait(20);
        QVERIFY(!section->property("sectionVisible").toBool());
        QVERIFY(!section->isVisible());
        section->setProperty("retryAllCount", 1);
        QTest::qWait(20);
        QVERIFY(section->isVisible());
        QVERIFY(findItem(section, QStringLiteral("Record.RetryAll"))->isVisible());
        section->setProperty("retryAllCount", 1);
        QCOMPARE(findItem(section, QStringLiteral("Record.RetryAll"))->property("Accessible.description").toString(), QString());
        QCOMPARE(accessibleText(findItem(section, QStringLiteral("Record.RetryAll")), QAccessible::Description),
                 QStringLiteral("1 take to retry"));
        section->setParentItem(nullptr);
        delete section;
    }

    void retrySummarySitsAboveRows() {
        UiHarness ui;
        QQuickItem *host = ui.host(800, 520);
        QVERIFY(host);
        QVariantList rows{finishedRow(QStringLiteral("a"), QStringLiteral("Hello"), QStringLiteral("Hello"))};
        QQuickItem *section = createItem(ui.engine, QStringLiteral("qrc:/record/RecordRecentSection.qml"),
                                         {{QStringLiteral("rows"), rows},
                                          {QStringLiteral("retryAllCount"), 1},
                                          {QStringLiteral("retrySummaryCount"), 3},
                                          {QStringLiteral("retriesOpen"), false},
                                          {QStringLiteral("offline"), false}},
                                         QSize(760, 420));
        QVERIFY(section);
        section->setParentItem(host);
        QTest::qWait(40);
        section->setHeight(std::max(420.0, section->implicitHeight()));

        auto *card = findItem(section, QStringLiteral("Record.RetrySummary"));
        QVERIFY(card && card->isVisible());
        QCOMPARE(card->property("radius").toInt(), 10);
        const auto *row = findItem(section, QStringLiteral("Record.Row.a"));
        QVERIFY(row);
        QVERIFY(card->mapToScene(QPointF(0, 0)).y() < row->mapToScene(QPointF(0, 0)).y());
        QCOMPARE(textOf(findItem(card, QStringLiteral("recordRetrySummaryTitle"))), recordRetrySummaryTitle(3));
        QCOMPARE(textOf(findItem(card, QStringLiteral("recordRetrySummaryLine"))), recordRetrySummaryLine(false));
        QCOMPARE(accessibleText(card, QAccessible::Name),
                 recordRetrySummaryTitle(3) + QStringLiteral(". ") + recordRetrySummaryLine(false));
        auto *toggle = findItem(card, QStringLiteral("Record.RetrySummary.Toggle"));
        QVERIFY(toggle && toggle->isVisible());
        QCOMPARE(textOf(toggle), recordRetryToggleTitle(false, 3));
        QCOMPARE(accessibleText(toggle, QAccessible::Description), recordRetrySummaryTitle(3));
        auto *mark = findItem(card, QStringLiteral("recordRetrySummaryMark"));
        QVERIFY(mark);
        QCOMPARE(mark->width(), 18.0);
        QCOMPARE(mark->height(), 18.0);

        QSignalSpy toggled(section, SIGNAL(retriesToggled()));
        QVERIFY(toggled.isValid());
        QTest::mouseClick(&ui.window, Qt::LeftButton, Qt::NoModifier,
                          toggle->mapToScene(QPointF(toggle->width() / 2, toggle->height() / 2)).toPoint());
        QCOMPARE(section->property("retriesOpen").toBool(), true);
        QCOMPARE(toggled.count(), 1);
        QCOMPARE(textOf(toggle), recordRetryToggleTitle(true, 3));

        auto *title = findItem(card, QStringLiteral("recordRetrySummaryTitle"));
        QTest::mouseClick(&ui.window, Qt::LeftButton, Qt::NoModifier,
                          title->mapToScene(QPointF(8, title->height() / 2)).toPoint());
        QCOMPARE(section->property("retriesOpen").toBool(), false);
        QCOMPARE(toggled.count(), 2);

        section->setProperty("offline", true);
        QCOMPARE(textOf(findItem(card, QStringLiteral("recordRetrySummaryLine"))), recordRetrySummaryLine(true));
        section->setProperty("retrySummaryCount", 1);
        section->setProperty("retriesOpen", false);
        QCOMPARE(textOf(toggle), QStringLiteral("View"));
        QCOMPARE(textOf(findItem(card, QStringLiteral("recordRetrySummaryTitle"))), recordRetrySummaryTitle(1));
        section->setProperty("retrySummaryCount", 100000);
        QCOMPARE(textOf(findItem(card, QStringLiteral("recordRetrySummaryTitle"))),
                 QStringLiteral("1,00,000 takes to retry"));
        section->setProperty("retrySummaryCount", 0);
        QVERIFY(!card->isVisible());

        section->setParentItem(nullptr);
        delete section;
    }

    void shortcutsIgnoreKeysTheRowDidNotHandle() {
        UiHarness ui;
        QQuickItem *host = ui.host(800, 420);
        QVERIFY(host);
        QQuickItem *section = createItem(ui.engine, QStringLiteral("qrc:/record/RecordRecentSection.qml"),
                                         {{QStringLiteral("retryAllCount"), 1}}, QSize(760, 320));
        QVERIFY(section);
        section->setParentItem(host);
        QTest::qWait(30);
        auto *down = section->findChild<QObject *>(QStringLiteral("recordKeyDown"));
        auto *up = section->findChild<QObject *>(QStringLiteral("recordKeyUp"));
        auto *ret = section->findChild<QObject *>(QStringLiteral("recordKeyReturn"));
        auto *space = section->findChild<QObject *>(QStringLiteral("recordKeySpace"));
        auto *copyKey = section->findChild<QObject *>(QStringLiteral("recordKeyCopy"));
        QVERIFY(down && up && ret && space && copyKey);
        QVERIFY(!section->findChild<QObject *>(QStringLiteral("recordKeyTab")));
        QVERIFY(!shortcutListsTab(section));
        QCOMPARE(down->property("enabled").toBool(), false);
        QCOMPARE(up->property("enabled").toBool(), false);

        QVariantList rows{finishedRow(QStringLiteral("a"), QStringLiteral("One")),
                          finishedRow(QStringLiteral("b"), QStringLiteral("Two"), QStringLiteral("Two")),
                          unfinishedRow(QStringLiteral("c"))};
        section->setProperty("rows", rows);
        QTest::qWait(40);
        section->setHeight(std::max(320.0, section->implicitHeight()));
        QCOMPARE(down->property("enabled").toBool(), true);
        QCOMPARE(ret->property("enabled").toBool(), false);
        QCOMPARE(space->property("enabled").toBool(), false);
        QCOMPARE(copyKey->property("enabled").toBool(), false);

        section->setProperty("selectedId", QStringLiteral("a"));
        QCOMPARE(ret->property("enabled").toBool(), false);
        QCOMPARE(space->property("enabled").toBool(), true);

        auto *retry = findItem(section, QStringLiteral("Record.Retry.c"));
        QVERIFY(retry && retry->isVisible());
        retry->forceActiveFocus();
        QTRY_COMPARE(focusName(ui.window.activeFocusItem()), QStringLiteral("Record.Retry.c"));
        QCOMPARE(ret->property("enabled").toBool(), false);
        QCOMPARE(space->property("enabled").toBool(), false);
        QCOMPARE(down->property("enabled").toBool(), true);
        QCOMPARE(up->property("enabled").toBool(), true);

        QSignalSpy retried(section, SIGNAL(retryRequested(QString)));
        QTest::keyClick(&ui.window, Qt::Key_Return);
        QCOMPARE(retried.count(), 1);
        QCOMPARE(retried.at(0).at(0).toString(), QStringLiteral("c"));

        section->setProperty("selectedId", QStringLiteral("a"));
        QTest::keyClick(&ui.window, Qt::Key_Down);
        QCOMPARE(section->property("selectedId").toString(), QStringLiteral("b"));

        section->forceActiveFocus();
        section->setProperty("selectedId", QStringLiteral("b"));
        QTest::keyClick(&ui.window, Qt::Key_Tab);
        QCOMPARE(section->property("selectedId").toString(), QString());
        QVERIFY(focusName(ui.window.activeFocusItem()) != QStringLiteral("Record.Recent"));

        section->setParentItem(nullptr);
        delete section;
    }

    void askSharesThePreviewLine() {
        UiHarness ui;
        QQuickItem *host = ui.host(800, 200);
        QVERIFY(host);
        QQuickItem *row = createItem(ui.engine, QStringLiteral("qrc:/record/RecordFinishedRow.qml"),
                                     {{QStringLiteral("rowId"), QStringLiteral("c1")},
                                      {QStringLiteral("appLabel"), QStringLiteral("Slack")},
                                      {QStringLiteral("preview"), QStringLiteral("Hello")},
                                      {QStringLiteral("ask"), QStringLiteral("  line\nbreak\t ")},
                                      {QStringLiteral("copyText"), QStringLiteral("Hello")},
                                      {QStringLiteral("timeLabel"), QStringLiteral("9:05\u202fAM")}},
                                     QSize(720, 80));
        QVERIFY(row);
        row->setParentItem(host);
        QTest::qWait(30);
        auto *ask = findItem(row, QStringLiteral("recordFinishedAsk"));
        QVERIFY(!ask || !ask->isVisible());
        auto *preview = findItem(row, QStringLiteral("recordFinishedPreview"));
        QVERIFY(preview);
        const QString shown = plainRich(textOf(preview));
        QCOMPARE(shown, QStringLiteral("Hello \u201cline break\u201d"));
        QVERIFY(!textOf(preview).contains(QLatin1Char('\n')));
        const QString primary = ui.theme.foreground().name();
        const QString secondary = ui.theme.colors().value(QStringLiteral("inkSecondary")).value<QColor>().name();
        QVERIFY2(textOf(preview).contains(primary, Qt::CaseInsensitive), qPrintable(textOf(preview)));
        QVERIFY2(textOf(preview).contains(secondary, Qt::CaseInsensitive), qPrintable(textOf(preview)));

        row->setProperty("muted", true);
        row->setProperty("preview", QStringLiteral("Quiet"));
        QTest::qWait(20);
        const QString muted = textOf(preview);
        QVERIFY2(muted.contains(secondary, Qt::CaseInsensitive), qPrintable(muted));
        QVERIFY(!muted.contains(primary, Qt::CaseInsensitive));
        QCOMPARE(plainRich(muted), QStringLiteral("Quiet \u201cline break\u201d"));

        row->setProperty("preview", QString());
        row->setProperty("ask", QStringLiteral("only ask"));
        row->setProperty("muted", false);
        QTest::qWait(20);
        QCOMPARE(plainRich(textOf(preview)), QStringLiteral(" \u201conly ask\u201d"));
        QVERIFY(!preview->property("font").value<QFont>().italic());

        row->setParentItem(nullptr);
        delete row;
    }

    void badgeTitlesMatchTheWindowsNames() {
        UiHarness ui;
        QQuickItem *host = ui.host(800, 240);
        QVERIFY(host);
        QQuickItem *row = createItem(ui.engine, QStringLiteral("qrc:/record/RecordFinishedRow.qml"),
                                     {{QStringLiteral("rowId"), QStringLiteral("e1")},
                                      {QStringLiteral("appLabel"), QStringLiteral("Slack")},
                                      {QStringLiteral("preview"), QStringLiteral("Edited")},
                                      {QStringLiteral("copyText"), QStringLiteral("Edited")},
                                      {QStringLiteral("badgeKind"), QStringLiteral("edit")},
                                      {QStringLiteral("timeLabel"), QStringLiteral("9:05\u202fAM")}},
                                     QSize(720, 72));
        QVERIFY(row);
        row->setParentItem(host);
        QTest::qWait(30);
        auto *badge = findItem(row, QStringLiteral("recordFinishedBadge"));
        QVERIFY(badge && badge->isVisible());
        QCOMPARE(accessibleText(badge, QAccessible::Name), QStringLiteral("Voice edit"));
        QCOMPARE(toolTipText(badge), QStringLiteral("Voice edit"));
        QCOMPARE(toolTipText(findItem(row, QStringLiteral("recordFinishedIcon"))), QStringLiteral("Slack"));
        auto *copy = findItem(row, QStringLiteral("Record.Copy.e1"));
        QVERIFY(copy);
        QCOMPARE(accessibleText(copy, QAccessible::Name), QStringLiteral("Copy take"));
        const QString copyTip = toolTipText(copy);
        QVERIFY(copyTip.contains(QStringLiteral("Copy")));
        QVERIFY(copyTip.contains(QStringLiteral("Enter")));
        QVERIFY(copyTip != QStringLiteral("Copy"));

        QQuickItem *failed = createItem(ui.engine, QStringLiteral("qrc:/record/RecordUnfinishedRow.qml"),
                                        {{QStringLiteral("rowId"), QStringLiteral("f1")},
                                         {QStringLiteral("appLabel"), QStringLiteral("Chrome")},
                                         {QStringLiteral("title"), QStringLiteral("We couldn\u2019t finish this take.")},
                                         {QStringLiteral("line"), QStringLiteral("saved")}},
                                        QSize(720, 72));
        QVERIFY(failed);
        failed->setParentItem(host);
        failed->setY(90);
        QTest::qWait(20);
        auto *failedBadge = findItem(failed, QStringLiteral("recordUnfinishedBadge"));
        QVERIFY(failedBadge);
        QCOMPARE(accessibleText(failedBadge, QAccessible::Name), QStringLiteral("Couldn\u2019t finish"));
        QCOMPARE(toolTipText(failedBadge), QStringLiteral("Couldn\u2019t finish"));
        QCOMPARE(toolTipText(findItem(failed, QStringLiteral("recordUnfinishedIcon"))), QStringLiteral("Chrome"));

        row->setParentItem(nullptr);
        failed->setParentItem(nullptr);
        delete row;
        delete failed;
    }

    void offlineMarkDrawsWifiArcs() {
        UiHarness ui;
        QQuickItem *host = ui.host(240, 80);
        QVERIFY(host);
        QQuickItem *mark = createItem(ui.engine, QStringLiteral("qrc:/record/RecordOfflineMark.qml"), {}, QSize(120, 24));
        QVERIFY(mark);
        mark->setParentItem(host);
        mark->setPosition(QPointF(20, 20));
        QTest::qWait(40);
        auto *icon = findItem(mark, QStringLiteral("recordOfflineIcon"));
        QVERIFY(icon);
        QCOMPARE(icon->width(), 16.0);
        QCOMPARE(icon->height(), 16.0);
        QCOMPARE(textOf(findItem(mark, QStringLiteral("recordOfflineText"))), QStringLiteral("Offline"));
        QCOMPARE(mark->property("hint").toString(), recordOfflineHint());
        QMetaObject::invokeMethod(icon, "requestPaint");
        QTest::qWait(40);
        const QImage image = grabItem(ui.window, icon);
        QVERIFY(!image.isNull());
        const qreal dpr = image.devicePixelRatio();
        const QColor background = ui.theme.background();
        const auto sample = [&](int x, int y) { return inkAt(image, qRound(x * dpr), qRound(y * dpr), background); };
        QVERIFY2(sample(8, 12), qPrintable(QStringLiteral("wifi dot missing, image %1x%2 dpr %3")
                                                .arg(image.width())
                                                .arg(image.height())
                                                .arg(dpr)));
        QVERIFY2(sample(13, 13), qPrintable(QStringLiteral("slash end missing")));
        QCOMPARE(mark->property("glyphPaths").toString(),
                 QStringLiteral("M3.5 3.5l17 17|M8.6 15.4a5 5 0 0 1 5.6-.75M5.2 12a10 10 0 0 1 4.1-2.2M18.8 "
                                "12a10 10 0 0 0-2.4-1.6M2 8.5a15 15 0 0 1 3.6-2.3M22 8.5a15 15 0 0 0-11.4-3.8"));

        mark->setParentItem(nullptr);
        delete mark;
    }

    void headingsUseHeadingRole() {
        UiHarness ui;
        QQuickItem *host = ui.host(720, 200);
        QVERIFY(host);
        QQuickItem *header = createItem(ui.engine, QStringLiteral("qrc:/record/RecordHomeHeader.qml"), {}, QSize(640, 48));
        QVERIFY(header);
        header->setParentItem(host);
        QTest::qWait(20);
        QCOMPARE(accessibleRole(findItem(header, QStringLiteral("recordHomeTitle"))), QAccessible::Heading);

        QQuickItem *section = createItem(ui.engine, QStringLiteral("qrc:/record/RecordRecentSection.qml"),
                                         {{QStringLiteral("rows"), QVariantList{finishedRow(QStringLiteral("a"), QStringLiteral("One"), QStringLiteral("One"))}}},
                                         QSize(640, 120));
        QVERIFY(section);
        section->setParentItem(host);
        section->setY(60);
        QTest::qWait(30);
        QCOMPARE(accessibleRole(findItem(section, QStringLiteral("recordRecentHeading"))), QAccessible::Heading);

        header->setParentItem(nullptr);
        section->setParentItem(nullptr);
        delete header;
        delete section;
    }

    void focusReturnsToTheSameVisibleButton() {
        UiHarness ui;
        QQuickItem *host = ui.host(800, 420);
        QVERIFY(host);
        QVariantList rows{finishedRow(QStringLiteral("a"), QStringLiteral("One"), QStringLiteral("One")),
                          unfinishedRow(QStringLiteral("c"))};
        QQuickItem *section = createItem(ui.engine, QStringLiteral("qrc:/record/RecordRecentSection.qml"),
                                         {{QStringLiteral("rows"), rows}}, QSize(760, 320));
        QVERIFY(section);
        section->setParentItem(host);
        QTest::qWait(40);
        section->setHeight(std::max(320.0, section->implicitHeight()));
        auto *copy = findItem(section, QStringLiteral("Record.Copy.a"));
        QVERIFY(copy);
        copy->forceActiveFocus();
        QTRY_COMPARE(focusName(ui.window.activeFocusItem()), QStringLiteral("Record.Copy.a"));

        rows = {finishedRow(QStringLiteral("a"), QStringLiteral("One changed"), QStringLiteral("One changed")),
                unfinishedRow(QStringLiteral("c")),
                finishedRow(QStringLiteral("b"), QStringLiteral("Two"), QStringLiteral("Two"))};
        section->setProperty("rows", rows);
        QTRY_COMPARE(focusName(ui.window.activeFocusItem()), QStringLiteral("Record.Copy.a"));
        QVERIFY(findItem(section, QStringLiteral("Record.Copy.a"))->isVisible());
        QVERIFY(findItem(section, QStringLiteral("Record.Copy.a"))->isEnabled());

        auto *retry = findItem(section, QStringLiteral("Record.Retry.c"));
        QVERIFY(retry);
        retry->forceActiveFocus();
        QTRY_COMPARE(focusName(ui.window.activeFocusItem()), QStringLiteral("Record.Retry.c"));
        section->setProperty("rows", rows);
        QTRY_COMPARE(focusName(ui.window.activeFocusItem()), QStringLiteral("Record.Retry.c"));

        auto *clear = findItem(section, QStringLiteral("Record.Clear.c"));
        QVERIFY(clear);
        clear->forceActiveFocus();
        QTRY_COMPARE(focusName(ui.window.activeFocusItem()), QStringLiteral("Record.Clear.c"));
        section->setProperty("rows", rows);
        QTRY_COMPARE(focusName(ui.window.activeFocusItem()), QStringLiteral("Record.Clear.c"));

        QQmlComponent fieldComponent(&ui.engine);
        fieldComponent.setData("import QtQuick\nimport QtQuick.Controls\nTextField { objectName: 'outsideField'; width: 120 }",
                               QUrl());
        auto *field = qobject_cast<QQuickItem *>(fieldComponent.create(ui.engine.rootContext()));
        QVERIFY(field);
        field->setParentItem(host);
        field->forceActiveFocus();
        QTRY_COMPARE(ui.window.activeFocusItem(), field);
        section->setProperty("rows", rows);
        QTest::qWait(40);
        QCOMPARE(ui.window.activeFocusItem(), field);

        section->setParentItem(nullptr);
        field->setParentItem(nullptr);
        delete field;
        delete section;
    }

    void moreInHistoryGroupsTheCount() {
        UiHarness ui;
        QQuickItem *host = ui.host(420, 80);
        QVERIFY(host);
        QQuickItem *more = createItem(ui.engine, QStringLiteral("qrc:/record/RecordRetryMoreButton.qml"),
                                      {{QStringLiteral("moreCount"), 1000}}, QSize(280, 32));
        QVERIFY(more);
        more->setParentItem(host);
        QCOMPARE(textOf(more), recordRetryMoreTitle(1000));
        more->setProperty("moreCount", 100000);
        QCOMPARE(textOf(more), recordRetryMoreTitle(100000));
        more->setProperty("moreCount", 1);
        QCOMPARE(textOf(more), recordRetryMoreTitle(1));
        more->setProperty("label", QStringLiteral("custom label"));
        QCOMPARE(textOf(more), QStringLiteral("custom label"));
        more->setParentItem(nullptr);
        delete more;
    }

    void screenshotsRenderWhenRequested() {
        const QString dir = qEnvironmentVariable("KIVI_RENDER_DIR");
        if (dir.isEmpty())
            QSKIP("KIVI_RENDER_DIR not set");
        QDir().mkpath(dir + QStringLiteral("/record"));
        for (const QString &mode : {QStringLiteral("light"), QStringLiteral("dark")}) {
            UiHarness ui(mode);
            auto grab = [&](QQuickItem *item, const QString &name, int width, int height) {
                ui.window.resize(width, height);
                ui.window.setColor(ui.theme.background());
                QQuickItem *frame = createThemedHost(ui.engine, ui.window.contentItem(), width, height);
                item->setParentItem(frame);
                ui.window.show();
                QTest::qWait(80);
                const bool saved = ui.window.grabWindow().save(QStringLiteral("%1/record/%2-%3.png").arg(dir, name, mode));
                item->setParentItem(nullptr);
                delete item;
                return saved;
            };

            QQuickItem *header = createItem(ui.engine, QStringLiteral("qrc:/record/RecordHomeHeader.qml"),
                                            {{QStringLiteral("offline"), true}}, QSize(640, 48));
            QVERIFY(header);
            QVERIFY(grab(header, QStringLiteral("RecordHomeHeader"), 640, 56));

            QQuickItem *callout = createItem(ui.engine, QStringLiteral("qrc:/record/RecordLimitCallout.qml"),
                                             {{QStringLiteral("message"), kFallback}}, QSize(640, 48));
            QVERIFY(callout);
            QVERIFY(grab(callout, QStringLiteral("RecordLimitCallout"), 640, 56));

            QVariantMap retried = finishedRow(QStringLiteral("done"), QStringLiteral("Ship the notes before lunch"),
                                              QStringLiteral("Ship the notes before lunch"));
            retried.insert(QStringLiteral("retried"), true);
            QVariantMap blank = finishedRow(QStringLiteral("empty"), QString());
            QVariantMap failed = unfinishedRow(QStringLiteral("fail"));
            QQuickItem *section = createItem(ui.engine, QStringLiteral("qrc:/record/RecordRecentSection.qml"),
                                             {{QStringLiteral("rows"), QVariantList{retried, blank, failed}},
                                              {QStringLiteral("retryable"), true},
                                              {QStringLiteral("retryAllCount"), 2},
                                              {QStringLiteral("retrySummaryCount"), 3},
                                              {QStringLiteral("moreCount"), 3}},
                                             QSize(720, 360));
            QVERIFY(section);
            QTest::qWait(40);
            section->setHeight(std::max(360.0, section->implicitHeight()));
            QVERIFY(grab(section, QStringLiteral("RecordRecentSection"), 760, 420));
        }
    }
};

QTEST_MAIN(RecordRecentUiTests)
#include "record_recent_ui_tests.moc"
