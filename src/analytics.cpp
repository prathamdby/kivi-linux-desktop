#include "analytics.h"

#include <QHash>
#include <QLocale>

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

namespace Kivi {

namespace {

constexpr const char *kPalette[] = {"#602861", "#B9902E", "#3478F6", "#34C759", "#2C82C9"};

QString stringField(const QVariantMap &row, const char *primary, const char *fallback = nullptr) {
    const QVariant value = row.value(QLatin1String(primary));
    if (value.isValid())
        return value.toString();
    if (fallback != nullptr)
        return row.value(QLatin1String(fallback)).toString();
    return {};
}

bool isQualifyingTake(const AnalyticsTake &take) {
    if (take.mode.trimmed().compare(QLatin1String("edit"), Qt::CaseInsensitive) == 0)
        return false;
    const QString status = take.status.trimmed();
    if (status.compare(QLatin1String("failed"), Qt::CaseInsensitive) == 0
        || status.compare(QLatin1String("cancelled"), Qt::CaseInsensitive) == 0
        || status.compare(QLatin1String("canceled"), Qt::CaseInsensitive) == 0) {
        return false;
    }
    if (!take.error.trimmed().isEmpty())
        return false;
    return true;
}

qint64 takeDurationMs(const AnalyticsTake &take) {
    return take.durationMs > 0 ? take.durationMs : 0;
}

int wordsPerMinuteFor(int words, qint64 durationMs) {
    if (words <= 0 || durationMs <= 0)
        return 0;
    const double wpm = static_cast<double>(words) * 60000.0 / static_cast<double>(durationMs);
    if (!std::isfinite(wpm) || wpm <= 0.0)
        return 0;
    if (wpm >= static_cast<double>(std::numeric_limits<int>::max()))
        return std::numeric_limits<int>::max();
    return qRound(wpm);
}

QString appKeyFor(const AnalyticsTake &take) {
    const QString appName = take.appName.trimmed();
    return appName.isEmpty() ? QStringLiteral("unknown") : appName;
}

QString dayLabel(const QDate &date) {
    return QLocale::c().toString(date, QStringLiteral("MMM d")).toLower();
}

} // namespace

int analyticsWordCount(const QString &text) {
    int words = 0;
    bool inWord = false;
    for (const QChar ch : text) {
        if (ch.isSpace()) {
            inWord = false;
        } else if (!inWord) {
            inWord = true;
            ++words;
        }
    }
    return words;
}

int analyticsTakeWordCount(const AnalyticsTake &take) {
    if (!take.formattedText.trimmed().isEmpty())
        return analyticsWordCount(take.formattedText);
    return analyticsWordCount(take.rawText);
}

QString analyticsAppColor(const QString &app) {
    quint32 hash = 2166136261u;
    const QString lowered = app.toLower();
    for (const QChar ch : lowered) {
        hash ^= static_cast<quint32>(ch.unicode());
        hash *= 16777619u;
    }
    return QString::fromLatin1(kPalette[hash % (sizeof(kPalette) / sizeof(kPalette[0]))]);
}

AnalyticsTake analyticsTakeFromVariantMap(const QVariantMap &row) {
    AnalyticsTake take;
    take.id = stringField(row, "id");
    take.formattedText = stringField(row, "formatted_text", "formattedText");
    take.rawText = stringField(row, "raw_text", "rawText");

    const QVariant created = row.contains(QLatin1String("created_at"))
                                 ? row.value(QLatin1String("created_at"))
                                 : row.value(QLatin1String("createdAt"));
    if (created.metaType().id() == QMetaType::QDateTime) {
        take.createdAt = created.toDateTime();
    } else if (created.isValid()) {
        const QString text = created.toString();
        take.createdAt = QDateTime::fromString(text, Qt::ISODateWithMs);
        if (!take.createdAt.isValid())
            take.createdAt = QDateTime::fromString(text, Qt::ISODate);
    }

    const QString mode = stringField(row, "mode");
    take.mode = mode.isEmpty() ? QStringLiteral("dictate") : mode;
    const QString status = stringField(row, "status");
    take.status = status.isEmpty() ? QStringLiteral("complete") : status;

    take.appName = stringField(row, "app_name", "appName");
    take.appClass = stringField(row, "app_class", "appClass");
    take.error = stringField(row, "error");

    const QVariant duration = row.contains(QLatin1String("duration_ms"))
                                  ? row.value(QLatin1String("duration_ms"))
                                  : row.value(QLatin1String("durationMs"));
    if (duration.isValid())
        take.durationMs = duration.toLongLong();
    return take;
}

QVector<AnalyticsTake> analyticsTakesFromVariantList(const QVariantList &rows) {
    QVector<AnalyticsTake> takes;
    takes.reserve(rows.size());
    for (const QVariant &row : rows) {
        if (row.canConvert<QVariantMap>())
            takes.append(analyticsTakeFromVariantMap(row.toMap()));
    }
    return takes;
}

QVector<AnalyticsDayBucket> buildAnalyticsDayBuckets(const QVector<AnalyticsTake> &takes,
                                                     const QDate &today) {
    if (!today.isValid())
        return {};

    const QDate start = today.addDays(-(kAnalyticsWindowDays - 1));
    QVector<AnalyticsDayBucket> buckets;
    buckets.reserve(kAnalyticsWindowDays);
    for (int i = 0; i < kAnalyticsWindowDays; ++i) {
        AnalyticsDayBucket bucket;
        bucket.date = start.addDays(i);
        bucket.label = dayLabel(bucket.date);
        buckets.append(bucket);
    }

    for (const AnalyticsTake &take : takes) {
        if (!isQualifyingTake(take) || !take.createdAt.isValid())
            continue;
        const QDate localDate = take.createdAt.toLocalTime().date();
        const qint64 offset = start.daysTo(localDate);
        if (offset < 0 || offset >= kAnalyticsWindowDays)
            continue;

        AnalyticsDayBucket &bucket = buckets[static_cast<qsizetype>(offset)];
        bucket.words += analyticsTakeWordCount(take);
        bucket.dictations += 1;
        bucket.spokenMs += takeDurationMs(take);
    }

    for (AnalyticsDayBucket &bucket : buckets) {
        bucket.spokenSeconds = static_cast<double>(bucket.spokenMs) / 1000.0;
        bucket.wordsPerMinute = wordsPerMinuteFor(bucket.words, bucket.spokenMs);
    }
    return buckets;
}

QVector<AnalyticsTopApp> buildAnalyticsTopApps(const QVector<AnalyticsTake> &takes, int topN) {
    if (topN <= 0)
        return {};

    struct AppAccumulator {
        QString name;
        int words = 0;
        int dictations = 0;
    };
    QHash<QString, AppAccumulator> byKey;
    for (const AnalyticsTake &take : takes) {
        if (!isQualifyingTake(take))
            continue;
        const QString name = appKeyFor(take);
        const QString key = name.toLower();
        auto it = byKey.find(key);
        if (it == byKey.end()) {
            AppAccumulator accumulator;
            accumulator.name = name;
            it = byKey.insert(key, accumulator);
        }
        it->words += analyticsTakeWordCount(take);
        it->dictations += 1;
    }

    QVector<AnalyticsTopApp> apps;
    apps.reserve(byKey.size());
    for (const AppAccumulator &accumulator : std::as_const(byKey)) {
        AnalyticsTopApp app;
        app.name = accumulator.name;
        app.words = accumulator.words;
        app.dictations = accumulator.dictations;
        app.color = analyticsAppColor(accumulator.name.toLower());
        apps.append(app);
    }

    std::sort(apps.begin(), apps.end(), [](const AnalyticsTopApp &a, const AnalyticsTopApp &b) {
        if (a.words != b.words)
            return a.words > b.words;
        if (a.dictations != b.dictations)
            return a.dictations > b.dictations;
        return a.name.compare(b.name, Qt::CaseInsensitive) < 0;
    });

    if (apps.size() > topN)
        apps.resize(topN);
    return apps;
}

AnalyticsSummary analyticsSummary(const QVector<AnalyticsTake> &takes, const QDate &today) {
    AnalyticsSummary summary;
    summary.days = buildAnalyticsDayBuckets(takes, today);
    summary.topApps = buildAnalyticsTopApps(takes);

    for (const AnalyticsDayBucket &day : summary.days) {
        summary.totalWords += day.words;
        summary.dictations += day.dictations;
        summary.spokenMs += day.spokenMs;
    }
    summary.spokenSeconds = static_cast<double>(summary.spokenMs) / 1000.0;
    summary.wordsPerMinute = wordsPerMinuteFor(summary.totalWords, summary.spokenMs);

    for (const AnalyticsTake &take : takes) {
        if (!isQualifyingTake(take))
            continue;
        summary.allTimeWords += analyticsTakeWordCount(take);
        summary.allTimeDictations += 1;
        summary.allTimeSpokenMs += takeDurationMs(take);
    }

    summary.unlockThreshold = kAnalyticsUnlockCaptures;
    summary.unlockRemaining = std::max(0, kAnalyticsUnlockCaptures - summary.allTimeDictations);
    summary.chartsUnlocked = summary.allTimeDictations >= kAnalyticsUnlockCaptures;
    return summary;
}

QVariantMap analyticsSummaryToVariantMap(const AnalyticsSummary &summary) {
    QVariantMap map;
    map.insert(QStringLiteral("totalWords"), summary.totalWords);
    map.insert(QStringLiteral("dictations"), summary.dictations);
    map.insert(QStringLiteral("spokenMs"), summary.spokenMs);
    map.insert(QStringLiteral("spokenSeconds"), summary.spokenSeconds);
    map.insert(QStringLiteral("wordsPerMinute"), summary.wordsPerMinute);
    map.insert(QStringLiteral("allTimeWords"), summary.allTimeWords);
    map.insert(QStringLiteral("allTimeDictations"), summary.allTimeDictations);
    map.insert(QStringLiteral("allTimeSpokenMs"), summary.allTimeSpokenMs);
    map.insert(QStringLiteral("unlockThreshold"), summary.unlockThreshold);
    map.insert(QStringLiteral("unlockRemaining"), summary.unlockRemaining);
    map.insert(QStringLiteral("chartsUnlocked"), summary.chartsUnlocked);
    map.insert(QStringLiteral("days"), analyticsDayBucketsToVariantList(summary.days));
    map.insert(QStringLiteral("topApps"), analyticsTopAppsToVariantList(summary.topApps));
    return map;
}

QVariantList analyticsDayBucketsToVariantList(const QVector<AnalyticsDayBucket> &days) {
    QVariantList list;
    list.reserve(days.size());
    for (const AnalyticsDayBucket &day : days) {
        QVariantMap map;
        map.insert(QStringLiteral("date"), day.date.toString(Qt::ISODate));
        map.insert(QStringLiteral("label"), day.label);
        map.insert(QStringLiteral("words"), day.words);
        map.insert(QStringLiteral("dictations"), day.dictations);
        map.insert(QStringLiteral("spokenMs"), day.spokenMs);
        map.insert(QStringLiteral("spokenSeconds"), day.spokenSeconds);
        map.insert(QStringLiteral("wordsPerMinute"), day.wordsPerMinute);
        list.append(map);
    }
    return list;
}

QVariantList analyticsTopAppsToVariantList(const QVector<AnalyticsTopApp> &apps) {
    QVariantList list;
    list.reserve(apps.size());
    for (const AnalyticsTopApp &app : apps) {
        QVariantMap map;
        map.insert(QStringLiteral("name"), app.name);
        map.insert(QStringLiteral("words"), app.words);
        map.insert(QStringLiteral("dictations"), app.dictations);
        map.insert(QStringLiteral("color"), app.color);
        list.append(map);
    }
    return list;
}

} // namespace Kivi
