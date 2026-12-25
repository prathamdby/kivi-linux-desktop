#include "ui/tray/tray_rows.h"

#include "ui/tray/tray_search.h"

#include <QDateTime>
#include <QSet>

#include <algorithm>

namespace Kivi::Tray {

namespace {

constexpr int RecentLimit = 4;
constexpr int SearchLimit = 30;

QString string(const QVariantMap &map, QLatin1String key) {
    return map.value(key).toString();
}

QString selectedText(const QVariantMap &take) {
    const QString formatted = string(take, QLatin1String("formatted_text"));
    return formatted.trimmed().isEmpty() ? string(take, QLatin1String("raw_text")) : formatted;
}

QString onOneLine(QString text) {
    return text.replace(QLatin1Char('\n'), QLatin1Char(' ')).replace(QLatin1Char('\r'), QLatin1Char(' '));
}

QString failedKey(const QVariantMap &take) {
    return string(take, QLatin1String("id"));
}

struct Candidate {
    qint64 at = 0;
    QString key;
    QString text;
    QString app;
    QString iconSource;
    bool retried = false;
};

qint64 time(const QVariantMap &map, QLatin1String key) {
    return map.value(key).toDateTime().toMSecsSinceEpoch();
}

bool isFinishedTake(const QVariantMap &take) {
    static const QStringList modes{QStringLiteral("dictate"), QStringLiteral("edit"), QStringLiteral("dictateEdit")};
    static const QStringList unfinished{QStringLiteral("failed"),       QStringLiteral("retried"),
                                        QStringLiteral("rawOnly"),      QStringLiteral("suspect"),
                                        QStringLiteral("audioPending"), QStringLiteral("recovered")};
    return modes.contains(string(take, QLatin1String("mode")))
           && !unfinished.contains(string(take, QLatin1String("status")));
}

} // namespace

QVariantList recentRows(const RecentSources &sources, const QString &query) {
    const bool searching = !query.isEmpty();
    const QStringList words = searchWords(query);
    const QString phrase = foldForSearch(query);
    QList<Candidate> candidates;

    // A search looks through takes and the clipboard only.
    QSet<QString> shownElsewhere;
    if (!searching) {
        for (const QVariant &value : sources.failed)
            shownElsewhere.insert(failedKey(value.toMap()));
        for (const QVariant &value : sources.recovered) {
            const QVariantMap take = value.toMap();
            const QString id = string(take, QLatin1String("takeId"));
            shownElsewhere.insert(id);
            candidates.append({time(take, QLatin1String("retriedAt")), id, string(take, QLatin1String("text")),
                               string(take, QLatin1String("app_name")), string(take, QLatin1String("iconSource")),
                               true});
        }
    }

    for (const QVariant &value : sources.takes) {
        const QVariantMap take = value.toMap();
        const QString id = string(take, QLatin1String("id"));
        if (!isFinishedTake(take) || shownElsewhere.contains(id))
            continue;
        if (searching
            && !everyWordIn(words, string(take, QLatin1String("formatted_text")),
                            string(take, QLatin1String("raw_text"))))
            continue;
        candidates.append({time(take, QLatin1String("created_at")), id, selectedText(take),
                           string(take, QLatin1String("app_name")), string(take, QLatin1String("iconSource")),
                           false});
    }

    for (const QVariant &value : sources.clipboard) {
        const QVariantMap entry = value.toMap();
        const QString text = string(entry, QLatin1String("text"));
        // Kivi's own insertions are already there as takes.
        if (string(entry, QLatin1String("source")) == QLatin1String("kivi"))
            continue;
        if (searching && !foldForSearch(text).contains(phrase))
            continue;
        candidates.append({time(entry, QLatin1String("createdAt")), string(entry, QLatin1String("id")), text,
                           QStringLiteral("clipboard"), QString(), false});
    }

    std::stable_sort(candidates.begin(), candidates.end(),
                     [](const Candidate &left, const Candidate &right) { return left.at > right.at; });

    QVariantList rows;
    const int limit = std::min<int>(candidates.size(), searching ? SearchLimit : RecentLimit);
    for (int i = 0; i < limit; ++i) {
        const Candidate &row = candidates.at(i);
        if (row.text.trimmed().isEmpty())
            continue;
        rows.append(QVariantMap{{QStringLiteral("key"), row.key},
                                {QStringLiteral("text"), row.text},
                                {QStringLiteral("preview"), onOneLine(row.text)},
                                {QStringLiteral("app"), row.app},
                                {QStringLiteral("iconSource"), row.iconSource},
                                {QStringLiteral("retried"), row.retried}});
    }
    return rows;
}

QVariantList failedRows(const QVariantList &failed, int limit, const QVariantMap &progress) {
    const QString active = string(progress, QLatin1String("activeKey"));
    QVariantList rows;
    const int count = std::min<int>(failed.size(), limit);
    for (int i = 0; i < count; ++i) {
        const QVariantMap take = failed.at(i).toMap();
        const QString key = failedKey(take);
        const QString text = selectedText(take);
        const bool empty = text.trimmed().isEmpty();
        const bool canRetry = take.value(QStringLiteral("canRetry")).toBool();
        const bool hasSource = take.contains(QStringLiteral("hasSource"))
                                   ? take.value(QStringLiteral("hasSource")).toBool()
                                   : canRetry || !string(take, QLatin1String("raw_text")).trimmed().isEmpty();
        const bool unrecoverable = empty && !hasSource;
        const QString label = unrecoverable ? QStringLiteral("nothing captured · unrecoverable")
                                            : QStringLiteral("no text yet");
        rows.append(QVariantMap{{QStringLiteral("key"), key},
                                {QStringLiteral("text"), text},
                                {QStringLiteral("preview"), empty ? label : onOneLine(text)},
                                {QStringLiteral("app"), string(take, QLatin1String("app_name"))},
                                {QStringLiteral("iconSource"), string(take, QLatin1String("iconSource"))},
                                {QStringLiteral("empty"), empty},
                                {QStringLiteral("unrecoverable"), unrecoverable},
                                {QStringLiteral("canRetry"), canRetry},
                                {QStringLiteral("retrying"), !active.isEmpty() && active == key}});
    }
    return rows;
}

int retryableCount(const QVariantList &failed) {
    return int(std::count_if(failed.begin(), failed.end(), [](const QVariant &take) {
        return take.toMap().value(QStringLiteral("canRetry")).toBool();
    }));
}

QString recoveryStatus(const QVariantMap &progress, int retryable) {
    const int total = progress.value(QStringLiteral("total")).toInt();
    const int stillFailed = progress.value(QStringLiteral("failed")).toInt();
    QString status;
    if (progress.value(QStringLiteral("busy")).toBool()) {
        status = QStringLiteral("retrying %1/%2…")
                     .arg(std::min(progress.value(QStringLiteral("completed")).toInt() + 1, total))
                     .arg(total);
    } else if (total > 0) {
        status = QStringLiteral("%1 recovered").arg(progress.value(QStringLiteral("recovered")).toInt());
        if (stillFailed > 0)
            status += QStringLiteral(" · %1 still failed").arg(stillFailed);
    } else if (retryable == 0) {
        status = QStringLiteral("no retry source");
    }
    const QString message = string(progress, QLatin1String("message"));
    if (message.isEmpty())
        return status;
    return status.isEmpty() ? message : status + QStringLiteral(" · ") + message;
}

QStringList focusKeys(const QVariantList &recent, const QVariantList &failed, bool busy, bool showMore) {
    QStringList keys;
    for (const QVariant &row : recent)
        keys.append(row.toMap().value(QStringLiteral("key")).toString());
    for (const QVariant &value : failed) {
        const QVariantMap row = value.toMap();
        const QString key = row.value(QStringLiteral("key")).toString();
        if (!row.value(QStringLiteral("empty")).toBool())
            keys.append(key);
        if (busy)
            continue;
        if (row.value(QStringLiteral("canRetry")).toBool())
            keys.append(key + QStringLiteral(":retry"));
        keys.append(key + QStringLiteral(":dismiss"));
    }
    if (showMore)
        keys.append(QStringLiteral("failed:more"));
    return keys;
}

} // namespace Kivi::Tray
