#include "account/history_feature.h"

#include <QDate>
#include <QJsonArray>
#include <QLocale>
#include <QRegularExpression>
#include <QSet>
#include <QTextBoundaryFinder>
#include <QTime>

#include <algorithm>

namespace Kivi {

namespace {

QString foldApostrophesLower(const QString &value) {
    QString out = value;
    out.replace(QChar(0x2019), QLatin1Char('\''));
    out.replace(QChar(0x2018), QLatin1Char('\''));
    return out.toLower();
}

bool isFailedTake(const HistoryTake &take) {
    const QString &full = take.formattedText.trimmed().isEmpty() ? take.rawText : take.formattedText;
    return full.trimmed().isEmpty() || take.status == QLatin1String("audioPending");
}

bool clusterIsEdge(const QString &cluster) {
    for (const uint codePoint : cluster.toUcs4()) {
        if (!(QChar::isPunct(codePoint) || QChar::isSymbol(codePoint)))
            return false;
    }
    return true;
}

QString trimEnds(const QString &word) {
    QVector<QPair<int, int>> ranges;
    QTextBoundaryFinder finder(QTextBoundaryFinder::Grapheme, word);
    int start = 0;
    while (finder.toNextBoundary() != -1) {
        const int end = finder.position();
        ranges.append({start, end - start});
        start = end;
    }
    int first = 0;
    int last = ranges.size();
    while (first < last && clusterIsEdge(word.mid(ranges.at(first).first, ranges.at(first).second)))
        ++first;
    while (last > first && clusterIsEdge(word.mid(ranges.at(last - 1).first, ranges.at(last - 1).second)))
        --last;
    if (first >= last)
        return QString();
    const int begin = ranges.at(first).first;
    const int end = ranges.at(last - 1).first + ranges.at(last - 1).second;
    return word.mid(begin, end - begin);
}

int graphemeCount(const QString &word) {
    QTextBoundaryFinder finder(QTextBoundaryFinder::Grapheme, word);
    int count = 0;
    while (finder.toNextBoundary() != -1)
        ++count;
    return count;
}

const QSet<QString> &stopWords() {
    static const QSet<QString> words{
        QStringLiteral("a"), QStringLiteral("about"), QStringLiteral("an"), QStringLiteral("and"),
        QStringLiteral("are"), QStringLiteral("at"), QStringLiteral("be"), QStringLiteral("did"),
        QStringLiteral("do"), QStringLiteral("does"), QStringLiteral("find"), QStringLiteral("for"),
        QStringLiteral("from"), QStringLiteral("have"), QStringLiteral("how"), QStringLiteral("i"),
        QStringLiteral("in"), QStringLiteral("is"), QStringLiteral("it"), QStringLiteral("me"),
        QStringLiteral("my"), QStringLiteral("of"), QStringLiteral("on"), QStringLiteral("please"),
        QStringLiteral("show"), QStringLiteral("tell"), QStringLiteral("that"), QStringLiteral("the"),
        QStringLiteral("this"), QStringLiteral("to"), QStringLiteral("up"), QStringLiteral("was"),
        QStringLiteral("were"), QStringLiteral("what"), QStringLiteral("what's"), QStringLiteral("when"),
        QStringLiteral("where"), QStringLiteral("which"), QStringLiteral("who"), QStringLiteral("why"),
        QStringLiteral("with"), QStringLiteral("you"), QStringLiteral("your"),
    };
    return words;
}

QString collapseWhitespace(const QString &text) {
    QStringList parts = text.split(QRegularExpression(QStringLiteral("\\s+")), Qt::SkipEmptyParts);
    return parts.join(QLatin1Char(' '));
}

QDateTime localDateStartUtc(const QDate &date) {
    return QDateTime(date, QTime(0, 0), Qt::LocalTime).toUTC();
}

QString monthShort(const QDate &date) {
    return QLocale().monthName(date.month(), QLocale::ShortFormat);
}

QString monthLong(const QDate &date) {
    return QLocale().monthName(date.month(), QLocale::LongFormat);
}

QString weekdayLong(const QDate &date) {
    return QLocale().dayName(date.dayOfWeek(), QLocale::LongFormat);
}

bool dayFirstLocale() {
    const QString pattern = QLocale().dateFormat(QLocale::ShortFormat);
    return pattern.indexOf(QLatin1Char('d')) < pattern.indexOf(QLatin1Char('M'));
}

QString formatMonthDay(const QDate &date, bool withYear) {
    QString text;
    if (dayFirstLocale()) {
        text = QStringLiteral("%1 %2").arg(date.day()).arg(monthShort(date));
        if (withYear)
            text += QStringLiteral(" %1").arg(date.year());
    } else {
        text = QStringLiteral("%1 %2").arg(monthShort(date)).arg(date.day());
        if (withYear)
            text += QStringLiteral(", %1").arg(date.year());
    }
    return text;
}

} // namespace

HistoryTake historyTakeFromJson(const QJsonObject &object, bool isConversation) {
    HistoryTake take;
    take.id = object.value(QStringLiteral("id")).toString();
    take.appName = object.value(QStringLiteral("app_name")).toString(object.value(QStringLiteral("appName")).toString());
    take.appBundleId = object.value(QStringLiteral("app_class")).toString(object.value(QStringLiteral("appBundleId")).toString());
    take.mode = object.value(QStringLiteral("mode")).toString(QStringLiteral("dictation"));
    take.status = object.value(QStringLiteral("status")).toString(QStringLiteral("complete"));
    take.rawText = object.value(QStringLiteral("raw_text")).toString(object.value(QStringLiteral("rawText")).toString());
    take.formattedText = object.value(QStringLiteral("formatted_text")).toString(object.value(QStringLiteral("formattedText")).toString());
    const QString created = object.value(QStringLiteral("created_at")).toString(object.value(QStringLiteral("createdAt")).toString());
    take.createdAt = QDateTime::fromString(created, Qt::ISODateWithMs);
    if (!take.createdAt.isValid())
        take.createdAt = QDateTime::fromString(created, Qt::ISODate);
    if (take.createdAt.timeSpec() == Qt::LocalTime)
        take.createdAt = take.createdAt.toUTC();
    take.hasRetainedAudio = object.value(QStringLiteral("has_retained_audio")).toBool(false);
    take.incompleteAudio = object.value(QStringLiteral("incomplete_audio")).toBool(false);
    take.canRetry = object.value(QStringLiteral("can_retry")).toBool(false);
    take.isConversation = isConversation || object.value(QStringLiteral("is_conversation")).toBool(false);
    take.conversationKind = object.value(QStringLiteral("conversation_kind")).toString();
    take.conversationStatusText = object.value(QStringLiteral("outcome")).toString(object.value(QStringLiteral("conversation_status")).toString());
    take.conversationCopyText = object.value(QStringLiteral("reply")).toString(object.value(QStringLiteral("conversation_copy_text")).toString());
    take.conversationAsk = object.value(QStringLiteral("ask")).toString();
    take.conversationTitle = object.value(QStringLiteral("title")).toString();
    return take;
}

QVector<HistoryTake> historyTakesFromJson(const QJsonArray &array, bool conversations) {
    QVector<HistoryTake> takes;
    for (const QJsonValue &value : array)
        takes.append(historyTakeFromJson(value.toObject(), conversations));
    return takes;
}

bool HistoryFilter::isActive() const {
    const bool dated = time != HistoryTimeFilter::AllTime
                       && (time != HistoryTimeFilter::Custom || customRange.isValid());
    return !appKeys.isEmpty() || !kinds.isEmpty() || dated;
}

QString historyDayTitle(const QDate &dayLocal, const QDate &nowLocal) {
    if (dayLocal == nowLocal)
        return QStringLiteral("Today");
    if (dayLocal == nowLocal.addDays(-1))
        return QStringLiteral("Yesterday");
    if (dayLocal >= nowLocal.addDays(-6) && dayLocal < nowLocal)
        return weekdayLong(dayLocal);
    const bool thisYear = dayLocal.year() == nowLocal.year();
    if (dayFirstLocale()) {
        const QString title = QStringLiteral("%1 %2").arg(dayLocal.day()).arg(monthLong(dayLocal));
        return thisYear ? title : title + QStringLiteral(" %1").arg(dayLocal.year());
    }
    const QString title = QStringLiteral("%1 %2").arg(monthLong(dayLocal)).arg(dayLocal.day());
    return thisYear ? title : title + QStringLiteral(", %1").arg(dayLocal.year());
}

QString historyTimeLabel(const QDateTime &local) {
    int hour = local.time().hour() % 12;
    if (hour == 0)
        hour = 12;
    const QString minute = QStringLiteral("%1").arg(local.time().minute(), 2, 10, QLatin1Char('0'));
    return QStringLiteral("%1:%2\u202f%3").arg(hour).arg(minute).arg(local.time().hour() < 12 ? QStringLiteral("AM") : QStringLiteral("PM"));
}

QString historyMetadataLine(const QDateTime &createdUtc, const QDate &nowLocal) {
    const QDateTime local = createdUtc.toLocalTime();
    return historyDayTitle(local.date(), nowLocal) + QStringLiteral(", ") + historyTimeLabel(local);
}

QString historyMakeRowText(const QString &text) {
    if (text.isEmpty())
        return QString();
    QString working = text.size() > 5760 ? text.left(1440) : text;
    working.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    working.replace(QLatin1Char('\r'), QLatin1Char('\n'));
    working = working.trimmed();
    if (working.size() > kHistoryRowCharacters) {
        QString cut = working.left(kHistoryRowCharacters);
        const int last = std::max(cut.lastIndexOf(QLatin1Char(' ')), cut.lastIndexOf(QLatin1Char('\n')));
        if (last > 0)
            cut = cut.left(last);
        working = cut + QStringLiteral("…");
    }
    while (working.contains(QStringLiteral("\n\n\n")))
        working.replace(QStringLiteral("\n\n\n"), QStringLiteral("\n\n"));
    return working;
}

QString historyAppLabel(const HistoryTake &take) {
    const QString name = take.appName.trimmed();
    return name.isEmpty() ? QStringLiteral("Unknown app") : name;
}

QString historyAppKey(const HistoryTake &take) {
    const QString bundle = take.appBundleId.trimmed();
    if (!bundle.isEmpty())
        return bundle;
    const QString name = take.appName.trimmed();
    if (!name.isEmpty())
        return QStringLiteral("name:") + name.toLower();
    return QStringLiteral("__unknown__");
}

QString historyTakeKind(const HistoryTake &take) {
    if (take.isConversation)
        return QStringLiteral("hey_kivi");
    if (take.mode == QLatin1String("edit"))
        return QStringLiteral("edit");
    return QStringLiteral("dictation");
}

QString historyKindTitle(const QString &kind) {
    if (kind == QLatin1String("edit"))
        return QStringLiteral("Voice edit");
    if (kind == QLatin1String("hey_kivi"))
        return QStringLiteral("Hey Kivi");
    return QStringLiteral("Dictation");
}

QString historyFailedMessage(const HistoryTake &take, const HistoryRowState &state) {
    if (state.retrying)
        return QStringLiteral("Retrying…");
    if (state.retryFailed)
        return QStringLiteral("Still couldn’t finish. Check your internet, then try again.");
    if (!isFailedTake(take) || take.canRetry)
        return QStringLiteral("Kivi couldn’t finish this take.");
    if (!state.exportOnly)
        return QStringLiteral("Kivi couldn’t finish this take, and no audio was kept to try again.");
    return QStringLiteral("Kivi couldn’t finish this take, and its audio is incomplete, so it can only be exported.");
}

QString historyRowAutomationName(const HistoryRowView &row) {
    QStringList parts{row.appLabel, row.timeLabel};
    if (row.retried)
        parts.append(QStringLiteral("retried"));
    if (row.showsFailedLine)
        parts.append(row.failedMessage);
    else if (!row.rowText.isEmpty())
        parts.append(row.rowText.split(QLatin1Char('\n')).first());
    parts.removeAll(QString());
    return parts.join(QStringLiteral(", "));
}

QString historyCopyErrorText() {
    return QStringLiteral("Couldn’t copy. Try again.");
}

HistoryRowView historyRowView(const HistoryTake &take, const QDate &nowLocal, const HistoryRowState &state) {
    HistoryRowView view;
    view.id = take.id;
    view.isConversation = take.isConversation;
    view.kind = historyTakeKind(take);
    view.appLabel = historyAppLabel(take);
    view.letterText = view.appLabel.isEmpty() ? QStringLiteral("?")
                                              : view.appLabel.left(1).toUpper();
    const QDateTime local = take.createdAt.toLocalTime();
    view.timeLabel = historyTimeLabel(local);
    view.dayKey = local.date();
    view.dayTitle = historyDayTitle(view.dayKey, nowLocal);
    QString fullText;
    if (take.isConversation) {
        view.conversationMuted = take.conversationCopyText.isEmpty();
        fullText = view.conversationMuted
                       ? (take.conversationStatusText.isEmpty()
                              ? QStringLiteral("Kivi couldn’t finish this one.")
                              : take.conversationStatusText)
                       : take.conversationCopyText;
        QString ask = take.conversationAsk.trimmed().isEmpty() ? take.conversationTitle.trimmed()
                                                              : take.conversationAsk.trimmed();
        if (!ask.isEmpty() && collapseWhitespace(ask) != collapseWhitespace(fullText)) {
            ask.replace(QLatin1Char('\n'), QLatin1Char(' '));
            ask.replace(QLatin1Char('\r'), QLatin1Char(' '));
            view.quotedAsk = QStringLiteral("“%1”").arg(ask);
        }
        view.copyText = view.conversationMuted ? QString() : take.conversationCopyText;
        view.offersCopy = !view.conversationMuted && !view.copyText.isEmpty();
    } else {
        const QString formatted = take.formattedText;
        fullText = formatted.trimmed().isEmpty() ? take.rawText : formatted;
        const bool blank = fullText.trimmed().isEmpty();
        view.isFailed = blank || take.status == QLatin1String("audioPending");
        view.isUnfinished = !view.isFailed
                            && (take.status == QLatin1String("rawOnly")
                                || take.status == QLatin1String("recovered")
                                || take.status == QLatin1String("suspect"));
        view.hasOriginal = !take.rawText.trimmed().isEmpty()
                           && take.rawText.trimmed() != fullText.trimmed();
        view.copyText = blank ? QString() : fullText;
        view.offersCopy = !view.isFailed && !view.copyText.isEmpty();
        if (!view.hasOriginal) {
            view.originalNote = take.rawText.trimmed().isEmpty()
                                    ? QStringLiteral("Original not saved")
                                    : QStringLiteral("No changes");
        }
    }
    view.retried = !take.isConversation && take.status == QLatin1String("retried");
    view.rowText = historyMakeRowText(fullText);
    QString single = view.rowText;
    single.replace(QLatin1Char('\n'), QLatin1Char(' '));
    single.replace(QLatin1Char('\r'), QLatin1Char(' '));
    view.text = single.trimmed();
    if (view.text.isEmpty())
        view.displayText = take.status == QLatin1String("audioPending")
                               ? QStringLiteral("Kivi couldn’t finish this take.")
                               : QStringLiteral("(empty)");
    else
        view.displayText = view.text;

    const bool showsFailure = view.isFailed || view.isUnfinished;
    if (showsFailure) {
        view.badgeKind = QStringLiteral("failed");
        view.badgeLabel = QStringLiteral("Failed");
        view.badgeHelp = view.appLabel + QStringLiteral(" · Couldn’t finish");
    } else if (view.kind == QLatin1String("hey_kivi")) {
        view.badgeKind = QStringLiteral("hey_kivi");
        view.badgeLabel = QStringLiteral("Hey Kivi");
        view.badgeHelp = view.appLabel + QStringLiteral(" · Hey Kivi");
    } else if (view.kind == QLatin1String("edit")) {
        view.badgeKind = QStringLiteral("edit");
        view.badgeLabel = QStringLiteral("Voice edit");
        view.badgeHelp = view.appLabel + QStringLiteral(" · Voice edit");
    } else {
        view.badgeHelp = view.appLabel;
    }
    view.failedMessage = historyFailedMessage(take, state);
    view.showsFailedLine = view.isFailed || (view.isUnfinished && take.canRetry);
    view.showsRetryButton = view.showsFailedLine && take.canRetry && !state.retrying;
    view.automationName = historyRowAutomationName(view);
    return view;
}

QString historyTruncateQuery(const QString &query) {
    if (query.size() <= kHistoryMaxSearchChars)
        return query;
    return query.left(kHistoryMaxSearchChars);
}

QStringList historySearchWords(const QString &query) {
    const QString text = historyTruncateQuery(query).trimmed();
    if (text.isEmpty())
        return {};
    QString folded = text;
    for (int i = 0; i < folded.size(); ++i)
        if (folded.at(i) == QChar(0x2019))
            folded[i] = QLatin1Char('\'');
    const QStringList rawWords = folded.split(QRegularExpression(QStringLiteral("\\s+")), Qt::SkipEmptyParts);
    QStringList source;
    for (const QString &word : rawWords)
        source.append(word.toLower());
    QSet<QString> seen;
    QStringList list;
    for (const QString &word : source) {
        const QString trimmed = trimEnds(word);
        if (!trimmed.isEmpty() && !seen.contains(trimmed)) {
            seen.insert(trimmed);
            list.append(trimmed);
        }
    }
    if (list.isEmpty()) {
        for (const QString &word : source) {
            if (!seen.contains(word)) {
                seen.insert(word);
                list.append(word);
            }
        }
    }
    QStringList filtered;
    for (const QString &word : list) {
        if (graphemeCount(word) > 1 && !stopWords().contains(word))
            filtered.append(word);
    }
    const QStringList &chosen = filtered.isEmpty() ? list : filtered;
    if (chosen.size() <= 4)
        return chosen;
    QVector<QPair<int, int>> ranked;
    for (int i = 0; i < chosen.size(); ++i)
        ranked.append({graphemeCount(chosen.at(i)), i});
    std::stable_sort(ranked.begin(), ranked.end(), [](const auto &a, const auto &b) {
        if (a.first != b.first)
            return a.first > b.first;
        return a.second < b.second;
    });
    QSet<int> keep;
    for (int i = 0; i < 4 && i < ranked.size(); ++i)
        keep.insert(ranked.at(i).second);
    QStringList out;
    for (int i = 0; i < chosen.size(); ++i)
        if (keep.contains(i))
            out.append(chosen.at(i));
    return out;
}

QString historyFold(const QString &value) {
    return foldApostrophesLower(value);
}

bool historyTakeMatchesTerms(const HistoryTake &take, const QStringList &terms) {
    if (terms.isEmpty())
        return true;
    QString haystack = take.formattedText + QLatin1Char('\n') + take.rawText;
    if (take.isConversation)
        haystack += QLatin1Char('\n') + take.conversationCopyText + QLatin1Char('\n')
                    + take.conversationStatusText + QLatin1Char('\n') + take.conversationAsk;
    const QString folded = historyFold(haystack);
    for (const QString &term : terms) {
        if (!folded.contains(term.toLower()))
            return false;
    }
    return true;
}

QStringList historyHighlightTerms(const QString &query) {
    return historySearchWords(query);
}

QDateTime historyRangeStartUtc(const HistoryTimeFilter &filter, const QDate &nowLocal,
                               const HistoryDateRange &range, bool *hasInterval) {
    const QDate today = nowLocal.isValid() ? nowLocal : QDate::currentDate();
    QDate start;
    bool has = true;
    switch (filter) {
    case HistoryTimeFilter::Today:
        start = today;
        break;
    case HistoryTimeFilter::Yesterday:
        start = today.addDays(-1);
        break;
    case HistoryTimeFilter::Last7Days:
        start = today.addDays(-6);
        break;
    case HistoryTimeFilter::Last30Days:
        start = today.addDays(-29);
        break;
    case HistoryTimeFilter::Last90Days:
        start = today.addDays(-89);
        break;
    case HistoryTimeFilter::Custom:
        if (range.isValid()) {
            start = range.start;
        } else {
            has = false;
        }
        break;
    default:
        has = false;
        break;
    }
    if (hasInterval)
        *hasInterval = has;
    return has ? localDateStartUtc(start) : QDateTime();
}

QDateTime historyRangeEndUtc(const HistoryTimeFilter &filter, const QDate &nowLocal,
                             const HistoryDateRange &range, bool *hasInterval) {
    const QDate today = nowLocal.isValid() ? nowLocal : QDate::currentDate();
    QDate endExclusive;
    bool has = true;
    switch (filter) {
    case HistoryTimeFilter::Today:
        endExclusive = today.addDays(1);
        break;
    case HistoryTimeFilter::Yesterday:
        endExclusive = today;
        break;
    case HistoryTimeFilter::Last7Days:
        endExclusive = today.addDays(1);
        break;
    case HistoryTimeFilter::Last30Days:
        endExclusive = today.addDays(1);
        break;
    case HistoryTimeFilter::Last90Days:
        endExclusive = today.addDays(1);
        break;
    case HistoryTimeFilter::Custom:
        if (range.isValid()) {
            endExclusive = range.end.addDays(1);
        } else {
            has = false;
        }
        break;
    default:
        has = false;
        break;
    }
    if (hasInterval)
        *hasInterval = has;
    return has ? localDateStartUtc(endExclusive) : QDateTime();
}

bool historyTakeMatchesFilter(const HistoryTake &take, const HistoryFilter &filter, const QDate &nowLocal) {
    const QStringList terms = historySearchWords(filter.query);
    if (!terms.isEmpty() && !historyTakeMatchesTerms(take, terms))
        return false;
    if (!filter.appKeys.isEmpty() && !filter.appKeys.contains(historyAppKey(take)))
        return false;
    if (!filter.kinds.isEmpty() && !filter.kinds.contains(historyTakeKind(take)))
        return false;
    bool hasInterval = false;
    const QDateTime start = historyRangeStartUtc(filter.time, nowLocal, filter.customRange, &hasInterval);
    if (hasInterval) {
        const QDateTime end = historyRangeEndUtc(filter.time, nowLocal, filter.customRange, nullptr);
        const QDateTime created = take.createdAt.toUTC();
        if (created < start || created >= end)
            return false;
    }
    return true;
}

QVector<HistoryTake> historyFilterTakes(const QVector<HistoryTake> &takes, const HistoryFilter &filter,
                                        const QDate &nowLocal) {
    QVector<HistoryTake> out;
    for (const HistoryTake &take : takes)
        if (historyTakeMatchesFilter(take, filter, nowLocal))
            out.append(take);
    std::stable_sort(out.begin(), out.end(), [](const HistoryTake &a, const HistoryTake &b) {
        if (a.createdAt != b.createdAt)
            return a.createdAt > b.createdAt;
        return a.id > b.id;
    });
    return out;
}

HistoryFacets historyFilterFacets(const QVector<HistoryTake> &takes, const HistoryFilter &filter,
                                  const QDate &nowLocal) {
    HistoryFacets facets;
    facets.kindCounts.insert(QStringLiteral("dictation"), 0);
    facets.kindCounts.insert(QStringLiteral("edit"), 0);
    facets.kindCounts.insert(QStringLiteral("hey_kivi"), 0);

    QHash<QString, QString> labels;
    QHash<QString, int> appCounts;
    HistoryFilter noApps = filter;
    noApps.appKeys.clear();
    noApps.query.clear();
    for (const HistoryTake &take : takes) {
        if (!historyTakeMatchesFilter(take, noApps, nowLocal))
            continue;
        const QString key = historyAppKey(take);
        labels.insert(key, historyAppLabel(take));
        appCounts[key] += 1;
    }
    HistoryFilter noKinds = filter;
    noKinds.kinds.clear();
    noKinds.query.clear();
    for (const HistoryTake &take : takes) {
        if (!historyTakeMatchesFilter(take, noKinds, nowLocal))
            continue;
        facets.kindCounts[historyTakeKind(take)] += 1;
    }
    for (auto it = appCounts.begin(); it != appCounts.end(); ++it) {
        HistoryAppFacet facet;
        facet.key = it.key();
        facet.label = labels.value(it.key());
        facet.count = it.value();
        facets.apps.append(facet);
    }
    std::sort(facets.apps.begin(), facets.apps.end(), [](const HistoryAppFacet &a, const HistoryAppFacet &b) {
        if (a.count != b.count)
            return a.count > b.count;
        return a.label.compare(b.label, Qt::CaseInsensitive) < 0;
    });
    return facets;
}

QString historyRangeTitle(const QDate &start, const QDate &end, const QDate &nowLocal) {
    const bool includeYear = start.year() != nowLocal.year() || end.year() != nowLocal.year();
    const bool dayFirst = dayFirstLocale();
    if (start == end)
        return formatMonthDay(start, includeYear);
    if (!includeYear && start.year() == end.year() && start.month() == end.month()) {
        if (dayFirst)
            return QStringLiteral("%1 – %2 %3").arg(start.day()).arg(end.day()).arg(monthShort(end));
        return QStringLiteral("%1 %2 – %3").arg(monthShort(start)).arg(start.day()).arg(end.day());
    }
    return formatMonthDay(start, includeYear) + QStringLiteral(" – ") + formatMonthDay(end, includeYear);
}

QString historyTimeFilterTitle(HistoryTimeFilter filter, const HistoryDateRange &range, const QDate &nowLocal) {
    switch (filter) {
    case HistoryTimeFilter::Today:
        return QStringLiteral("Today");
    case HistoryTimeFilter::Yesterday:
        return QStringLiteral("Yesterday");
    case HistoryTimeFilter::Last7Days:
        return QStringLiteral("Last 7 days");
    case HistoryTimeFilter::Last30Days:
        return QStringLiteral("Last 30 days");
    case HistoryTimeFilter::Last90Days:
        return QStringLiteral("Last 90 days");
    case HistoryTimeFilter::Custom:
        if (range.isValid())
            return historyRangeTitle(range.start, range.end, nowLocal);
        break;
    case HistoryTimeFilter::AllTime:
        break;
    }
    return QStringLiteral("Any time");
}

QStringList historyTimePresetTitles() {
    return {QStringLiteral("Any time"), QStringLiteral("Today"), QStringLiteral("Yesterday"),
            QStringLiteral("Last 7 days"), QStringLiteral("Last 30 days"), QStringLiteral("Last 90 days")};
}

HistoryEmptyStateView historyEmptyState(const QString &kind, const QString &query, bool filtered,
                                        const QString &chord) {
    HistoryEmptyStateView view;
    view.kind = kind;
    if (kind == QLatin1String("search")) {
        view.title = QStringLiteral("No takes match “%1”").arg(query);
        view.subtitle = QStringLiteral("Try fewer words, or clear the filters.");
        view.showsGlyph = true;
        view.showsClear = filtered;
        view.isFirstRun = false;
        view.isMessage = true;
    } else if (kind == QLatin1String("filters")) {
        view.title = QStringLiteral("No takes match these filters");
        view.showsGlyph = true;
        view.showsClear = filtered;
        view.isMessage = true;
    } else if (kind == QLatin1String("range")) {
        view.title = QStringLiteral("No takes in this range");
        view.showsGlyph = true;
        view.showsClear = filtered;
        view.isMessage = true;
    } else if (kind == QLatin1String("loadFailed")) {
        view.title = QStringLiteral("Couldn’t load History");
        view.showsRetry = true;
        view.showsClear = false;
        view.isMessage = true;
    } else if (kind == QLatin1String("firstRun")) {
        view.title = QStringLiteral("Your takes land here");
        view.body = QStringLiteral("Hold %1 and talk in any app. Every take is saved here, ready to search, copy or fix.")
                        .arg(chord);
        view.primaryLabel = QStringLiteral("Try your first take");
        view.isFirstRun = true;
        view.isMessage = false;
    } else {
        view.kind = QStringLiteral("none");
        view.isMessage = false;
    }
    return view;
}

HistoryEmptyStateView historyEmptyStateFor(const QVector<HistoryTake> &takes, const HistoryFilter &filter,
                                           const QDate &nowLocal, bool loadFailed, const QString &chord) {
    const QString query = filter.query.trimmed();
    const bool appOrKind = !filter.appKeys.isEmpty() || !filter.kinds.isEmpty();
    const bool date = filter.time != HistoryTimeFilter::AllTime
                      && (filter.time != HistoryTimeFilter::Custom || filter.customRange.isValid());
    const bool filtered = appOrKind || date;
    if (loadFailed)
        return historyEmptyState(QStringLiteral("loadFailed"), query, filtered, chord);
    if (!historyFilterTakes(takes, filter, nowLocal).isEmpty())
        return historyEmptyState(QStringLiteral("none"), query, filtered, chord);
    if (!query.isEmpty())
        return historyEmptyState(QStringLiteral("search"), query, filtered, chord);
    if (appOrKind)
        return historyEmptyState(QStringLiteral("filters"), query, true, chord);
    if (date)
        return historyEmptyState(QStringLiteral("range"), query, true, chord);
    return historyEmptyState(QStringLiteral("firstRun"), query, false, chord);
}

QString historyPagerTitle(bool newer) {
    return newer ? QStringLiteral("Show newer") : QStringLiteral("Show more");
}

int historyResolvedOffset(int total, int fetchLimit, int page, int windowOffset, bool isRollingWindow) {
    if (fetchLimit <= 0)
        return 0;
    if (isRollingWindow) {
        if (windowOffset < total)
            return windowOffset;
        return std::max(0, total - std::min(fetchLimit, total));
    }
    const int pages = std::max(1, (total + fetchLimit - 1) / fetchLimit);
    return std::min(std::max(0, page), pages - 1) * fetchLimit;
}

int historyEarlierOffset(int currentOffset, int total, int windowSize, int pageSize) {
    return std::min(std::max(0, total - windowSize), std::max(0, currentOffset) + pageSize);
}

int historyNewerOffset(int currentOffset, int pageSize) {
    return std::max(0, currentOffset - pageSize);
}

bool historyCanLoadEarlier(int offset, int visibleCount, int total) {
    return std::max(0, offset) + std::max(0, visibleCount) < std::max(0, total);
}

bool historyCanLoadNewer(int offset) {
    return offset > 0;
}

HistoryDetailSize historyDetailSizeFor(const QString &text) {
    const int length = text.size();
    if (length <= 140)
        return {23.0, 32.0};
    if (length > 420)
        return {18.0, 28.0};
    return {20.0, 29.0};
}

bool historyDetailHasOriginal(const HistoryTake &take) {
    if (take.isConversation)
        return false;
    if (take.rawText.trimmed().isEmpty())
        return false;
    return take.rawText.trimmed() != take.formattedText.trimmed();
}

QString historyDetailOriginalNote(const HistoryTake &take) {
    if (historyDetailHasOriginal(take))
        return QString();
    if (!take.rawText.trimmed().isEmpty())
        return QStringLiteral("No changes");
    return QStringLiteral("Original not saved");
}

QString historyDetailFailureTitle(const HistoryTake &take, bool retryStillFailed) {
    Q_UNUSED(take);
    if (retryStillFailed)
        return QStringLiteral("Still couldn’t finish");
    return QStringLiteral("Kivi couldn’t finish this take");
}

QString historyDetailFailureMessage(const HistoryTake &take, bool retryAvailable, bool retryInFlight,
                                    bool retryStillFailed, bool exportOnly) {
    const bool retryable = retryAvailable || retryInFlight;
    if (retryable) {
        if (!retryStillFailed)
            return QStringLiteral("The network dropped before Kivi finished. Your audio is saved on this PC, so you can try again.");
        return QStringLiteral("Kivi still can’t reach the server. Check your internet, then try again. Your audio is safe on this PC.");
    }
    if (!exportOnly) {
        if (take.status == QLatin1String("complete") || take.status == QLatin1String("retried")
            || take.status == QLatin1String("suspect")) {
            return QStringLiteral("No words came through in this take, and no audio was kept to try again.");
        }
        return QStringLiteral("The connection dropped before any audio reached Kivi, so there is nothing to try again with.");
    }
    return QStringLiteral("Your audio is on this PC but is incomplete, so it can only be downloaded.");
}

QString historyDetailDownloadLabel(const HistoryTake &take) {
    return take.incompleteAudio ? QStringLiteral("Download incomplete audio") : QStringLiteral("Download audio");
}

QString historyDetailDownloadDescription(const HistoryTake &take) {
    return take.incompleteAudio ? QStringLiteral("Your audio is on this PC but is incomplete, so it can only be downloaded.")
                                : QStringLiteral("Save the kept recording as a WAV file");
}

QString historyDownloadDialogTitle(const HistoryTake &take) {
    return take.incompleteAudio ? QStringLiteral("Save incomplete Kivi recording")
                                : QStringLiteral("Save Kivi recording");
}

QString historySuggestedWavName(const HistoryTake &take) {
    QString id = take.id;
    id.remove(QLatin1Char('-'));
    id = id.left(8).toUpper();
    if (id.isEmpty())
        id = QStringLiteral("audio");
    return QStringLiteral("Kivi %1 %2.wav")
        .arg(take.incompleteAudio ? QStringLiteral("incomplete recording") : QStringLiteral("recording"), id);
}

QString historyDownloadMessage(int outcome) {
    if (outcome == 1)
        return QStringLiteral("Couldn’t save the recording. Try again.");
    if (outcome == 2)
        return QStringLiteral("That recording is no longer on this PC.");
    return QString();
}

QString historyDeleteNotice(bool conversation) {
    return conversation ? QStringLiteral("Conversation deleted") : QStringLiteral("Take deleted");
}

QString historyDeleteFailureNotice(bool conversation) {
    return conversation ? QStringLiteral("Couldn’t delete this conversation. Try again.")
                        : QStringLiteral("Couldn’t delete this take. Try again.");
}

QString historyOpenFailedNote() {
    return QStringLiteral("Couldn’t open this take. Try again.");
}

HistoryDetailView historyDetailView(const HistoryTake &take, const QDate &nowLocal, bool showOriginal) {
    HistoryDetailView view;
    view.id = take.id;
    view.kind = historyTakeKind(take);
    view.appLabel = historyAppLabel(take);
    view.letterText = view.appLabel.left(1).toUpper();
    const QDateTime local = take.createdAt.toLocalTime();
    view.dayTitle = historyDayTitle(local.date(), nowLocal);
    view.timeLabel = historyTimeLabel(local);
    view.metadataLine = view.dayTitle + QStringLiteral(", ") + view.timeLabel;
    view.isConversation = take.isConversation;
    view.retried = !take.isConversation && take.status == QLatin1String("retried");
    if (take.isConversation) {
        view.isMuted = take.conversationCopyText.isEmpty();
        const QString outcome = take.conversationStatusText.isEmpty()
                                    ? QStringLiteral("Kivi couldn’t finish this one.")
                                    : take.conversationStatusText;
        view.replyText = view.isMuted ? QString() : take.conversationCopyText;
        view.outcomeText = view.isMuted ? outcome : QString();
        QString ask = take.conversationAsk.trimmed().isEmpty() ? take.conversationTitle.trimmed()
                                                              : take.conversationAsk.trimmed();
        if (!ask.isEmpty() && collapseWhitespace(ask) != collapseWhitespace(view.isMuted ? outcome : take.conversationCopyText))
            view.quotedAsk = QStringLiteral("“%1”").arg(ask);
        view.hasText = !view.isMuted;
        view.displayText = view.isMuted ? outcome : take.conversationCopyText;
        view.copyTextShown = view.isMuted ? QString() : take.conversationCopyText;
        view.reportAvailable = !view.isMuted;
        view.textSize = 20.0;
        view.textLineHeight = 29.0;
        return view;
    }

    view.formattedText = take.formattedText;
    view.rawText = take.rawText;
    const QString full = take.formattedText.trimmed().isEmpty() ? take.rawText : take.formattedText;
    const bool blank = full.trimmed().isEmpty();
    view.isFailed = blank || take.status == QLatin1String("audioPending");
    view.isUnfinished = !view.isFailed
                        && (take.status == QLatin1String("rawOnly") || take.status == QLatin1String("recovered")
                            || take.status == QLatin1String("suspect"));
    view.hasText = !view.isFailed;
    view.hasOriginal = historyDetailHasOriginal(take);
    view.originalNote = historyDetailOriginalNote(take);
    view.showOriginal = showOriginal && view.hasOriginal;
    view.modeIndex = view.showOriginal ? 0 : 1;
    view.displayText = view.showOriginal ? take.rawText : view.formattedText;
    view.copyTextShown = view.displayText;
    const HistoryDetailSize size = historyDetailSizeFor(take.formattedText);
    view.textSize = size.size;
    view.textLineHeight = size.line;
    view.failureTitle = historyDetailFailureTitle(take, false);
    view.retryAvailable = take.canRetry;
    view.retryInFlight = false;
    view.retryStillFailed = false;
    const bool exportOnly = take.incompleteAudio && !take.canRetry;
    view.failureMessage = historyDetailFailureMessage(take, view.retryAvailable, false, false, exportOnly);
    view.downloadAvailable = take.hasRetainedAudio;
    view.downloadLabel = historyDetailDownloadLabel(take);
    view.downloadDescription = historyDetailDownloadDescription(take);
    view.reportAvailable = !view.isFailed;
    view.copyOriginalAvailable = view.hasOriginal;
    return view;
}

HistoryDetailView historyDetailWithOriginal(const HistoryDetailView &base, bool showOriginal) {
    HistoryDetailView view = base;
    view.showOriginal = showOriginal && base.hasOriginal;
    view.modeIndex = view.showOriginal ? 0 : 1;
    if (!base.isConversation) {
        view.displayText = view.showOriginal ? base.rawText : base.formattedText;
        view.copyTextShown = view.displayText;
    }
    return view;
}

bool HistoryCopyFeedback::copy(const QString &text, const std::function<bool(const QString &)> &writer, qint64 nowMs) {
    m_justCopied = false;
    const bool ok = writer && writer(text);
    m_hasCopyError = !ok;
    if (ok) {
        m_justCopied = true;
        m_copiedUntil = nowMs + kHistoryCopyFeedbackMs;
    }
    return ok;
}

void HistoryCopyFeedback::tick(qint64 nowMs) {
    if (m_justCopied && nowMs >= m_copiedUntil)
        m_justCopied = false;
}

QString HistoryCopyFeedback::copyError() const {
    return m_hasCopyError ? historyCopyErrorText() : QString();
}

void HistoryListModel::installFirstPage(const QVector<HistoryTake> &takes, int total, int offset) {
    m_takes = takes;
    m_total = std::max(0, total);
    m_offset = std::max(0, offset);
    m_pageError.clear();
}

bool HistoryListModel::appendPage(const QVector<HistoryTake> &takes, int total, int offset) {
    if (offset != m_offset + m_takes.size())
        return false;
    QSet<QString> existing;
    for (const HistoryTake &take : m_takes)
        existing.insert(take.id);
    for (const HistoryTake &take : takes) {
        if (!existing.contains(take.id)) {
            existing.insert(take.id);
            m_takes.append(take);
        }
    }
    m_total = std::max(0, total);
    m_pageError.clear();
    return true;
}

QVector<HistoryTake> HistoryListModel::filteredTakes(const QDate &nowLocal) const {
    return historyFilterTakes(m_takes, m_filter, nowLocal);
}

QVector<HistoryTake> HistoryListModel::visibleTakes(const QDate &nowLocal) const {
    QVector<HistoryTake> out;
    for (const HistoryTake &take : filteredTakes(nowLocal)) {
        if (!m_pendingDeletes.contains(take.id))
            out.append(take);
    }
    return out;
}

HistoryFacets HistoryListModel::facets(const QDate &nowLocal) const {
    return historyFilterFacets(m_takes, m_filter, nowLocal);
}

QStringList HistoryListModel::waitingDeleteIds() const {
    return m_waiting;
}

bool HistoryListModel::deleteTake(const QString &id, bool moveSelection) {
    const HistoryTake *found = nullptr;
    for (const HistoryTake &take : m_takes) {
        if (take.id == id) {
            found = &take;
            break;
        }
    }
    if (!found || m_pendingDeletes.contains(id))
        return false;
    const QDate today = QDate::currentDate();
    QStringList before;
    for (const HistoryTake &take : visibleTakes(today))
        before.append(take.id);
    if (!moveSelection)
        m_selectedId.clear();
    else if (m_selectedId == id)
        adjustSelection(id, before);
    m_pendingDeletes.append(id);
    m_pendingConversation.insert(id, found->isConversation);
    m_waiting.append(id);
    lastDeleteNotice = historyDeleteNotice(found->isConversation);
    return true;
}

bool HistoryListModel::undoDelete(const QString &id) {
    QString target = id;
    if (target.isEmpty()) {
        if (!m_waiting.isEmpty())
            target = m_waiting.last();
    }
    if (target.isEmpty() || !m_waiting.contains(target))
        return false;
    m_waiting.removeAll(target);
    m_pendingDeletes.removeAll(target);
    m_pendingConversation.remove(target);
    m_selectedId = target;
    return true;
}

bool HistoryListModel::startDeleteCommit(const QString &id) {
    if (!m_waiting.contains(id))
        return false;
    m_waiting.removeAll(id);
    return true;
}

QStringList HistoryListModel::flushPendingDeletes() {
    const QStringList waiting = m_waiting;
    m_waiting.clear();
    return waiting;
}

bool HistoryListModel::finishDelete(const QString &id, bool removedOnServer) {
    const bool wasPending = m_pendingDeletes.removeOne(id);
    m_waiting.removeAll(id);
    if (!wasPending)
        return false;
    const bool conversation = m_pendingConversation.take(id);
    for (int i = 0; i < m_takes.size(); ++i) {
        if (m_takes.at(i).id != id)
            continue;
        if (!removedOnServer) {
            lastDeleteError = historyDeleteFailureNotice(m_takes.at(i).isConversation);
            return false;
        }
        const QDate today = QDate::currentDate();
        QStringList before;
        for (const HistoryTake &take : visibleTakes(today))
            before.append(take.id);
        if (m_selectedId == id)
            adjustSelection(id, before);
        m_takes.removeAt(i);
        m_total = std::max(0, m_total - 1);
        return true;
    }
    if (!removedOnServer) {
        lastDeleteError = historyDeleteFailureNotice(conversation);
        return false;
    }
    return true;
}

void HistoryListModel::adjustSelection(const QString &id, const QStringList &before) {
    const int index = before.indexOf(id);
    QStringList after = before;
    if (index >= 0)
        after.removeAt(index);
    if (after.isEmpty()) {
        m_selectedId.clear();
        return;
    }
    const int next = std::max(0, std::min(index < 0 ? 0 : index, int(after.size()) - 1));
    m_selectedId = after.at(next);
}

} // namespace Kivi
