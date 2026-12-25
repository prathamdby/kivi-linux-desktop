#include "ui/tray/tray_rows.h"

#include <QCoreApplication>

#include "ui/tray/tray_search.h"

#include <QSet>

#include <algorithm>

using namespace Qt::StringLiterals;

namespace kivi::ui {

namespace {

constexpr int kRecentLimit = 4;
constexpr int kSearchLimit = 30;

QString selectedText(const Take &take) {
    return take.formattedText.trimmed().isEmpty() ? take.rawText : take.formattedText;
}

QString selectedText(const FailedTake &take) {
    return take.formattedText.trimmed().isEmpty() ? take.rawText : take.formattedText;
}

QString onOneLine(QString text) {
    return text.replace(u'\n', u' ').replace(u'\r', u' ');
}

bool isFinished(const Take &take) {
    const bool dictate = take.mode == u"dictate"_s || take.mode == u"edit"_s || take.mode == u"dictateEdit"_s;
    const bool unfinished = take.status == u"failed"_s || take.status == u"retried"_s || take.status == u"rawOnly"_s
                            || take.status == u"suspect"_s || take.status == u"audioPending"_s
                            || take.status == u"recovered"_s;
    return dictate && !unfinished;
}

QDateTime timeFrom(const QVariant &value) {
    if (value.canConvert<QDateTime>() && value.toDateTime().isValid())
        return value.toDateTime();
    return QDateTime::fromString(value.toString(), Qt::ISODateWithMs);
}

QString textOf(const QVariantMap &map, QLatin1String key) {
    return map.value(key).toString();
}

} // namespace

Take takeFromMap(const QVariantMap &map) {
    Take take;
    take.id = textOf(map, QLatin1String("id"));
    take.createdAt = timeFrom(map.value(QLatin1String("created_at")));
    take.mode = textOf(map, QLatin1String("mode"));
    take.status = textOf(map, QLatin1String("status"));
    take.rawText = textOf(map, QLatin1String("raw_text"));
    take.formattedText = textOf(map, QLatin1String("formatted_text"));
    take.appName = textOf(map, QLatin1String("app_name"));
    take.iconSource = textOf(map, QLatin1String("iconSource"));
    return take;
}

Clip clipFromMap(const QVariantMap &map) {
    Clip clip;
    clip.id = textOf(map, QLatin1String("id"));
    clip.createdAt = timeFrom(map.value(QLatin1String("createdAt")));
    clip.text = textOf(map, QLatin1String("text"));
    clip.source = textOf(map, QLatin1String("source"));
    return clip;
}

Recovered recoveredFromMap(const QVariantMap &map) {
    Recovered recovered;
    recovered.takeId = textOf(map, QLatin1String("takeId"));
    recovered.retriedAt = timeFrom(map.value(QLatin1String("retriedAt")));
    recovered.text = textOf(map, QLatin1String("text"));
    recovered.appName = textOf(map, QLatin1String("app_name"));
    recovered.iconSource = textOf(map, QLatin1String("iconSource"));
    return recovered;
}

FailedTake failedFromMap(const QVariantMap &map) {
    FailedTake failed;
    failed.id = textOf(map, QLatin1String("id"));
    failed.rawText = textOf(map, QLatin1String("raw_text"));
    failed.formattedText = textOf(map, QLatin1String("formatted_text"));
    failed.appName = textOf(map, QLatin1String("app_name"));
    failed.iconSource = textOf(map, QLatin1String("iconSource"));
    failed.canRetry = map.value(u"canRetry"_s).toBool();
    failed.sourceKnown = map.contains(u"hasSource"_s);
    failed.hasSource = map.value(u"hasSource"_s).toBool();
    return failed;
}

Recovery recoveryFromMap(const QVariantMap &map) {
    Recovery recovery;
    recovery.busy = map.value(u"busy"_s).toBool();
    recovery.completed = map.value(u"completed"_s).toInt();
    recovery.total = map.value(u"total"_s).toInt();
    recovery.recovered = map.value(u"recovered"_s).toInt();
    recovery.failed = map.value(u"failed"_s).toInt();
    recovery.activeKey = textOf(map, QLatin1String("activeKey"));
    recovery.message = textOf(map, QLatin1String("message"));
    return recovery;
}

QVariantMap rowToMap(const Row &row) {
    return {{u"key"_s, row.key},
            {u"text"_s, row.text},
            {u"preview"_s, row.preview},
            {u"app"_s, row.app},
            {u"iconSource"_s, row.iconSource},
            {u"retried"_s, row.retried},
            {u"empty"_s, row.empty},
            {u"unrecoverable"_s, row.unrecoverable},
            {u"canRetry"_s, row.canRetry},
            {u"retrying"_s, row.retrying}};
}

QVariantList rowsToMaps(const QList<Row> &rows) {
    QVariantList maps;
    for (const Row &row : rows)
        maps.append(rowToMap(row));
    return maps;
}

QList<Row> recentRows(const RecentSources &sources, const QString &query) {
    const bool searching = !query.isEmpty();
    const QStringList words = searchWords(query);
    const QString phrase = foldForSearch(query);
    struct Candidate {
        qint64 at = 0;
        Row row;
    };
    QList<Candidate> candidates;
    QSet<QString> shownElsewhere;

    if (!searching) {
        for (const FailedTake &failed : sources.failed)
            shownElsewhere.insert(failed.id);
        for (const Recovered &recovered : sources.recovered) {
            shownElsewhere.insert(recovered.takeId);
            Row row;
            row.key = recovered.takeId;
            row.text = recovered.text;
            row.app = recovered.appName;
            row.iconSource = recovered.iconSource;
            row.retried = true;
            candidates.append({recovered.retriedAt.toMSecsSinceEpoch(), row});
        }
    }

    for (const Take &take : sources.takes) {
        if (!isFinished(take) || shownElsewhere.contains(take.id))
            continue;
        if (searching && !everyWordIn(words, take.formattedText, take.rawText))
            continue;
        Row row;
        row.key = take.id;
        row.text = selectedText(take);
        row.app = take.appName;
        row.iconSource = take.iconSource;
        candidates.append({take.createdAt.toMSecsSinceEpoch(), row});
    }

    for (const Clip &clip : sources.clipboard) {
        if (clip.source == u"kivi"_s)
            continue;
        if (searching && !foldForSearch(clip.text).contains(phrase))
            continue;
        Row row;
        row.key = clip.id;
        row.text = clip.text;
        row.app = QCoreApplication::translate("Kivi", "clipboard");
        candidates.append({clip.createdAt.toMSecsSinceEpoch(), row});
    }

    std::stable_sort(candidates.begin(), candidates.end(),
                     [](const Candidate &left, const Candidate &right) { return left.at > right.at; });

    QList<Row> rows;
    const int limit = std::min<int>(candidates.size(), searching ? kSearchLimit : kRecentLimit);
    for (int i = 0; i < limit; ++i) {
        Row row = candidates.at(i).row;
        if (row.text.trimmed().isEmpty())
            continue;
        row.preview = onOneLine(row.text);
        rows.append(row);
    }
    return rows;
}

QList<Row> failedRows(const QList<FailedTake> &failed, int limit, const Recovery &progress) {
    QList<Row> rows;
    const int count = std::min<int>(failed.size(), limit);
    for (int i = 0; i < count; ++i) {
        const FailedTake &take = failed.at(i);
        const QString text = selectedText(take);
        const bool empty = text.trimmed().isEmpty();
        const bool hasSource = take.sourceKnown ? take.hasSource : take.canRetry || !take.rawText.trimmed().isEmpty();
        Row row;
        row.key = take.id;
        row.text = text;
        row.preview = empty ? (empty && !hasSource
                                    ? QCoreApplication::translate("Kivi", "nothing captured · unrecoverable")
                                    : QCoreApplication::translate("Kivi", "no text yet"))
                            : onOneLine(text);
        row.app = take.appName;
        row.iconSource = take.iconSource;
        row.empty = empty;
        row.unrecoverable = empty && !hasSource;
        row.canRetry = take.canRetry;
        row.retrying = !progress.activeKey.isEmpty() && progress.activeKey == take.id;
        rows.append(row);
    }
    return rows;
}

int retryableCount(const QList<FailedTake> &failed) {
    return int(std::count_if(failed.begin(), failed.end(), [](const FailedTake &take) { return take.canRetry; }));
}

QString recoveryStatus(const Recovery &progress, int retryable) {
    QString status;
    if (progress.busy) {
        status = QCoreApplication::translate("Kivi", "retrying %1/%2…")
                     .arg(std::min(progress.completed + 1, progress.total))
                     .arg(progress.total);
    } else if (progress.total > 0) {
        status = QCoreApplication::translate("Kivi", "%1 recovered").arg(progress.recovered);
        if (progress.failed > 0)
            status += QCoreApplication::translate("Kivi", " · %1 still failed").arg(progress.failed);
    } else if (retryable == 0) {
        status = QCoreApplication::translate("Kivi", "no retry source");
    }
    if (progress.message.isEmpty())
        return status;
    return status.isEmpty() ? progress.message : status + u" · "_s + progress.message;
}

QStringList focusKeys(const QList<Row> &recent, const QList<Row> &failed, bool busy, bool showMore) {
    QStringList keys;
    for (const Row &row : recent)
        keys.append(row.key);
    for (const Row &row : failed) {
        if (!row.empty)
            keys.append(row.key);
        if (busy)
            continue;
        if (row.canRetry)
            keys.append(row.key + u":retry"_s);
        keys.append(row.key + u":dismiss"_s);
    }
    if (showMore)
        keys.append(u"failed:more"_s);
    return keys;
}

} // namespace kivi::ui
