#pragma once

#include <QDateTime>
#include <QList>
#include <QString>
#include <QStringList>
#include <QVariantMap>

namespace Kivi::Tray {

struct Take {
    QString id;
    QDateTime createdAt;
    QString mode;
    QString status;
    QString rawText;
    QString formattedText;
    QString appName;
    QString iconSource;

    bool operator==(const Take &other) const {
        return id == other.id && createdAt == other.createdAt && mode == other.mode && status == other.status
               && rawText == other.rawText && formattedText == other.formattedText && appName == other.appName
               && iconSource == other.iconSource;
    }
};

struct Clip {
    QString id;
    QDateTime createdAt;
    QString text;
    QString source;

    bool operator==(const Clip &other) const {
        return id == other.id && createdAt == other.createdAt && text == other.text && source == other.source;
    }
};

struct Recovered {
    QString takeId;
    QDateTime retriedAt;
    QString text;
    QString appName;
    QString iconSource;

    bool operator==(const Recovered &other) const {
        return takeId == other.takeId && retriedAt == other.retriedAt && text == other.text && appName == other.appName
               && iconSource == other.iconSource;
    }
};

struct FailedTake {
    QString id;
    QString rawText;
    QString formattedText;
    QString appName;
    QString iconSource;
    bool canRetry = false;
    bool hasSource = false;
    bool sourceKnown = false;

    bool operator==(const FailedTake &other) const {
        return id == other.id && rawText == other.rawText && formattedText == other.formattedText
               && appName == other.appName && iconSource == other.iconSource && canRetry == other.canRetry
               && hasSource == other.hasSource && sourceKnown == other.sourceKnown;
    }
};

struct Recovery {
    bool busy = false;
    int completed = 0;
    int total = 0;
    int recovered = 0;
    int failed = 0;
    QString activeKey;
    QString message;

    bool operator==(const Recovery &other) const {
        return busy == other.busy && completed == other.completed && total == other.total
               && recovered == other.recovered && failed == other.failed && activeKey == other.activeKey
               && message == other.message;
    }
};

struct Row {
    QString key;
    QString text;
    QString preview;
    QString app;
    QString iconSource;
    bool retried = false;
    bool empty = false;
    bool unrecoverable = false;
    bool canRetry = false;
    bool retrying = false;
};

struct RecentSources {
    QList<Take> takes;
    QList<Clip> clipboard;
    QList<Recovered> recovered;
    QList<FailedTake> failed;
};

QList<Row> recentRows(const RecentSources &sources, const QString &query);
QList<Row> failedRows(const QList<FailedTake> &failed, int limit, const Recovery &progress);
int retryableCount(const QList<FailedTake> &failed);
QString recoveryStatus(const Recovery &progress, int retryable);
QStringList focusKeys(const QList<Row> &recent, const QList<Row> &failed, bool busy, bool showMore);

// The service's JSON and the popover's properties. Nowhere else uses a map.
Take takeFromMap(const QVariantMap &map);
Clip clipFromMap(const QVariantMap &map);
Recovered recoveredFromMap(const QVariantMap &map);
FailedTake failedFromMap(const QVariantMap &map);
Recovery recoveryFromMap(const QVariantMap &map);
QVariantMap rowToMap(const Row &row);
QVariantList rowsToMaps(const QList<Row> &rows);

} // namespace Kivi::Tray
