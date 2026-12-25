// History page parts: filters, paging, row actions, detail sheet and undo delete.

#include "account/history_feature.h"
#include "ui/theme.h"

#include <QAccessible>
#include <QDir>
#include <functional>
#include <QJsonArray>
#include <QJsonObject>
#include <QLocale>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtMath>
#include <QtTest>

#include <initializer_list>

using namespace Kivi;

namespace {

QStringList strings(std::initializer_list<QString> values) {
    return QStringList(values);
}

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
    for (auto it = props.begin(); it != props.end(); ++it)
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
    host->setParent(parent);
    host->setParentItem(parent);
    host->setSize(QSizeF(width, height));
    return host;
}

QString accessibleText(QQuickItem *item, QAccessible::Text kind) {
    if (!item)
        return {};
    QAccessibleInterface *iface = QAccessible::queryAccessibleInterface(item);
    return iface ? iface->text(kind) : QString();
}

QQuickItem *findItem(QQuickItem *root, const QString &name) {
    if (!root)
        return nullptr;
    for (QQuickItem *child : root->childItems()) {
        if (child->objectName() == name)
            return child;
        if (QQuickItem *found = findItem(child, name))
            return found;
    }
    return nullptr;
}

QString textOf(QQuickItem *item) {
    return item ? item->property("text").toString() : QString();
}

QDateTime localTime(int year, int month, int day, int hour, int minute) {
    return QDateTime(QDate(year, month, day), QTime(hour, minute), Qt::LocalTime).toUTC();
}

HistoryTake makeTake(const QString &id, int hour, int minute, const QString &appName = QStringLiteral("Slack"),
                     const QString &bundle = QStringLiteral("slack"), const QString &mode = QStringLiteral("dictation"),
                     const QString &status = QStringLiteral("complete")) {
    HistoryTake take;
    take.id = id;
    take.appName = appName;
    take.appBundleId = bundle;
    take.mode = mode;
    take.status = status;
    take.createdAt = localTime(2026, 12, 25, hour, minute);
    take.formattedText = QStringLiteral("Formatted text for ") + id;
    take.rawText = take.formattedText;
    return take;
}

} // namespace

class HistoryFeatureTests : public QObject {
    Q_OBJECT

private slots:
    void initTestCase() {
        QQuickStyle::setStyle(QStringLiteral("Material"));
        QLocale::setDefault(QLocale(QLocale::English, QLocale::UnitedStates));
    }

    void dayFirstLocalesPutTheDayFirst() {
        const QDate today(2026, 12, 25);
        QLocale::setDefault(QLocale(QLocale::English, QLocale::UnitedKingdom));
        const QString recent = historyDayTitle(today.addDays(-8), today);
        const QString older = historyDayTitle(QDate(2025, 12, 25), today);
        const QString range = historyRangeTitle(QDate(2026, 12, 3), QDate(2026, 12, 7), today);
        QLocale::setDefault(QLocale(QLocale::English, QLocale::UnitedStates));
        QCOMPARE(recent, QStringLiteral("17 December"));
        QCOMPARE(older, QStringLiteral("25 December 2025"));
        QCOMPARE(range, QStringLiteral("3 – 7 Dec"));
    }

    void dayGroupingAndRowText() {
        const QDate today(2026, 12, 25);
        QCOMPARE(historyDayTitle(today, today), QStringLiteral("Today"));
        QCOMPARE(historyDayTitle(today.addDays(-1), today), QStringLiteral("Yesterday"));
        QVERIFY(!historyDayTitle(today.addDays(-2), today).isEmpty());
        QCOMPARE(historyDayTitle(today.addDays(-8), today), QStringLiteral("December 17"));
        QCOMPARE(historyDayTitle(QDate(2025, 12, 25), today), QStringLiteral("December 25, 2025"));
        const QDateTime morning = localTime(2026, 12, 25, 9, 5).toLocalTime();
        QCOMPARE(historyTimeLabel(morning), QStringLiteral("9:05\u202fAM"));
        const QDateTime noon = localTime(2026, 12, 25, 12, 0).toLocalTime();
        QCOMPARE(historyTimeLabel(noon), QStringLiteral("12:00\u202fPM"));
        const QDateTime evening = localTime(2026, 12, 25, 23, 7).toLocalTime();
        QCOMPARE(historyTimeLabel(evening), QStringLiteral("11:07\u202fPM"));
        QCOMPARE(historyMetadataLine(localTime(2026, 12, 25, 9, 5), today),
                 QStringLiteral("Today, 9:05\u202fAM"));

        QCOMPARE(historyMakeRowText(QString()), QString());
        QCOMPARE(historyMakeRowText(QStringLiteral("  a\n\n\n\nb  ")), QStringLiteral("a\n\nb"));
        const QString longText(6000, QLatin1Char('x'));
        const QString cut = historyMakeRowText(longText);
        QCOMPARE(cut.size(), kHistoryRowCharacters + 1);
        QVERIFY(cut.endsWith(QStringLiteral("…")));
        QString words;
        for (int i = 0; i < 200; ++i)
            words += QStringLiteral("word ");
        const QString wordCut = historyMakeRowText(words);
        QVERIFY(wordCut.endsWith(QStringLiteral("…")));
        QVERIFY(wordCut.size() <= 721);
        QVERIFY(wordCut.size() >= 700);

        HistoryTake take = makeTake(QStringLiteral("t1"), 9, 5);
        take.formattedText = QStringLiteral("Hello formatted");
        take.rawText = QStringLiteral("hello raw");
        take.status = QStringLiteral("retried");
        HistoryRowView row = historyRowView(take, today);
        QCOMPARE(row.appLabel, QStringLiteral("Slack"));
        QCOMPARE(row.letterText, QStringLiteral("S"));
        QCOMPARE(row.kind, QStringLiteral("dictation"));
        QVERIFY(row.retried);
        QVERIFY(row.offersCopy);
        QCOMPARE(row.copyText, QStringLiteral("Hello formatted"));
        QVERIFY(row.hasOriginal);
        QVERIFY(row.originalNote.isEmpty());
        QVERIFY(row.badgeKind.isEmpty());
        QVERIFY(row.automationName.contains(QStringLiteral("Slack")));
        QVERIFY(row.automationName.contains(QStringLiteral("retried")));
        QVERIFY(row.automationName.contains(QStringLiteral("Hello formatted")));

        HistoryTake edit = take;
        edit.mode = QStringLiteral("edit");
        edit.status = QStringLiteral("complete");
        edit.formattedText = QStringLiteral("Edited");
        edit.rawText = QStringLiteral("Raw");
        row = historyRowView(edit, today);
        QCOMPARE(row.kind, QStringLiteral("edit"));
        QCOMPARE(row.badgeKind, QStringLiteral("edit"));
        QCOMPARE(row.badgeLabel, QStringLiteral("Voice edit"));
        QCOMPARE(row.badgeHelp, QStringLiteral("Slack · Voice edit"));

        HistoryTake noOriginal = take;
        noOriginal.rawText = noOriginal.formattedText;
        noOriginal.status = QStringLiteral("complete");
        row = historyRowView(noOriginal, today);
        QVERIFY(!row.hasOriginal);
        QCOMPARE(row.originalNote, QStringLiteral("No changes"));
        noOriginal.rawText.clear();
        row = historyRowView(noOriginal, today);
        QCOMPARE(row.originalNote, QStringLiteral("Original not saved"));

        HistoryTake empty = take;
        empty.formattedText.clear();
        empty.rawText.clear();
        empty.status = QStringLiteral("audioPending");
        row = historyRowView(empty, today);
        QVERIFY(row.isFailed);
        QCOMPARE(row.displayText, QStringLiteral("Kivi couldn’t finish this take."));
        QVERIFY(!row.offersCopy);
        QCOMPARE(row.badgeKind, QStringLiteral("failed"));
        QCOMPARE(row.badgeLabel, QStringLiteral("Failed"));
        QVERIFY(row.showsFailedLine);
        QCOMPARE(row.failedMessage,
                 QStringLiteral("Kivi couldn’t finish this take, and no audio was kept to try again."));
        empty.status = QStringLiteral("complete");
        empty.rawText = QStringLiteral("only raw");
        row = historyRowView(empty, today);
        QVERIFY(row.offersCopy);
        QCOMPARE(row.copyText, QStringLiteral("only raw"));

        HistoryTake conversation = makeTake(QStringLiteral("c1"), 10, 0, QStringLiteral("Slack"),
                                            QStringLiteral("slack"), QStringLiteral("dictation"));
        conversation.isConversation = true;
        conversation.conversationCopyText = QStringLiteral("Here is the reply");
        conversation.conversationAsk = QStringLiteral("What did I miss?");
        row = historyRowView(conversation, today);
        QCOMPARE(row.kind, QStringLiteral("hey_kivi"));
        QCOMPARE(row.badgeKind, QStringLiteral("hey_kivi"));
        QCOMPARE(row.badgeLabel, QStringLiteral("Hey Kivi"));
        QCOMPARE(row.quotedAsk, QStringLiteral("“What did I miss?”"));
        QVERIFY(row.offersCopy);
        conversation.conversationCopyText.clear();
        row = historyRowView(conversation, today);
        QVERIFY(row.conversationMuted);
        QVERIFY(!row.offersCopy);
        QCOMPARE(row.displayText, QStringLiteral("Kivi couldn’t finish this one."));
        conversation.conversationStatusText = QStringLiteral("Declined");
        row = historyRowView(conversation, today);
        QCOMPARE(row.displayText, QStringLiteral("Declined"));
    }

    void failureAndBadgeStates() {
        HistoryTake take = makeTake(QStringLiteral("t1"), 9, 0);
        take.formattedText.clear();
        take.rawText.clear();
        take.status = QStringLiteral("audioPending");
        HistoryRowState state;
        QCOMPARE(historyFailedMessage(take, state),
                 QStringLiteral("Kivi couldn’t finish this take, and no audio was kept to try again."));
        state.retrying = true;
        QCOMPARE(historyFailedMessage(take, state), QStringLiteral("Retrying…"));
        HistoryRowView row = historyRowView(take, QDate(2026, 12, 25), state);
        QVERIFY(!row.showsRetryButton);
        QVERIFY(row.showsFailedLine);
        state = HistoryRowState{};
        state.retryFailed = true;
        QCOMPARE(historyFailedMessage(take, state),
                 QStringLiteral("Still couldn’t finish. Check your internet, then try again."));
        state = HistoryRowState{};
        take.canRetry = false;
        QCOMPARE(historyFailedMessage(take, state),
                 QStringLiteral("Kivi couldn’t finish this take, and no audio was kept to try again."));
        take.incompleteAudio = true;
        state.exportOnly = true;
        QCOMPARE(historyFailedMessage(take, state),
                 QStringLiteral("Kivi couldn’t finish this take, and its audio is incomplete, so it can only be exported."));
        state.exportOnly = false;
        take.canRetry = true;
        state.retryFailed = true;
        QCOMPARE(historyFailedMessage(take, state),
                 QStringLiteral("Still couldn’t finish. Check your internet, then try again."));
        row = historyRowView(take, QDate(2026, 12, 25), HistoryRowState{});
        QVERIFY(row.showsRetryButton);

        HistoryTake unfinished = makeTake(QStringLiteral("t2"), 9, 0);
        unfinished.status = QStringLiteral("rawOnly");
        unfinished.formattedText = QStringLiteral("Partial");
        unfinished.canRetry = true;
        row = historyRowView(unfinished, QDate(2026, 12, 25));
        QVERIFY(row.isUnfinished);
        QVERIFY(!row.isFailed);
        QCOMPARE(row.badgeKind, QStringLiteral("failed"));
        QVERIFY(row.showsFailedLine);
        QVERIFY(row.showsRetryButton);
        QVERIFY(row.offersCopy);

        QCOMPARE(historyDetailFailureTitle(take, false), QStringLiteral("Kivi couldn’t finish this take"));
        QCOMPARE(historyDetailFailureTitle(take, true), QStringLiteral("Still couldn’t finish"));
        QCOMPARE(historyDetailFailureMessage(take, true, false, false, false),
                 QStringLiteral("The network dropped before Kivi finished. Your audio is saved on this PC, so you can try again."));
        QCOMPARE(historyDetailFailureMessage(take, true, false, true, false),
                 QStringLiteral("Kivi still can’t reach the server. Check your internet, then try again. Your audio is safe on this PC."));
        QVERIFY(historyDetailFailureMessage(take, false, false, false, false).contains(QStringLiteral("nothing to try again with")));
        take.status = QStringLiteral("complete");
        QVERIFY(historyDetailFailureMessage(take, false, false, false, false).contains(QStringLiteral("No words came through")));
        QVERIFY(historyDetailFailureMessage(take, false, false, false, true).contains(QStringLiteral("incomplete")));
    }

    void searchAndFilters() {
        const QDate today(2026, 12, 25);
        QCOMPARE(historyTruncateQuery(QString(600, QLatin1Char('a'))).size(), kHistoryMaxSearchChars);
        QCOMPARE(historySearchWords(QStringLiteral("Please show me the quarterly report")),
                 strings({QStringLiteral("quarterly"), QStringLiteral("report")}));
        QCOMPARE(historySearchWords(QStringLiteral("don’t panic!")),
                 strings({QStringLiteral("don't"), QStringLiteral("panic")}));
        QCOMPARE(historySearchWords(QStringLiteral("one two three four five six")),
                 strings({QStringLiteral("one"), QStringLiteral("three"), QStringLiteral("four"), QStringLiteral("five")}));
        QVERIFY(historySearchWords(QStringLiteral("  ")).isEmpty());
        QCOMPARE(historySearchWords(QStringLiteral("a an the")),
                 strings({QStringLiteral("a"), QStringLiteral("an"), QStringLiteral("the")}));

        HistoryTake alpha = makeTake(QStringLiteral("a"), 9, 0, QStringLiteral("Slack"), QStringLiteral("slack"));
        alpha.formattedText = QStringLiteral("Quarterly report for the team");
        alpha.rawText = QStringLiteral("quarterly report");
        HistoryTake beta = makeTake(QStringLiteral("b"), 10, 0, QStringLiteral("Chrome"), QStringLiteral("chrome"),
                                    QStringLiteral("edit"));
        beta.createdAt = localTime(2026, 12, 24, 10, 0);
        beta.formattedText = QStringLiteral("Draft email to Maya");
        HistoryTake gamma = makeTake(QStringLiteral("c"), 11, 0, QStringLiteral("Slack"), QStringLiteral("slack"));
        gamma.createdAt = localTime(2026, 12, 20, 11, 0);
        gamma.formattedText = QStringLiteral("Old quarterly note");
        HistoryTake delta = makeTake(QStringLiteral("d"), 12, 0, QStringLiteral("Notes"), QStringLiteral("notes"));
        delta.isConversation = true;
        delta.conversationCopyText = QStringLiteral("Hey Kivi summary of report");
        delta.conversationAsk = QStringLiteral("summarize report");
        delta.createdAt = localTime(2026, 12, 18, 12, 0);
        const QVector<HistoryTake> takes{gamma, alpha, beta, delta};

        QVERIFY(historyTakeMatchesTerms(alpha, historySearchWords(QStringLiteral("quarterly team"))));
        QVERIFY(!historyTakeMatchesTerms(alpha, historySearchWords(QStringLiteral("quarterly missing"))));
        QVERIFY(historyTakeMatchesTerms(beta, historySearchWords(QStringLiteral("DRAFT maya"))));

        HistoryFilter filter;
        QVector<HistoryTake> result = historyFilterTakes(takes, filter, today);
        QCOMPARE(result.size(), 4);
        QCOMPARE(result.at(0).id, QStringLiteral("a"));
        QCOMPARE(result.at(1).id, QStringLiteral("b"));
        QCOMPARE(result.at(2).id, QStringLiteral("c"));
        QCOMPARE(result.at(3).id, QStringLiteral("d"));

        filter = HistoryFilter{};
        filter.query = QStringLiteral("report");
        QCOMPARE(historyFilterTakes(takes, filter, today).size(), 2);

        filter = HistoryFilter{};
        filter.appKeys = strings({QStringLiteral("slack"), QStringLiteral("chrome")});
        QCOMPARE(historyFilterTakes(takes, filter, today).size(), 3);
        filter.kinds = strings({QStringLiteral("edit"), QStringLiteral("hey_kivi")});
        result = historyFilterTakes(takes, filter, today);
        QCOMPARE(result.size(), 1);
        QCOMPARE(result.at(0).id, QStringLiteral("b"));

        filter = HistoryFilter{};
        filter.time = HistoryTimeFilter::Today;
        result = historyFilterTakes(takes, filter, today);
        QCOMPARE(result.size(), 1);
        QCOMPARE(result.at(0).id, QStringLiteral("a"));
        filter.time = HistoryTimeFilter::Yesterday;
        result = historyFilterTakes(takes, filter, today);
        QCOMPARE(result.size(), 1);
        QCOMPARE(result.at(0).id, QStringLiteral("b"));
        filter.time = HistoryTimeFilter::Last7Days;
        result = historyFilterTakes(takes, filter, today);
        QCOMPARE(result.size(), 3);
        filter.time = HistoryTimeFilter::Last30Days;
        QCOMPARE(historyFilterTakes(takes, filter, today).size(), 4);
        filter.time = HistoryTimeFilter::Custom;
        filter.customRange = {QDate(2026, 12, 20), QDate(2026, 12, 24)};
        result = historyFilterTakes(takes, filter, today);
        QCOMPARE(result.size(), 2);
        QVERIFY(filter.isActive());
        HistoryFilter searchOnly;
        searchOnly.query = QStringLiteral("report");
        QVERIFY(!searchOnly.isActive());
        HistoryFilter openRange;
        openRange.time = HistoryTimeFilter::Custom;
        QVERIFY(!openRange.isActive());

        filter = HistoryFilter{};
        filter.kinds = strings({QStringLiteral("dictation")});
        result = historyFilterTakes(takes, filter, today);
        QCOMPARE(result.size(), 2);
        QCOMPARE(historyAppKey(alpha), QStringLiteral("slack"));
        QCOMPARE(historyKindTitle(QStringLiteral("hey_kivi")), QStringLiteral("Hey Kivi"));
        QCOMPARE(historyKindTitle(QStringLiteral("edit")), QStringLiteral("Voice edit"));

        filter = HistoryFilter{};
        filter.kinds = strings({QStringLiteral("dictation")});
        const HistoryFacets facets = historyFilterFacets(takes, filter, today);
        QCOMPARE(facets.kindCounts.value(QStringLiteral("dictation")), 2);
        QCOMPARE(facets.kindCounts.value(QStringLiteral("edit")), 1);
        QCOMPARE(facets.kindCounts.value(QStringLiteral("hey_kivi")), 1);
        QCOMPARE(facets.apps.size(), 1);
        QCOMPARE(facets.apps.at(0).label, QStringLiteral("Slack"));
        QCOMPARE(facets.apps.at(0).count, 2);

        filter = HistoryFilter{};
        filter.query = QStringLiteral("draft");
        const HistoryFacets ignoringSearch = historyFilterFacets(takes, filter, today);
        QCOMPARE(ignoringSearch.apps.size(), 3);
        QCOMPARE(ignoringSearch.apps.at(0).label, QStringLiteral("Slack"));

        QCOMPARE(historyTimeFilterTitle(HistoryTimeFilter::AllTime), QStringLiteral("Any time"));
        QCOMPARE(historyTimeFilterTitle(HistoryTimeFilter::Last7Days), QStringLiteral("Last 7 days"));
        QCOMPARE(historyTimeFilterTitle(HistoryTimeFilter::Last90Days), QStringLiteral("Last 90 days"));
        QCOMPARE(historyRangeTitle(QDate(2026, 12, 3), QDate(2026, 12, 3), today), QStringLiteral("Dec 3"));
        QCOMPARE(historyRangeTitle(QDate(2026, 12, 3), QDate(2026, 12, 7), today), QStringLiteral("Dec 3 – 7"));
        QCOMPARE(historyRangeTitle(QDate(2026, 11, 28), QDate(2026, 12, 3), today),
                 QStringLiteral("Nov 28 – Dec 3"));
        QCOMPARE(historyRangeTitle(QDate(2025, 12, 3), QDate(2025, 12, 7), today),
                 QStringLiteral("Dec 3, 2025 – Dec 7, 2025"));
        HistoryDateRange custom{QDate(2026, 12, 3), QDate(2026, 12, 7)};
        QCOMPARE(historyTimeFilterTitle(HistoryTimeFilter::Custom, custom, today), QStringLiteral("Dec 3 – 7"));
        const QDateTime start = historyRangeStartUtc(HistoryTimeFilter::Today, today, {}, nullptr);
        const QDateTime end = historyRangeEndUtc(HistoryTimeFilter::Today, today, {}, nullptr);
        QCOMPARE(end.toLocalTime().date(), today.addDays(1));
        QVERIFY(start < end);
        bool hasInterval = true;
        historyRangeStartUtc(HistoryTimeFilter::AllTime, today, {}, &hasInterval);
        QVERIFY(!hasInterval);
    }

    void emptyAndPagingStates() {
        const QDate today(2026, 12, 25);
        HistoryEmptyStateView state = historyEmptyState(QStringLiteral("search"), QStringLiteral("foo"), true);
        QCOMPARE(state.title, QStringLiteral("No takes match “foo”"));
        QCOMPARE(state.subtitle, QStringLiteral("Try fewer words, or clear the filters."));
        QVERIFY(state.showsGlyph && state.showsClear && !state.showsRetry);
        state = historyEmptyState(QStringLiteral("filters"), QString(), true);
        QCOMPARE(state.title, QStringLiteral("No takes match these filters"));
        state = historyEmptyState(QStringLiteral("range"), QString(), false);
        QCOMPARE(state.title, QStringLiteral("No takes in this range"));
        QVERIFY(!state.showsClear);
        state = historyEmptyState(QStringLiteral("loadFailed"), QString(), true);
        QCOMPARE(state.title, QStringLiteral("Couldn’t load History"));
        QVERIFY(state.showsRetry && !state.showsClear);
        state = historyEmptyState(QStringLiteral("firstRun"), QString(), false, QStringLiteral("Ctrl+Alt+Space"));
        QCOMPARE(state.title, QStringLiteral("Your takes land here"));
        QCOMPARE(state.body, QStringLiteral("Hold Ctrl+Alt+Space and talk in any app. Every take is saved here, ready to search, copy or fix."));
        QCOMPARE(state.primaryLabel, QStringLiteral("Try your first take"));
        QVERIFY(state.isFirstRun && !state.isMessage);

        QVector<HistoryTake> takes{makeTake(QStringLiteral("t1"), 9, 0)};
        HistoryFilter filter;
        QCOMPARE(historyEmptyStateFor(takes, filter, today, false).kind, QStringLiteral("none"));
        QCOMPARE(historyEmptyStateFor({}, filter, today, false, QStringLiteral("Ctrl+Space")).kind,
                 QStringLiteral("firstRun"));
        QCOMPARE(historyEmptyStateFor({}, filter, today, true).kind, QStringLiteral("loadFailed"));
        filter.query = QStringLiteral("foo");
        state = historyEmptyStateFor(takes, filter, today, false);
        QCOMPARE(state.kind, QStringLiteral("search"));
        QVERIFY(!state.showsClear);
        filter.kinds = strings({QStringLiteral("edit")});
        QVERIFY(historyEmptyStateFor(takes, filter, today, false).showsClear);
        filter = HistoryFilter{};
        filter.appKeys = strings({QStringLiteral("slack")});
        filter.kinds = strings({QStringLiteral("edit")});
        QCOMPARE(historyEmptyStateFor(takes, filter, today, false).kind, QStringLiteral("filters"));
        filter = HistoryFilter{};
        filter.time = HistoryTimeFilter::Today;
        takes = {makeTake(QStringLiteral("old"), 9, 0)};
        takes[0].createdAt = localTime(2026, 12, 20, 9, 0);
        QCOMPARE(historyEmptyStateFor(takes, filter, today, false).kind, QStringLiteral("range"));

        QCOMPARE(historyPagerTitle(false), QStringLiteral("Show more"));
        QCOMPARE(historyPagerTitle(true), QStringLiteral("Show newer"));
        QCOMPARE(historyResolvedOffset(120, 50, 2, 0, false), 100);
        QCOMPARE(historyResolvedOffset(120, 50, 9, 0, false), 100);
        QCOMPARE(historyResolvedOffset(120, 50, 0, 40, true), 40);
        QCOMPARE(historyResolvedOffset(30, 50, 0, 100, true), 0);
        QCOMPARE(historyEarlierOffset(0, 500, 200, 50), 50);
        QCOMPARE(historyNewerOffset(100, 50), 50);
        QVERIFY(historyCanLoadEarlier(0, 50, 120));
        QVERIFY(!historyCanLoadEarlier(100, 50, 150));
        QVERIFY(historyCanLoadNewer(10));
        QVERIFY(!historyCanLoadNewer(0));
    }

    void listModelAndDeletes() {
        HistoryListModel model;
        QVector<HistoryTake> page1{makeTake(QStringLiteral("t1"), 12, 0), makeTake(QStringLiteral("t2"), 11, 0)};
        model.installFirstPage(page1, 4, 0);
        QCOMPARE(model.loadedCount(), 2);
        QCOMPARE(model.total(), 4);
        QVERIFY(model.hasMore());
        QVERIFY(!model.appendPage({makeTake(QStringLiteral("tx"), 10, 0)}, 4, 5));
        QVERIFY(model.appendPage({makeTake(QStringLiteral("t2"), 11, 0), makeTake(QStringLiteral("t3"), 10, 0)}, 4, 2));
        QCOMPARE(model.loadedCount(), 3);
        QVERIFY(model.hasMore());
        QVERIFY(model.appendPage({makeTake(QStringLiteral("t4"), 9, 0)}, 4, 3));
        QVERIFY(!model.hasMore());
        model.setPageError(QStringLiteral("Couldn’t load more takes."));
        QVERIFY(model.pageError());
        QCOMPARE(model.pageErrorText(), QStringLiteral("Couldn’t load more takes."));

        model.select(QStringLiteral("t2"));
        QVERIFY(model.deleteTake(QStringLiteral("t2")));
        QVERIFY(model.isPendingDelete(QStringLiteral("t2")));
        QCOMPARE(model.selectedId(), QStringLiteral("t3"));
        QCOMPARE(model.lastDeleteNotice, QStringLiteral("Take deleted"));
        QCOMPARE(model.visibleTakes(QDate(2026, 12, 25)).size(), 3);
        QVERIFY(model.canUndo());
        QVERIFY(!model.deleteTake(QStringLiteral("t2")));
        QVERIFY(model.undoDelete(QStringLiteral("t2")));
        QVERIFY(!model.isPendingDelete(QStringLiteral("t2")));
        QCOMPARE(model.selectedId(), QStringLiteral("t2"));
        QCOMPARE(model.visibleTakes(QDate(2026, 12, 25)).size(), 4);

        HistoryTake conversation = makeTake(QStringLiteral("c1"), 8, 0);
        conversation.isConversation = true;
        model.installFirstPage({conversation, makeTake(QStringLiteral("t5"), 7, 0)}, 2, 0);
        model.select(QStringLiteral("c1"));
        QVERIFY(model.deleteTake(QStringLiteral("c1")));
        QCOMPARE(model.lastDeleteNotice, QStringLiteral("Conversation deleted"));
        QCOMPARE(model.selectedId(), QStringLiteral("t5"));
        QVERIFY(model.startDeleteCommit(QStringLiteral("c1")));
        QVERIFY(!model.finishDelete(QStringLiteral("c1"), false));
        QVERIFY(!model.isPendingDelete(QStringLiteral("c1")));
        QCOMPARE(model.lastDeleteError, QStringLiteral("Couldn’t delete this conversation. Try again."));
        QCOMPARE(model.visibleTakes(QDate(2026, 12, 25)).size(), 2);
        QVERIFY(model.deleteTake(QStringLiteral("t5")));
        const QStringList flushed = model.flushPendingDeletes();
        QCOMPARE(flushed, strings({QStringLiteral("t5")}));
        QVERIFY(model.isPendingDelete(QStringLiteral("t5")));
        QVERIFY(model.finishDelete(QStringLiteral("t5"), true));
        QCOMPARE(model.visibleTakes(QDate(2026, 12, 25)).size(), 1);
        QCOMPARE(model.selectedId(), QStringLiteral("c1"));

        HistoryListModel filt;
        filt.installFirstPage({makeTake(QStringLiteral("a"), 9, 0, QStringLiteral("Slack"), QStringLiteral("slack")),
                               makeTake(QStringLiteral("b"), 8, 0, QStringLiteral("Chrome"), QStringLiteral("chrome"))},
                              2, 0);
        filt.setQuery(QStringLiteral("formatted text for a"));
        HistoryFilter f = filt.filter();
        QCOMPARE(f.query, QStringLiteral("formatted text for a"));
        filt.setFilter(HistoryFilter{});
        f.appKeys = strings({QStringLiteral("chrome")});
        filt.setFilter(f);
        QCOMPARE(filt.visibleTakes(QDate(2026, 12, 25)).size(), 1);
        QCOMPARE(filt.facets(QDate(2026, 12, 25)).apps.size(), 2);
    }

    void copyFeedback() {
        HistoryCopyFeedback feedback;
        QString copied;
        QVERIFY(feedback.copy(QStringLiteral("hello"), [&](const QString &text) {
            copied = text;
            return true;
        }, 1000));
        QCOMPARE(copied, QStringLiteral("hello"));
        QVERIFY(feedback.justCopied());
        QVERIFY(!feedback.hasCopyError());
        feedback.tick(1000 + kHistoryCopyFeedbackMs - 1);
        QVERIFY(feedback.justCopied());
        feedback.tick(1000 + kHistoryCopyFeedbackMs);
        QVERIFY(!feedback.justCopied());
        QVERIFY(!feedback.copy(QStringLiteral("x"), [](const QString &) { return false; }, 3000));
        QVERIFY(feedback.hasCopyError());
        QCOMPARE(feedback.copyError(), QStringLiteral("Couldn’t copy. Try again."));
        QVERIFY(!feedback.justCopied());
    }

    void detailViewAndCopy() {
        const QDate today(2026, 12, 25);
        HistoryTake take = makeTake(QStringLiteral("t1"), 9, 5);
        take.formattedText = QStringLiteral("Final text");
        take.rawText = QStringLiteral("Raw text");
        take.status = QStringLiteral("retried");
        take.hasRetainedAudio = true;
        take.canRetry = false;
        HistoryDetailView detail = historyDetailView(take, today);
        QCOMPARE(detail.kind, QStringLiteral("dictation"));
        QCOMPARE(detail.appLabel, QStringLiteral("Slack"));
        QCOMPARE(detail.letterText, QStringLiteral("S"));
        QCOMPARE(detail.metadataLine, QStringLiteral("Today, 9:05\u202fAM"));
        QVERIFY(detail.retried);
        QVERIFY(detail.hasText);
        QVERIFY(detail.hasOriginal);
        QVERIFY(detail.originalNote.isEmpty());
        QCOMPARE(detail.displayText, QStringLiteral("Final text"));
        QCOMPARE(detail.copyTextShown, QStringLiteral("Final text"));
        QVERIFY(detail.downloadAvailable);
        QCOMPARE(detail.downloadLabel, QStringLiteral("Download audio"));
        QCOMPARE(detail.downloadDescription, QStringLiteral("Save the kept recording as a WAV file"));
        QCOMPARE(detail.reportAvailable, true);
        QVERIFY(detail.copyOriginalAvailable);
        QCOMPARE(detail.textSize, 23.0);
        QCOMPARE(detail.textLineHeight, 32.0);
        QVERIFY(detail.failureMessage.contains(QStringLiteral("No words came through")));

        detail = historyDetailWithOriginal(detail, true);
        QVERIFY(detail.showOriginal);
        QCOMPARE(detail.modeIndex, 0);
        QCOMPARE(detail.displayText, QStringLiteral("Raw text"));
        QCOMPARE(detail.copyTextShown, QStringLiteral("Raw text"));
        detail = historyDetailWithOriginal(detail, false);
        QVERIFY(!detail.showOriginal);
        QCOMPARE(detail.displayText, QStringLiteral("Final text"));

        take.rawText.clear();
        detail = historyDetailView(take, today);
        QVERIFY(!detail.hasOriginal);
        QCOMPARE(detail.originalNote, QStringLiteral("Original not saved"));
        QVERIFY(!detail.copyOriginalAvailable);
        detail = historyDetailWithOriginal(detail, true);
        QVERIFY(!detail.showOriginal);
        take.rawText = take.formattedText;
        detail = historyDetailView(take, today);
        QCOMPARE(detail.originalNote, QStringLiteral("No changes"));
        QVERIFY(!detail.hasOriginal);

        QCOMPARE(historyDetailSizeFor(QString(140, QLatin1Char('a'))).size, 23.0);
        QCOMPARE(historyDetailSizeFor(QString(141, QLatin1Char('a'))).size, 20.0);
        QCOMPARE(historyDetailSizeFor(QString(420, QLatin1Char('a'))).size, 20.0);
        QCOMPARE(historyDetailSizeFor(QString(421, QLatin1Char('a'))).size, 18.0);
        QCOMPARE(historyDetailSizeFor(QString(421, QLatin1Char('a'))).line, 28.0);

        HistoryTake incomplete = take;
        incomplete.incompleteAudio = true;
        QCOMPARE(historyDetailDownloadLabel(incomplete), QStringLiteral("Download incomplete audio"));
        QCOMPARE(historyDownloadDialogTitle(incomplete), QStringLiteral("Save incomplete Kivi recording"));
        QCOMPARE(historyDownloadDialogTitle(take), QStringLiteral("Save Kivi recording"));
        QCOMPARE(historySuggestedWavName(incomplete), QStringLiteral("Kivi incomplete recording T1.wav"));
        QCOMPARE(historySuggestedWavName(take), QStringLiteral("Kivi recording T1.wav"));
        HistoryTake guidTake = take;
        guidTake.id = QStringLiteral("12345678-aaaa-bbbb-cccc-1234567890ab");
        QCOMPARE(historySuggestedWavName(guidTake), QStringLiteral("Kivi recording 12345678.wav"));
        QCOMPARE(historyDownloadMessage(0), QString());
        QCOMPARE(historyDownloadMessage(1), QStringLiteral("Couldn’t save the recording. Try again."));
        QCOMPARE(historyDownloadMessage(2), QStringLiteral("That recording is no longer on this PC."));
        QCOMPARE(historyDeleteNotice(false), QStringLiteral("Take deleted"));
        QCOMPARE(historyDeleteNotice(true), QStringLiteral("Conversation deleted"));
        QCOMPARE(historyDeleteFailureNotice(false), QStringLiteral("Couldn’t delete this take. Try again."));
        QCOMPARE(historyDeleteFailureNotice(true), QStringLiteral("Couldn’t delete this conversation. Try again."));
        QCOMPARE(historyOpenFailedNote(), QStringLiteral("Couldn’t open this take. Try again."));

        HistoryTake failed = makeTake(QStringLiteral("f1"), 9, 5, QStringLiteral("Slack"), QStringLiteral("slack"),
                                      QStringLiteral("dictation"), QStringLiteral("audioPending"));
        failed.formattedText.clear();
        failed.rawText.clear();
        failed.canRetry = true;
        failed.hasRetainedAudio = true;
        detail = historyDetailView(failed, today);
        QVERIFY(detail.isFailed);
        QVERIFY(!detail.hasText);
        QVERIFY(detail.retryAvailable);
        QVERIFY(detail.downloadAvailable);
        QVERIFY(detail.isFailed);
        QCOMPARE(detail.failureTitle, QStringLiteral("Kivi couldn’t finish this take"));
        QVERIFY(detail.failureMessage.contains(QStringLiteral("network dropped")));
        QVERIFY(!detail.reportAvailable);
        QVERIFY(!detail.hasOriginal);
        QCOMPARE(detail.originalNote, QStringLiteral("Original not saved"));
    }

    void conversationDetail() {
        HistoryTake convo = makeTake(QStringLiteral("c1"), 10, 30);
        convo.isConversation = true;
        convo.conversationCopyText = QStringLiteral("The reply text");
        convo.conversationAsk = QStringLiteral("What happened?");
        HistoryDetailView detail = historyDetailView(convo, QDate(2026, 12, 25));
        QVERIFY(detail.isConversation);
        QVERIFY(!detail.isMuted);
        QCOMPARE(detail.quotedAsk, QStringLiteral("“What happened?”"));
        QCOMPARE(detail.replyText, QStringLiteral("The reply text"));
        QVERIFY(detail.outcomeText.isEmpty());
        QVERIFY(!detail.hasOriginal);
        QVERIFY(!detail.downloadAvailable);
        QVERIFY(!detail.copyOriginalAvailable);
        QVERIFY(detail.reportAvailable);
        QVERIFY(!detail.retried);
        convo.conversationCopyText.clear();
        convo.conversationStatusText = QStringLiteral("Declined");
        detail = historyDetailView(convo, QDate(2026, 12, 25));
        QVERIFY(detail.isMuted);
        QVERIFY(detail.replyText.isEmpty());
        QCOMPARE(detail.outcomeText, QStringLiteral("Declined"));
        QCOMPARE(detail.quotedAsk, QStringLiteral("“What happened?”"));
        QVERIFY(!detail.reportAvailable);
    }

    void filterBarQml() {
        QTemporaryDir dir;
        Theme theme(dir.path());
        QQmlEngine engine;
        engine.rootContext()->setContextProperty(QStringLiteral("theme"), &theme);
        const QVariantList apps{
            QVariantMap{{QStringLiteral("key"), QStringLiteral("slack")}, {QStringLiteral("label"), QStringLiteral("Slack")},
                        {QStringLiteral("count"), 4}, {QStringLiteral("selected"), true}},
            QVariantMap{{QStringLiteral("key"), QStringLiteral("chrome")}, {QStringLiteral("label"), QStringLiteral("Chrome")},
                        {QStringLiteral("count"), 2}, {QStringLiteral("selected"), false}},
        };
        const QVariantList kinds{
            QVariantMap{{QStringLiteral("key"), QStringLiteral("dictation")}, {QStringLiteral("label"), QStringLiteral("Dictation")},
                        {QStringLiteral("count"), 4}, {QStringLiteral("selected"), false}},
        };
        QQuickItem *bar = createItem(engine, QStringLiteral("qrc:/history/HistoryFilterBar.qml"),
                                     {{QStringLiteral("query"), QStringLiteral("report")},
                                      {QStringLiteral("filterActive"), true},
                                      {QStringLiteral("matchCount"), 3},
                                      {QStringLiteral("appPillLabel"), QStringLiteral("Slack")},
                                      {QStringLiteral("typePillLabel"), QStringLiteral("All types")},
                                      {QStringLiteral("datePillLabel"), QStringLiteral("Last 7 days")},
                                      {QStringLiteral("appOptions"), apps},
                                      {QStringLiteral("kindOptions"), kinds}},
                                     QSize(860, 72));
        QVERIFY(bar);
        QQuickWindow window;
        window.resize(860, 72);
        bar->setParentItem(window.contentItem());
        window.show();
        QTest::qWait(60);
        auto *search = findItem(bar, QStringLiteral("historySearch"));
        QVERIFY(search);
        QCOMPARE(search->property("placeholderText").toString(), QStringLiteral("Search takes"));
        QCOMPARE(accessibleText(search, QAccessible::Name), QStringLiteral("Search takes"));
        auto *appsPill = findItem(bar, QStringLiteral("historyAppsPill"));
        QVERIFY(appsPill);
        QCOMPARE(textOf(appsPill), QStringLiteral("Slack"));
        QCOMPARE(accessibleText(appsPill, QAccessible::Name), QStringLiteral("Filter by app"));
        auto *typesPill = findItem(bar, QStringLiteral("historyTypesPill"));
        QVERIFY(typesPill);
        QCOMPARE(textOf(typesPill), QStringLiteral("All types"));
        auto *datePill = findItem(bar, QStringLiteral("historyDatePill"));
        QVERIFY(datePill);
        QCOMPARE(textOf(datePill), QStringLiteral("Last 7 days"));
        auto *clear = findItem(bar, QStringLiteral("historyClearFilters"));
        QVERIFY(clear && clear->isVisible());
        QCOMPARE(textOf(clear), QStringLiteral("Clear"));
        auto *match = findItem(bar, QStringLiteral("historyMatchCount"));
        QVERIFY(match && match->isVisible());
        QCOMPARE(textOf(match), QStringLiteral("3 takes"));
        QSignalSpy clearSpy(bar, SIGNAL(clearFiltersRequested()));
        QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier,
                          clear->mapToScene(QPointF(clear->width() / 2, clear->height() / 2)).toPoint());
        QCOMPARE(clearSpy.count(), 1);
        QSignalSpy querySpy(bar, SIGNAL(queryEdited(QString)));
        search->setProperty("text", QStringLiteral("reportx"));
        QVERIFY(QMetaObject::invokeMethod(search, "textEdited"));
        QCOMPARE(querySpy.count(), 1);
        QCOMPARE(querySpy.at(0).at(0).toString(), QStringLiteral("reportx"));
        bar->setProperty("matchCount", 1);
        QTest::qWait(20);
        QCOMPARE(textOf(match), QStringLiteral("1 take"));
        bar->setProperty("filterActive", false);
        QTest::qWait(20);
        QVERIFY(!clear->isVisible());
        QVERIFY(match->isVisible());
        bar->setProperty("query", QString());
        QTest::qWait(20);
        QVERIFY(!match->isVisible());
        QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier,
                          appsPill->mapToScene(QPointF(appsPill->width() / 2, appsPill->height() / 2)).toPoint());
        QTest::qWait(30);
        auto *appsSearch = findItem(bar, QStringLiteral("historyAppsSearch"));
        if (appsSearch)
            QCOMPARE(appsSearch->property("placeholderText").toString(), QStringLiteral("Find an app"));
        bar->setParentItem(nullptr);
        delete bar;
    }

    void rowQml() {
        QTemporaryDir dir;
        Theme theme(dir.path());
        QQmlEngine engine;
        engine.rootContext()->setContextProperty(QStringLiteral("theme"), &theme);
        QQuickItem *row = createItem(engine, QStringLiteral("qrc:/history/HistoryRow.qml"),
                                     {{QStringLiteral("takeId"), QStringLiteral("t1")},
                                      {QStringLiteral("appLabel"), QStringLiteral("Slack")},
                                      {QStringLiteral("letterText"), QStringLiteral("S")},
                                      {QStringLiteral("timeLabel"), QStringLiteral("9:05\u202fAM")},
                                      {QStringLiteral("badgeKind"), QStringLiteral("edit")},
                                      {QStringLiteral("badgeHelp"), QStringLiteral("Slack · Voice edit")},
                                      {QStringLiteral("retried"), true},
                                      {QStringLiteral("rowText"), QStringLiteral("Hello formatted")},
                                      {QStringLiteral("displayText"), QStringLiteral("Hello formatted")},
                                      {QStringLiteral("offersCopy"), true},
                                      {QStringLiteral("hasOriginal"), true},
                                      {QStringLiteral("canDownload"), true},
                                      {QStringLiteral("selected"), true}},
                                     QSize(760, 102));
        QVERIFY(row);
        QQuickWindow window;
        window.resize(760, 102);
        row->setParentItem(window.contentItem());
        window.show();
        QTest::qWait(60);
        QVERIFY(accessibleText(row, QAccessible::Name).contains(QStringLiteral("Slack")));
        QVERIFY(accessibleText(row, QAccessible::Name).contains(QStringLiteral("retried")));
        QCOMPARE(accessibleText(row, QAccessible::Description), QStringLiteral("Slack · Voice edit"));
        auto *time = findItem(row, QStringLiteral("historyRowTime"));
        QVERIFY(time);
        QCOMPARE(textOf(time), QStringLiteral("9:05\u202fAM"));
        QCOMPARE(time->property("font").value<QFont>().pixelSize(), 13);
        auto *badge = findItem(row, QStringLiteral("historyRowBadge"));
        QVERIFY(badge && badge->isVisible());
        auto *retried = findItem(row, QStringLiteral("historyRowRetriedPill"));
        QVERIFY(retried && retried->isVisible());
        auto *rowText = findItem(row, QStringLiteral("historyRowText"));
        QVERIFY(rowText);
        QCOMPARE(textOf(rowText), QStringLiteral("Hello formatted"));
        QCOMPARE(rowText->property("font").value<QFont>().pixelSize(), 17);
        auto *copy = findItem(row, QStringLiteral("historyRowCopyButton"));
        QVERIFY(copy && copy->isVisible());
        auto *failed = findItem(row, QStringLiteral("historyRowFailedMessage"));
        QVERIFY(failed);
        QVERIFY(!failed->isVisible());
        QSignalSpy clickSpy(row, SIGNAL(clicked(QString)));
        QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier, QPoint(200, 32));
        QCOMPARE(clickSpy.count(), 1);
        QCOMPARE(clickSpy.at(0).at(0).toString(), QStringLiteral("t1"));
        QSignalSpy copySpy(row, SIGNAL(copyRequested(QString)));
        QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier,
                          copy->mapToScene(QPointF(copy->width() / 2, copy->height() / 2)).toPoint());
        QCOMPARE(copySpy.count(), 1);

        row->setProperty("highlightTerms", QStringList{QStringLiteral("format")});
        QTest::qWait(20);
        QCOMPARE(textOf(rowText), QStringLiteral("Hello <b>format</b>ted"));
        row->setProperty("highlightTerms", QStringList{});

        QObject *menu = row->findChild<QObject *>(QStringLiteral("historyRowMenuPopup"));
        QVERIFY(menu);
        QVERIFY(!menu->property("visible").toBool());
        QTest::mouseClick(&window, Qt::RightButton, Qt::NoModifier, QPoint(200, 32));
        QTRY_VERIFY(menu->property("visible").toBool());
        QCOMPARE(clickSpy.count(), 1);
        QMetaObject::invokeMethod(menu, "close");
        QTRY_VERIFY(!menu->property("visible").toBool());

        row->setProperty("badgeKind", QStringLiteral("failed"));
        row->setProperty("showsFailedLine", true);
        row->setProperty("failedMessage", QStringLiteral("Kivi couldn’t finish this take."));
        row->setProperty("showsRetryButton", true);
        row->setProperty("offersCopy", false);
        row->setProperty("isFailed", true);
        QTest::qWait(30);
        QVERIFY(!rowText->isVisible());
        auto *retry = findItem(row, QStringLiteral("historyRowRetryButton"));
        QVERIFY(retry && retry->isVisible());
        auto *failedLine = findItem(row, QStringLiteral("historyRowFailedMessage"));
        QVERIFY(failedLine && failedLine->isVisible());
        QCOMPARE(textOf(failedLine), QStringLiteral("Kivi couldn’t finish this take."));
        QVERIFY(!copy->isVisible());
        row->setParentItem(nullptr);
        delete row;
    }

    void emptyPagerToastQml() {
        QTemporaryDir dir;
        Theme theme(dir.path());
        QQmlEngine engine;
        engine.rootContext()->setContextProperty(QStringLiteral("theme"), &theme);
        const QVariantMap firstRun{{QStringLiteral("kind"), QStringLiteral("firstRun")},
                                   {QStringLiteral("title"), QStringLiteral("Your takes land here")},
                                   {QStringLiteral("body"), QStringLiteral("Hold Ctrl+Alt+Space and talk in any app. Every take is saved here, ready to search, copy or fix.")},
                                   {QStringLiteral("primaryLabel"), QStringLiteral("Try your first take")},
                                   {QStringLiteral("isFirstRun"), true}};
        QQuickItem *empty = createItem(engine, QStringLiteral("qrc:/history/HistoryEmptyState.qml"),
                                       {{QStringLiteral("state"), firstRun}}, QSize(640, 220));
        QVERIFY(empty);
        QQuickWindow window;
        window.resize(640, 260);
        empty->setParentItem(window.contentItem());
        window.show();
        QTest::qWait(60);
        QCOMPARE(accessibleText(empty, QAccessible::Name), QStringLiteral("Your takes land here"));
        auto *title = findItem(empty, QStringLiteral("historyEmptyTitle"));
        QVERIFY(title);
        QCOMPARE(textOf(title), QStringLiteral("Your takes land here"));
        auto *primary = findItem(empty, QStringLiteral("historyEmptyPrimary"));
        QVERIFY(primary && primary->isVisible());
        QCOMPARE(textOf(primary), QStringLiteral("Try your first take"));
        QSignalSpy primarySpy(empty, SIGNAL(tryFirstTakeRequested()));
        QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier,
                          primary->mapToScene(QPointF(primary->width() / 2, primary->height() / 2)).toPoint());
        QCOMPARE(primarySpy.count(), 1);

        const QVariantMap failed{{QStringLiteral("kind"), QStringLiteral("loadFailed")},
                                 {QStringLiteral("title"), QStringLiteral("Couldn’t load History")},
                                 {QStringLiteral("showsRetry"), true}};
        empty->setProperty("state", failed);
        QTest::qWait(40);
        auto *retry = findItem(empty, QStringLiteral("historyEmptyRetry"));
        QVERIFY(retry && retry->isVisible());
        auto *clear = findItem(empty, QStringLiteral("historyEmptyClear"));
        QVERIFY(!clear->isVisible());
        QSignalSpy retrySpy(empty, SIGNAL(retryRequested()));
        QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier,
                          retry->mapToScene(QPointF(retry->width() / 2, retry->height() / 2)).toPoint());
        QCOMPARE(retrySpy.count(), 1);
        empty->setParentItem(nullptr);
        delete empty;

        QQuickItem *pager = createItem(engine, QStringLiteral("qrc:/history/HistoryPager.qml"),
                                       {{QStringLiteral("newer"), false},
                                        {QStringLiteral("loading"), true},
                                        {QStringLiteral("pageError"), QStringLiteral("Couldn’t load more takes.")}},
                                       QSize(360, 80));
        QVERIFY(pager);
        QQuickWindow pagerWindow;
        pagerWindow.resize(360, 80);
        pager->setParentItem(pagerWindow.contentItem());
        pagerWindow.show();
        QTest::qWait(40);
        auto *pagerButton = findItem(pager, QStringLiteral("historyPagerButton"));
        QVERIFY(pagerButton);
        QCOMPARE(textOf(pagerButton), QStringLiteral("Show more"));
        QVERIFY(!pagerButton->property("enabled").toBool());
        auto *pagerError = findItem(pager, QStringLiteral("historyPagerError"));
        QVERIFY(pagerError && pagerError->isVisible());
        QCOMPARE(textOf(pagerError), QStringLiteral("Couldn’t load more takes."));
        auto *pagerRetry = findItem(pager, QStringLiteral("historyPagerRetry"));
        QVERIFY(pagerRetry && pagerRetry->isVisible());
        QSignalSpy retrySpy2(pager, SIGNAL(retryRequested()));
        QTest::mouseClick(&pagerWindow, Qt::LeftButton, Qt::NoModifier,
                          pagerRetry->mapToScene(QPointF(pagerRetry->width() / 2, pagerRetry->height() / 2)).toPoint());
        QCOMPARE(retrySpy2.count(), 1);
        pager->setProperty("newer", true);
        pager->setProperty("loading", false);
        pager->setProperty("pageError", QString());
        QTest::qWait(20);
        QCOMPARE(textOf(pagerButton), QStringLiteral("Show newer"));
        QVERIFY(pagerButton->property("enabled").toBool());
        pager->setParentItem(nullptr);
        delete pager;

        QQuickItem *toast = createItem(engine, QStringLiteral("qrc:/history/HistoryUndoToast.qml"),
                                       {{QStringLiteral("message"), QStringLiteral("Take deleted")},
                                        {QStringLiteral("duration"), 30}},
                                       QSize(300, 48));
        QVERIFY(toast);
        QQuickWindow toastWindow;
        toastWindow.resize(300, 48);
        toast->setParentItem(toastWindow.contentItem());
        toastWindow.show();
        QTest::qWait(20);
        auto *toastLabel = findItem(toast, QStringLiteral("historyUndoToastText"));
        QVERIFY(toastLabel);
        QCOMPARE(textOf(toastLabel), QStringLiteral("Take deleted"));
        QSignalSpy undoSpy(toast, SIGNAL(undoRequested()));
        QTest::mouseClick(&toastWindow, Qt::LeftButton, Qt::NoModifier,
                          findItem(toast, QStringLiteral("historyUndoButton"))->mapToScene(QPointF(20, 16)).toPoint());
        QCOMPARE(undoSpy.count(), 1);
        toast->setParentItem(nullptr);
        delete toast;
    }

    void dateMenuUsesCalendar() {
        QTemporaryDir dir;
        Theme theme(dir.path());
        QQmlEngine engine;
        engine.rootContext()->setContextProperty(QStringLiteral("theme"), &theme);
        QQuickItem *bar = createItem(engine, QStringLiteral("qrc:/history/HistoryFilterBar.qml"),
                                     {{QStringLiteral("todayIso"), QStringLiteral("2026-12-25")}},
                                     QSize(860, 72));
        QVERIFY(bar);
        QQuickWindow window;
        window.resize(860, 420);
        bar->setParentItem(window.contentItem());
        window.show();
        QTest::qWait(40);
        auto *datePill = findItem(bar, QStringLiteral("historyDatePill"));
        QVERIFY(datePill);
        QObject *datesPopup = bar->findChild<QObject *>(QStringLiteral("historyDatesPopup"));
        QVERIFY(datesPopup);
        QVERIFY(QMetaObject::invokeMethod(datesPopup, "open"));
        QTest::qWait(40);
        auto *custom = bar->findChild<QQuickItem *>(QStringLiteral("historyDateCustom"));
        QVERIFY(custom && custom->isVisible());
        QCOMPARE(textOf(custom), QStringLiteral("Custom range"));
        QVERIFY(!bar->findChild<QObject *>(QStringLiteral("historyCustomApply")));
        QVERIFY(QMetaObject::invokeMethod(bar, "openCalendar"));
        QTest::qWait(40);
        auto *calendar = bar->findChild<QQuickItem *>(QStringLiteral("historyCalendar"));
        QVERIFY(calendar && calendar->isVisible());
        auto *status = bar->findChild<QQuickItem *>(QStringLiteral("historyCalendarStatus"));
        QVERIFY(status);
        QCOMPARE(textOf(status), QStringLiteral("Pick a start day"));
        auto *back = bar->findChild<QQuickItem *>(QStringLiteral("historyCalendarBack"));
        QVERIFY(back);
        QCOMPARE(textOf(back), QStringLiteral("Presets"));
        QVERIFY(QMetaObject::invokeMethod(back, "clicked"));
        QTest::qWait(30);
        QVERIFY(custom->isVisible());
        QVERIFY(!calendar->isVisible());
        QVERIFY(QMetaObject::invokeMethod(bar, "openCalendar"));
        QTest::qWait(30);
        QVERIFY(calendar->isVisible());
        QObject *dayRepeater = nullptr;
        const auto under = calendar->findChildren<QObject *>();
        for (QObject *child : under) {
            if (QString::fromLatin1(child->metaObject()->className()).contains(QStringLiteral("Repeater"))
                && child->property("count").toInt() > 7)
                dayRepeater = child;
        }
        QVERIFY(dayRepeater);
        QQuickItem *lead = nullptr;
        QVERIFY(QMetaObject::invokeMethod(dayRepeater, "itemAt", Q_RETURN_ARG(QQuickItem *, lead), Q_ARG(int, 0)));
        QVERIFY(lead && lead->isVisible());
        QCOMPARE(lead->property("dayIso").toString(), QString());
        QQuickItem *firstOfMonth = nullptr;
        QVERIFY(QMetaObject::invokeMethod(dayRepeater, "itemAt", Q_RETURN_ARG(QQuickItem *, firstOfMonth), Q_ARG(int, 2)));
        QVERIFY(firstOfMonth);
        QCOMPARE(firstOfMonth->property("dayIso").toString(), QStringLiteral("2026-12-01"));
        QCOMPARE(firstOfMonth->property("text").toString(), QStringLiteral("1"));
        QSignalSpy rangeSpy(bar, SIGNAL(customRangeApplied(QString,QString)));
        const auto pickDay = [dayRepeater](const QString &iso) {
            const int count = dayRepeater->property("count").toInt();
            for (int i = 0; i < count; ++i) {
                QQuickItem *day = nullptr;
                if (!QMetaObject::invokeMethod(dayRepeater, "itemAt", Q_RETURN_ARG(QQuickItem *, day), Q_ARG(int, i))
                    || !day)
                    continue;
                if (day->property("dayIso").toString() == iso && day->isVisible() && day->isEnabled())
                    return QMetaObject::invokeMethod(day, "clicked");
            }
            return false;
        };
        QVERIFY(pickDay(QStringLiteral("2026-12-03")));
        QCOMPARE(textOf(status), QStringLiteral("Dec 3 – pick an end day"));
        QVERIFY(pickDay(QStringLiteral("2026-12-07")));
        QTRY_COMPARE_WITH_TIMEOUT(rangeSpy.count(), 1, 1000);
        QCOMPARE(rangeSpy.at(0).at(0).toString(), QStringLiteral("2026-12-03"));
        QCOMPARE(rangeSpy.at(0).at(1).toString(), QStringLiteral("2026-12-07"));
        bar->setProperty("customStart", QStringLiteral("2026-12-03"));
        bar->setProperty("customEnd", QStringLiteral("2026-12-07"));
        QVERIFY(QMetaObject::invokeMethod(bar, "openCalendar"));
        QTest::qWait(30);
        QCOMPARE(textOf(status), QStringLiteral("Dec 3 – 7 · pick a new start day"));
        bar->setParentItem(nullptr);
        delete bar;

        QLocale::setDefault(QLocale(QLocale::English, QLocale::UnitedKingdom));
        QQmlEngine ukEngine;
        ukEngine.rootContext()->setContextProperty(QStringLiteral("theme"), &theme);
        QQuickItem *ukBar = createItem(ukEngine, QStringLiteral("qrc:/history/HistoryFilterBar.qml"),
                                       {{QStringLiteral("todayIso"), QStringLiteral("2026-12-25")},
                                        {QStringLiteral("customStart"), QStringLiteral("2026-12-03")},
                                        {QStringLiteral("customEnd"), QStringLiteral("2026-12-07")}},
                                       QSize(860, 72));
        QString ukStatus;
        if (ukBar) {
            QQuickWindow ukWindow;
            ukWindow.resize(860, 420);
            ukBar->setParentItem(ukWindow.contentItem());
            ukWindow.show();
            QTest::qWait(30);
            QMetaObject::invokeMethod(ukBar, "openCalendar");
            QTest::qWait(30);
            if (QQuickItem *ukLabel = ukBar->findChild<QQuickItem *>(QStringLiteral("historyCalendarStatus")))
                ukStatus = textOf(ukLabel);
            ukBar->setParentItem(nullptr);
            delete ukBar;
        }
        QLocale::setDefault(QLocale(QLocale::English, QLocale::UnitedStates));
        QVERIFY(ukBar);
        QCOMPARE(ukStatus, QStringLiteral("3 – 7 Dec · pick a new start day"));
    }

    void dateMenuCloseClearsCalendar() {
        QTemporaryDir dir;
        Theme theme(dir.path());
        QQmlEngine engine;
        engine.rootContext()->setContextProperty(QStringLiteral("theme"), &theme);
        QQuickItem *bar = createItem(engine, QStringLiteral("qrc:/history/HistoryFilterBar.qml"),
                                     {{QStringLiteral("todayIso"), QStringLiteral("2026-12-25")}},
                                     QSize(860, 72));
        QVERIFY(bar);
        QQuickWindow window;
        window.resize(860, 420);
        bar->setParentItem(window.contentItem());
        window.show();
        QTest::qWait(40);
        auto *datePill = findItem(bar, QStringLiteral("historyDatePill"));
        QObject *datesPopup = bar->findChild<QObject *>(QStringLiteral("historyDatesPopup"));
        QVERIFY(datePill && datesPopup);
        QVERIFY(QMetaObject::invokeMethod(datesPopup, "open"));
        QTest::qWait(40);
        QVERIFY(QMetaObject::invokeMethod(bar, "openCalendar"));
        bar->setProperty("anchorIso", QStringLiteral("2026-12-03"));
        QCOMPARE(bar->property("showingCalendar").toBool(), true);

        QVERIFY(QMetaObject::invokeMethod(datePill, "clicked"));
        QTRY_COMPARE(datesPopup->property("opened").toBool(), false);
        QCOMPARE(bar->property("showingCalendar").toBool(), false);
        QCOMPARE(bar->property("anchorIso").toString(), QString());

        QVERIFY(QMetaObject::invokeMethod(datePill, "clicked"));
        QTRY_COMPARE(datesPopup->property("opened").toBool(), true);
        QCOMPARE(bar->property("showingCalendar").toBool(), false);
        QCOMPARE(bar->property("anchorIso").toString(), QString());
        auto *calendar = bar->findChild<QQuickItem *>(QStringLiteral("historyCalendar"));
        auto *custom = bar->findChild<QQuickItem *>(QStringLiteral("historyDateCustom"));
        QVERIFY(calendar && !calendar->isVisible());
        QVERIFY(custom && custom->isVisible());

        QVERIFY(QMetaObject::invokeMethod(bar, "openCalendar"));
        bar->setProperty("anchorIso", QStringLiteral("2026-12-04"));
        QCOMPARE(bar->property("showingCalendar").toBool(), true);
        QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier, QPoint(12, 400));
        QTRY_COMPARE(datesPopup->property("opened").toBool(), false);
        QCOMPARE(bar->property("showingCalendar").toBool(), false);
        QCOMPARE(bar->property("anchorIso").toString(), QString());

        QVERIFY(QMetaObject::invokeMethod(datesPopup, "open"));
        QTRY_COMPARE(datesPopup->property("opened").toBool(), true);
        QCOMPARE(bar->property("showingCalendar").toBool(), false);
        QVERIFY(custom->isVisible());
        bar->setParentItem(nullptr);
        delete bar;
    }

    void datePillClickLeavesMenuClosed() {
        QTemporaryDir dir;
        Theme theme(dir.path());
        QQmlEngine engine;
        engine.rootContext()->setContextProperty(QStringLiteral("theme"), &theme);
        QQuickItem *bar = createItem(engine, QStringLiteral("qrc:/history/HistoryFilterBar.qml"),
                                     {{QStringLiteral("todayIso"), QStringLiteral("2026-12-25")}},
                                     QSize(860, 72));
        QVERIFY(bar);
        QQuickWindow window;
        window.resize(860, 420);
        bar->setParentItem(window.contentItem());
        window.show();
        QTest::qWait(40);
        auto *datePill = findItem(bar, QStringLiteral("historyDatePill"));
        QObject *datesPopup = bar->findChild<QObject *>(QStringLiteral("historyDatesPopup"));
        QVERIFY(datePill && datesPopup);
        QVERIFY(QMetaObject::invokeMethod(datesPopup, "open"));
        QTRY_COMPARE(datesPopup->property("opened").toBool(), true);
        QVERIFY(QMetaObject::invokeMethod(bar, "openCalendar"));
        bar->setProperty("anchorIso", QStringLiteral("2026-12-03"));
        QCOMPARE(bar->property("showingCalendar").toBool(), true);
        QTRY_VERIFY(datePill->width() > 0 && datePill->height() > 0);

        const QPointF local(datePill->width() / 2.0, datePill->height() / 2.0);
        QVERIFY(datePill->contains(local));
        const QPoint center = datePill->mapToItem(window.contentItem(), local).toPoint();
        QSignalSpy clicked(datePill, SIGNAL(clicked()));
        QVERIFY(clicked.isValid());
        QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier, center);
        QCOMPARE(clicked.count(), 1);
        QTRY_COMPARE(datesPopup->property("opened").toBool(), false);
        QTest::qWait(500);
        QCOMPARE(datesPopup->property("opened").toBool(), false);
        QCOMPARE(datesPopup->property("visible").toBool(), false);
        QCOMPARE(bar->property("showingCalendar").toBool(), false);
        QCOMPARE(bar->property("anchorIso").toString(), QString());
        bar->setParentItem(nullptr);
        delete bar;
    }

    void customRangeRowShowsPillLabel() {
        QTemporaryDir dir;
        Theme theme(dir.path());
        QQmlEngine engine;
        engine.rootContext()->setContextProperty(QStringLiteral("theme"), &theme);
        QQuickItem *bar = createItem(engine, QStringLiteral("qrc:/history/HistoryFilterBar.qml"),
                                     {{QStringLiteral("todayIso"), QStringLiteral("2026-12-25")},
                                      {QStringLiteral("customStart"), QStringLiteral("2026-12-03")},
                                      {QStringLiteral("customEnd"), QStringLiteral("2026-12-07")},
                                      {QStringLiteral("datePillLabel"), QStringLiteral("Dec 3 – 7")}},
                                     QSize(860, 72));
        QVERIFY(bar);
        QQuickWindow window;
        window.resize(860, 420);
        bar->setParentItem(window.contentItem());
        window.show();
        QTest::qWait(40);
        QObject *datesPopup = bar->findChild<QObject *>(QStringLiteral("historyDatesPopup"));
        QVERIFY(datesPopup);
        QVERIFY(QMetaObject::invokeMethod(datesPopup, "open"));
        QTest::qWait(40);
        auto *custom = bar->findChild<QQuickItem *>(QStringLiteral("historyDateCustom"));
        QVERIFY(custom && custom->isVisible());
        QCOMPARE(textOf(custom), QStringLiteral("Custom range"));
        auto *caption = bar->findChild<QQuickItem *>(QStringLiteral("historyDateCustomCaption"));
        auto *chevron = bar->findChild<QQuickItem *>(QStringLiteral("historyDateCustomChevron"));
        QVERIFY(caption && caption->isVisible());
        QVERIFY(chevron && chevron->isVisible());
        QCOMPARE(textOf(caption), QStringLiteral("Dec 3 – 7"));
        QCOMPARE(caption->property("font").value<QFont>().pixelSize(), 13);
        QCOMPARE(caption->property("color").value<QColor>(),
                 theme.colors().value(QStringLiteral("accentText")).value<QColor>());
        QTRY_COMPARE(chevron->x() - (caption->x() + caption->width()), 8.0);

        bar->setProperty("datePillLabel", QStringLiteral("Today"));
        QTest::qWait(20);
        QVERIFY(!caption->isVisible());
        QVERIFY(chevron->isVisible());
        QCOMPARE(textOf(custom), QStringLiteral("Custom range"));
        bar->setProperty("datePillLabel", QStringLiteral("Dec 3 – 7"));
        bar->setProperty("customEnd", QString());
        QTest::qWait(20);
        QVERIFY(!caption->isVisible());
        bar->setParentItem(nullptr);
        delete bar;
    }

    void searchDownRequestsMove() {
        QTemporaryDir dir;
        Theme theme(dir.path());
        QQmlEngine engine;
        engine.rootContext()->setContextProperty(QStringLiteral("theme"), &theme);
        QQuickItem *bar = createItem(engine, QStringLiteral("qrc:/history/HistoryFilterBar.qml"), {},
                                     QSize(860, 72));
        QVERIFY(bar);
        QQuickWindow window;
        window.resize(860, 120);
        bar->setParentItem(window.contentItem());
        window.show();
        QTest::qWait(30);
        auto *search = findItem(bar, QStringLiteral("historySearch"));
        QVERIFY(search);
        search->forceActiveFocus();
        QSignalSpy move(bar, SIGNAL(searchMoveRequested()));
        QVERIFY(move.isValid());
        QTest::keyClick(&window, Qt::Key_Down);
        QCOMPARE(move.count(), 1);
        QTest::keyClick(&window, Qt::Key_Up);
        QCOMPARE(move.count(), 1);
        QTest::keyClick(&window, Qt::Key_Down, Qt::ControlModifier);
        QCOMPARE(move.count(), 1);
        bar->setParentItem(nullptr);
        delete bar;
    }

    void sheetKeysIdleForMenuAndList() {
        QTemporaryDir dir;
        Theme theme(dir.path());
        QQmlEngine engine;
        engine.rootContext()->setContextProperty(QStringLiteral("theme"), &theme);
        QQuickItem *bar = createItem(engine, QStringLiteral("qrc:/history/HistoryFilterBar.qml"),
                                     {{QStringLiteral("todayIso"), QStringLiteral("2026-12-25")}},
                                     QSize(860, 72));
        QQuickItem *pane = createItem(engine, QStringLiteral("qrc:/history/HistoryDetailPane.qml"), {},
                                      QSize(540, 200));
        QVERIFY(bar && pane);
        QQmlComponent listComponent(&engine);
        listComponent.setData("import QtQuick\nListView { objectName: \"historyList\"; focus: true }", QUrl());
        auto *list = qobject_cast<QQuickItem *>(listComponent.create());
        QVERIFY(list);
        QQuickWindow window;
        window.resize(860, 640);
        bar->setParentItem(window.contentItem());
        pane->setParentItem(window.contentItem());
        pane->setY(80);
        list->setParentItem(window.contentItem());
        list->setY(400);
        list->setWidth(400);
        list->setHeight(80);
        window.show();
        QTest::qWait(40);

        pane->forceActiveFocus();
        QSignalSpy previous(pane, SIGNAL(stepPrevious()));
        QSignalSpy next(pane, SIGNAL(stepNext()));
        QTest::keyClick(&window, Qt::Key_Up);
        QCOMPARE(previous.count(), 1);

        list->forceActiveFocus();
        QTRY_COMPARE(pane->property("listFocused").toBool(), true);
        QTest::keyClick(&window, Qt::Key_Up);
        QTest::keyClick(&window, Qt::Key_Down);
        QCOMPARE(previous.count(), 1);
        QCOMPARE(next.count(), 0);

        pane->forceActiveFocus();
        QTRY_COMPARE(pane->property("listFocused").toBool(), false);
        QObject *datesPopup = bar->findChild<QObject *>(QStringLiteral("historyDatesPopup"));
        QVERIFY(datesPopup);
        QVERIFY(QMetaObject::invokeMethod(datesPopup, "open"));
        QTRY_COMPARE(pane->property("pageKeysArmed").toBool(), false);
        QTest::keyClick(&window, Qt::Key_Up);
        QTest::keyClick(&window, Qt::Key_Down);
        QCOMPARE(previous.count(), 1);
        QCOMPARE(next.count(), 0);

        list->setParentItem(nullptr);
        pane->setParentItem(nullptr);
        bar->setParentItem(nullptr);
        delete list;
        delete pane;
        delete bar;
    }

    void calendarEscapeDismissesMenuNotSheet() {
        QTemporaryDir dir;
        Theme theme(dir.path());
        QQmlEngine engine;
        engine.rootContext()->setContextProperty(QStringLiteral("theme"), &theme);
        QQuickItem *bar = createItem(engine, QStringLiteral("qrc:/history/HistoryFilterBar.qml"),
                                     {{QStringLiteral("todayIso"), QStringLiteral("2026-12-25")}},
                                     QSize(860, 72));
        QQuickItem *pane = createItem(engine, QStringLiteral("qrc:/history/HistoryDetailPane.qml"), {},
                                      QSize(540, 200));
        QVERIFY(bar && pane);
        QQuickWindow window;
        window.resize(860, 640);
        bar->setParentItem(window.contentItem());
        pane->setParentItem(window.contentItem());
        pane->setY(80);
        window.show();
        QTest::qWait(40);
        pane->forceActiveFocus();
        QObject *datesPopup = bar->findChild<QObject *>(QStringLiteral("historyDatesPopup"));
        QVERIFY(datesPopup);
        QVERIFY(QMetaObject::invokeMethod(datesPopup, "open"));
        QTest::qWait(30);
        QVERIFY(QMetaObject::invokeMethod(bar, "openCalendar"));
        bar->setProperty("anchorIso", QStringLiteral("2026-12-03"));
        QSignalSpy closed(pane, SIGNAL(closeRequested()));
        QTest::keyClick(&window, Qt::Key_Escape);
        QTRY_COMPARE(datesPopup->property("opened").toBool(), false);
        QCOMPARE(closed.count(), 0);
        QCOMPARE(bar->property("showingCalendar").toBool(), false);
        QCOMPARE(bar->property("anchorIso").toString(), QString());
        pane->setParentItem(nullptr);
        bar->setParentItem(nullptr);
        delete pane;
        delete bar;
    }

    void detailPaneQml() {
        QTemporaryDir dir;
        Theme theme(dir.path());
        QQmlEngine engine;
        engine.rootContext()->setContextProperty(QStringLiteral("theme"), &theme);
        const QVariantMap detail{
            {QStringLiteral("appLabel"), QStringLiteral("Slack")},
            {QStringLiteral("letterText"), QStringLiteral("S")},
            {QStringLiteral("metadataLine"), QStringLiteral("Today, 9:05\u202fAM")},
            {QStringLiteral("retried"), true},
            {QStringLiteral("hasText"), true},
            {QStringLiteral("hasOriginal"), true},
            {QStringLiteral("showOriginal"), false},
            {QStringLiteral("formattedText"), QStringLiteral("Final text for the take")},
            {QStringLiteral("rawText"), QStringLiteral("Raw text for the take")},
            {QStringLiteral("displayText"), QStringLiteral("Final text for the take")},
            {QStringLiteral("copyTextShown"), QStringLiteral("Final text for the take")},
            {QStringLiteral("textSize"), 20.0},
            {QStringLiteral("textLineHeight"), 29.0},
            {QStringLiteral("downloadAvailable"), true},
            {QStringLiteral("downloadLabel"), QStringLiteral("Download audio")},
            {QStringLiteral("reportAvailable"), true},
            {QStringLiteral("copyOriginalAvailable"), true},
            {QStringLiteral("inlineNote"), QString()},
        };
        QQuickItem *pane = createItem(engine, QStringLiteral("qrc:/history/HistoryDetailPane.qml"),
                                      {{QStringLiteral("detail"), detail}}, QSize(540, 620));
        QVERIFY(pane);
        QQuickWindow window;
        window.resize(540, 620);
        pane->setParentItem(window.contentItem());
        window.show();
        QTest::qWait(80);
        auto *title = findItem(pane, QStringLiteral("historyDetailAppLabel"));
        QVERIFY(title);
        QCOMPARE(textOf(title), QStringLiteral("Slack"));
        auto *metadata = findItem(pane, QStringLiteral("historyDetailMetadata"));
        QVERIFY(metadata);
        QCOMPARE(textOf(metadata), QStringLiteral("Today, 9:05\u202fAM"));
        QCOMPARE(metadata->property("font").value<QFont>().pixelSize(), 13);
        QCOMPARE(title->property("font").value<QFont>().pixelSize(), 15);
        auto *retried = findItem(pane, QStringLiteral("historyDetailRetriedPill"));
        QVERIFY(retried && retried->isVisible());
        auto *body = findItem(pane, QStringLiteral("historyDetailText"));
        QVERIFY(body);
        QCOMPARE(textOf(body), QStringLiteral("Final text for the take"));
        QCOMPARE(body->property("font").value<QFont>().pixelSize(), 20);
        auto *originalSegment = findItem(pane, QStringLiteral("historyDetailOriginalSegment"));
        QVERIFY(originalSegment);
        QVERIFY(originalSegment->property("enabled").toBool());
        auto *finalSegment = findItem(pane, QStringLiteral("historyDetailFinalSegment"));
        QVERIFY(finalSegment);
        auto *copy = findItem(pane, QStringLiteral("historyDetailCopy"));
        QVERIFY(copy && copy->isVisible());
        QSignalSpy copySpy(pane, SIGNAL(copyRequested(bool)));
        QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier,
                          copy->mapToScene(QPointF(copy->width() / 2, copy->height() / 2)).toPoint());
        QCOMPARE(copySpy.count(), 1);
        QCOMPARE(copySpy.at(0).at(0).toBool(), false);
        QSignalSpy modeSpy(pane, SIGNAL(modeChanged(bool)));
        QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier,
                          originalSegment->mapToScene(QPointF(originalSegment->width() / 2, originalSegment->height() / 2)).toPoint());
        QCOMPARE(modeSpy.count(), 1);
        QVERIFY(modeSpy.at(0).at(0).toBool());
        QSignalSpy closeSpy(pane, SIGNAL(closeRequested()));
        auto *close = findItem(pane, QStringLiteral("historyDetailClose"));
        QVERIFY(close);
        QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier,
                          close->mapToScene(QPointF(close->width() / 2, close->height() / 2)).toPoint());
        QCOMPARE(closeSpy.count(), 1);
        QSignalSpy prevSpy(pane, SIGNAL(stepPrevious()));
        auto *prev = findItem(pane, QStringLiteral("historyDetailPrevious"));
        QVERIFY(prev && prev->isVisible());
        QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier,
                          prev->mapToScene(QPointF(prev->width() / 2, prev->height() / 2)).toPoint());
        QCOMPARE(prevSpy.count(), 1);

        QObject *more = pane->findChild<QObject *>(QStringLiteral("historyDetailMorePopup"));
        QVERIFY(more);
        QObject *deleteItem = pane->findChild<QObject *>(QStringLiteral("historySheetDelete"));
        QVERIFY(deleteItem);
        QSignalSpy deleteSpy(pane, SIGNAL(deleteRequested()));
        QVERIFY(QMetaObject::invokeMethod(deleteItem, "triggered"));
        QCOMPARE(deleteSpy.count(), 1);

        const QVariantMap noOriginal = detail;
        QVariantMap changed = noOriginal;
        changed.insert(QStringLiteral("hasOriginal"), false);
        changed.insert(QStringLiteral("originalNote"), QStringLiteral("Original not saved"));
        pane->setProperty("detail", changed);
        QTest::qWait(30);
        QVERIFY(!originalSegment->property("enabled").toBool());
        auto *note = findItem(pane, QStringLiteral("historyDetailOriginalNote"));
        QVERIFY(note && note->isVisible());
        QCOMPARE(textOf(note), QStringLiteral("Original not saved"));

        QVariantMap failed = detail;
        failed.insert(QStringLiteral("isFailed"), true);
        failed.insert(QStringLiteral("hasText"), false);
        failed.insert(QStringLiteral("failureTitle"), QStringLiteral("Kivi couldn’t finish this take"));
        failed.insert(QStringLiteral("failureMessage"), QStringLiteral("The network dropped before Kivi finished. Your audio is saved on this PC, so you can try again."));
        failed.insert(QStringLiteral("retryAvailable"), true);
        failed.insert(QStringLiteral("inlineNote"), QStringLiteral("Couldn’t open this take. Try again."));
        pane->setProperty("detail", failed);
        QTest::qWait(30);
        auto *failurePane = findItem(pane, QStringLiteral("historyDetailFailurePane"));
        QVERIFY(failurePane && failurePane->isVisible());
        auto *failureTitle = findItem(pane, QStringLiteral("historyDetailFailureTitle"));
        QVERIFY(failureTitle);
        QCOMPARE(textOf(failureTitle), QStringLiteral("Kivi couldn’t finish this take"));
        auto *retryButton = findItem(pane, QStringLiteral("historyDetailRetry"));
        QVERIFY(retryButton && retryButton->isVisible());
        auto *download = findItem(pane, QStringLiteral("historyDetailDownload"));
        QVERIFY(download && download->isVisible());
        auto *inlineNote = findItem(pane, QStringLiteral("historyDetailInlineNote"));
        QVERIFY(inlineNote && inlineNote->isVisible());
        QCOMPARE(textOf(inlineNote), QStringLiteral("Couldn’t open this take. Try again."));
        auto *textArea = findItem(pane, QStringLiteral("historyDetailTextArea"));
        QVERIFY(!textArea->isVisible());

        const QVariantMap conversation{
            {QStringLiteral("appLabel"), QStringLiteral("Slack")},
            {QStringLiteral("letterText"), QStringLiteral("S")},
            {QStringLiteral("metadataLine"), QStringLiteral("Today, 10:30\u202fAM")},
            {QStringLiteral("isConversation"), true},
            {QStringLiteral("isMuted"), false},
            {QStringLiteral("quotedAsk"), QStringLiteral("“What happened?”")},
            {QStringLiteral("replyText"), QStringLiteral("The reply text")},
            {QStringLiteral("outcomeText"), QString()},
            {QStringLiteral("reportAvailable"), true},
        };
        pane->setProperty("detail", conversation);
        QTest::qWait(30);
        auto *reply = findItem(pane, QStringLiteral("historyDetailReply"));
        QVERIFY(reply && reply->isVisible());
        QCOMPARE(textOf(reply), QStringLiteral("The reply text"));
        QCOMPARE(accessibleText(reply, QAccessible::Name), QStringLiteral("Kivi's reply"));
        auto *quoted = findItem(pane, QStringLiteral("historyDetailQuotedAsk"));
        QVERIFY(quoted && quoted->isVisible());
        QCOMPARE(textOf(quoted), QStringLiteral("“What happened?”"));
        auto *conv = findItem(pane, QStringLiteral("historyDetailConversation"));
        QVERIFY(conv && conv->isVisible());

        QVariantMap editDownload = detail;
        editDownload.insert(QStringLiteral("kind"), QStringLiteral("edit"));
        editDownload.insert(QStringLiteral("isFailed"), false);
        editDownload.insert(QStringLiteral("downloadAvailable"), true);
        pane->setProperty("detail", editDownload);
        QTest::qWait(20);
        QObject *sheetDownload = pane->findChild<QObject *>(QStringLiteral("historySheetDownload"));
        QVERIFY(sheetDownload);
        QVERIFY(!sheetDownload->property("offered").toBool());
        QVariantMap dictateDownload = editDownload;
        dictateDownload.insert(QStringLiteral("kind"), QStringLiteral("dictation"));
        pane->setProperty("detail", dictateDownload);
        QTest::qWait(20);
        QVERIFY(sheetDownload->property("offered").toBool());

        pane->setProperty("detail", detail);
        QTest::qWait(20);
        pane->forceActiveFocus();
        QSignalSpy keyMode(pane, SIGNAL(modeChanged(bool)));
        QSignalSpy keyPrev(pane, SIGNAL(stepPrevious()));
        QTest::keyClick(&window, Qt::Key_Left);
        QCOMPARE(keyMode.count(), 1);
        QVERIFY(keyMode.at(0).at(0).toBool());
        QTest::keyClick(&window, Qt::Key_Up);
        QCOMPARE(keyPrev.count(), 1);

        QQmlComponent fieldComponent(&engine);
        fieldComponent.setData("import QtQuick.Controls\nTextField { objectName: \"historyKeySteal\" }", QUrl());
        auto *field = qobject_cast<QQuickItem *>(fieldComponent.create());
        QVERIFY(field);
        field->setParentItem(window.contentItem());
        field->setWidth(120);
        field->forceActiveFocus();
        QTest::qWait(20);
        QTest::keyClick(&window, Qt::Key_Left);
        QCOMPARE(keyMode.count(), 1);
        QTest::keyClick(&window, Qt::Key_Up);
        QCOMPARE(keyPrev.count(), 1);
        QSignalSpy fieldEsc(pane, SIGNAL(closeRequested()));
        QTest::keyClick(&window, Qt::Key_Escape);
        QCOMPARE(fieldEsc.count(), 1);

        field->setParentItem(nullptr);
        delete field;
        pane->forceActiveFocus();
        auto *moreButton = findItem(pane, QStringLiteral("historyDetailMore"));
        QVERIFY(moreButton);
        QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier,
                          moreButton->mapToScene(QPointF(moreButton->width() / 2, moreButton->height() / 2)).toPoint());
        QTest::qWait(40);
        QSignalSpy escSpy(pane, SIGNAL(closeRequested()));
        QTest::keyClick(&window, Qt::Key_Escape);
        QCOMPARE(escSpy.count(), 0);

        pane->setParentItem(nullptr);
        delete pane;
    }

    void screenshotsRenderWhenRequested() {
        const QString dir = qEnvironmentVariable("KIVI_RENDER_DIR");
        if (dir.isEmpty())
            QSKIP("KIVI_RENDER_DIR not set");
        QDir().mkpath(dir + QStringLiteral("/history"));
        for (const QString &mode : {QStringLiteral("light"), QStringLiteral("dark")}) {
            QTemporaryDir themeDir;
            Theme theme(themeDir.path());
            theme.setAppearance(mode);
            QQmlEngine engine;
            engine.rootContext()->setContextProperty(QStringLiteral("theme"), &theme);

            auto grab = [&](QQuickItem *item, const QString &name, int width, int height,
                            const std::function<void()> &before = {}) {
                QQuickWindow window;
                window.resize(width, height);
                window.setColor(theme.background());
                QQuickItem *host = createThemedHost(engine, window.contentItem(), width, height);
                item->setParentItem(host);
                window.show();
                if (before)
                    before();
                QTest::qWait(80);
                const bool saved = window.grabWindow().save(QStringLiteral("%1/history/%2-%3.png").arg(dir, name, mode));
                item->setParentItem(nullptr);
                delete item;
                return saved;
            };

            const QVariantList apps{
                QVariantMap{{QStringLiteral("key"), QStringLiteral("slack")}, {QStringLiteral("label"), QStringLiteral("Slack")},
                            {QStringLiteral("count"), 4}, {QStringLiteral("selected"), true}},
                QVariantMap{{QStringLiteral("key"), QStringLiteral("chrome")}, {QStringLiteral("label"), QStringLiteral("Chrome")},
                            {QStringLiteral("count"), 2}, {QStringLiteral("selected"), false}},
            };
            const QVariantList kinds{
                QVariantMap{{QStringLiteral("key"), QStringLiteral("dictation")}, {QStringLiteral("label"), QStringLiteral("Dictation")},
                            {QStringLiteral("count"), 4}, {QStringLiteral("selected"), false}},
            };
            QQuickItem *bar = createItem(engine, QStringLiteral("qrc:/history/HistoryFilterBar.qml"),
                                         {{QStringLiteral("query"), QStringLiteral("report")},
                                          {QStringLiteral("filterActive"), true},
                                          {QStringLiteral("matchCount"), 3},
                                          {QStringLiteral("appPillLabel"), QStringLiteral("Slack")},
                                          {QStringLiteral("typePillLabel"), QStringLiteral("All types")},
                                          {QStringLiteral("datePillLabel"), QStringLiteral("Last 7 days")},
                                          {QStringLiteral("appOptions"), apps},
                                          {QStringLiteral("kindOptions"), kinds}},
                                         QSize(860, 72));
            QVERIFY(bar);
            QVERIFY(grab(bar, QStringLiteral("HistoryFilterBar"), 860, 72));

            QQuickItem *calendar = createItem(engine, QStringLiteral("qrc:/history/HistoryFilterBar.qml"),
                                              {{QStringLiteral("todayIso"), QStringLiteral("2026-12-25")},
                                               {QStringLiteral("customStart"), QStringLiteral("2026-12-03")},
                                               {QStringLiteral("customEnd"), QStringLiteral("2026-12-07")}},
                                              QSize(860, 72));
            QVERIFY(calendar);
            QVERIFY(grab(calendar, QStringLiteral("HistoryCalendar"), 860, 420, [&] {
                if (QObject *popup = calendar->findChild<QObject *>(QStringLiteral("historyDatesPopup")))
                    QMetaObject::invokeMethod(popup, "open");
                QMetaObject::invokeMethod(calendar, "openCalendar");
            }));

            QQuickItem *row = createItem(engine, QStringLiteral("qrc:/history/HistoryRow.qml"),
                                         {{QStringLiteral("takeId"), QStringLiteral("t1")},
                                          {QStringLiteral("appLabel"), QStringLiteral("Slack")},
                                          {QStringLiteral("letterText"), QStringLiteral("S")},
                                          {QStringLiteral("timeLabel"), QStringLiteral("9:05\u202fAM")},
                                          {QStringLiteral("badgeKind"), QStringLiteral("edit")},
                                          {QStringLiteral("badgeHelp"), QStringLiteral("Slack · Voice edit")},
                                          {QStringLiteral("retried"), true},
                                          {QStringLiteral("displayText"), QStringLiteral("Formatted text for the take")},
                                          {QStringLiteral("rowText"), QStringLiteral("Formatted text for the take")},
                                          {QStringLiteral("offersCopy"), true},
                                          {QStringLiteral("hasOriginal"), true},
                                          {QStringLiteral("canDownload"), true}},
                                         QSize(760, 102));
            QVERIFY(row);
            QVERIFY(grab(row, QStringLiteral("HistoryRow"), 760, 102));

            QQuickItem *failedRow = createItem(engine, QStringLiteral("qrc:/history/HistoryRow.qml"),
                                               {{QStringLiteral("takeId"), QStringLiteral("t2")},
                                                {QStringLiteral("appLabel"), QStringLiteral("Chrome")},
                                                {QStringLiteral("letterText"), QStringLiteral("C")},
                                                {QStringLiteral("timeLabel"), QStringLiteral("9:05\u202fAM")},
                                                {QStringLiteral("badgeKind"), QStringLiteral("failed")},
                                                {QStringLiteral("badgeHelp"), QStringLiteral("Chrome · Couldn’t finish")},
                                                {QStringLiteral("displayText"), QStringLiteral("Kivi couldn’t finish this take.")},
                                                {QStringLiteral("rowText"), QStringLiteral("Kivi couldn’t finish this take.")},
                                                {QStringLiteral("showsFailedLine"), true},
                                                {QStringLiteral("isFailed"), true},
                                                {QStringLiteral("failedMessage"), QStringLiteral("Kivi couldn’t finish this take.")},
                                                {QStringLiteral("showsRetryButton"), true}},
                                               QSize(760, 102));
            QVERIFY(failedRow);
            QVERIFY(grab(failedRow, QStringLiteral("HistoryRowFailed"), 760, 102));

            const QVariantMap firstRun{{QStringLiteral("kind"), QStringLiteral("firstRun")},
                                       {QStringLiteral("title"), QStringLiteral("Your takes land here")},
                                       {QStringLiteral("body"), QStringLiteral("Hold Ctrl+Alt+Space and talk in any app. Every take is saved here, ready to search, copy or fix.")},
                                       {QStringLiteral("primaryLabel"), QStringLiteral("Try your first take")},
                                       {QStringLiteral("isFirstRun"), true}};
            QQuickItem *empty = createItem(engine, QStringLiteral("qrc:/history/HistoryEmptyState.qml"),
                                           {{QStringLiteral("state"), firstRun}}, QSize(640, 200));
            QVERIFY(empty);
            QVERIFY(grab(empty, QStringLiteral("HistoryEmptyState"), 640, 200));

            QQuickItem *pager = createItem(engine, QStringLiteral("qrc:/history/HistoryPager.qml"),
                                           {{QStringLiteral("pageError"), QStringLiteral("Couldn’t load more takes.")}},
                                           QSize(360, 80));
            QVERIFY(pager);
            QVERIFY(grab(pager, QStringLiteral("HistoryPager"), 360, 80));

            QQuickItem *toast = createItem(engine, QStringLiteral("qrc:/history/HistoryUndoToast.qml"),
                                           {{QStringLiteral("message"), QStringLiteral("Take deleted")}}, QSize(300, 48));
            QVERIFY(toast);
            QVERIFY(grab(toast, QStringLiteral("HistoryUndoToast"), 300, 48));

            const QVariantMap detail{
                {QStringLiteral("appLabel"), QStringLiteral("Slack")},
                {QStringLiteral("letterText"), QStringLiteral("S")},
                {QStringLiteral("metadataLine"), QStringLiteral("Today, 9:05\u202fAM")},
                {QStringLiteral("retried"), true},
                {QStringLiteral("hasText"), true},
                {QStringLiteral("hasOriginal"), true},
                {QStringLiteral("showOriginal"), false},
                {QStringLiteral("rawText"), QStringLiteral("Raw text for the take")},
                {QStringLiteral("formattedText"), QStringLiteral("Formatted text for the take")},
                {QStringLiteral("displayText"), QStringLiteral("Formatted text for the take. This is what Kivi wrote.")},
                {QStringLiteral("copyTextShown"), QStringLiteral("Formatted text for the take. This is what Kivi wrote.")},
                {QStringLiteral("textSize"), 23.0},
                {QStringLiteral("textLineHeight"), 32.0},
                {QStringLiteral("downloadAvailable"), true},
                {QStringLiteral("downloadLabel"), QStringLiteral("Download audio")},
                {QStringLiteral("reportAvailable"), true},
                {QStringLiteral("copyOriginalAvailable"), true},
            };
            QQuickItem *pane = createItem(engine, QStringLiteral("qrc:/history/HistoryDetailPane.qml"),
                                          {{QStringLiteral("detail"), detail}}, QSize(540, 640));
            QVERIFY(pane);
            QVERIFY(grab(pane, QStringLiteral("HistoryDetailPane"), 540, 640));
        }
    }
};

QTEST_MAIN(HistoryFeatureTests)
#include "history_feature_tests.moc"
