#include "shortcutrules.h"

#include <QChar>
#include <QTextBoundaryFinder>

namespace Kivi {

namespace {

constexpr char16_t kLeftSingleCurlyQuote = 0x2018;
constexpr char16_t kRightSingleCurlyQuote = 0x2019;
constexpr char16_t kLeftDoubleCurlyQuote = 0x201C;
constexpr char16_t kRightDoubleCurlyQuote = 0x201D;

char32_t firstScalar(const QString &cluster) {
    if (cluster.isEmpty())
        return 0;
    const QChar first = cluster.at(0);
    if (first.isHighSurrogate() && cluster.size() >= 2 && cluster.at(1).isLowSurrogate())
        return QChar::surrogateToUcs4(first, cluster.at(1));
    return first.unicode();
}

bool isKeptCluster(const QString &cluster) {
    if (cluster == QLatin1String("'") || cluster == QLatin1String("\""))
        return true;
    return QChar::isLetterOrNumber(firstScalar(cluster));
}

QString mappedQuoteCluster(const QString &cluster) {
    if (cluster.size() == 1) {
        switch (cluster.at(0).unicode()) {
        case kLeftSingleCurlyQuote:
        case kRightSingleCurlyQuote:
            return QStringLiteral("'");
        case kLeftDoubleCurlyQuote:
        case kRightDoubleCurlyQuote:
            return QStringLiteral("\"");
        default:
            break;
        }
    }
    return cluster;
}

// Calls `fn(start, end)` for each grapheme cluster of `text` (UTF-16 indexes).
template <typename Fn>
void forEachGrapheme(const QString &text, Fn &&fn) {
    if (text.isEmpty())
        return;
    QTextBoundaryFinder finder(QTextBoundaryFinder::Grapheme, text);
    qsizetype start = 0;
    while (start < text.size()) {
        finder.setPosition(start);
        const qsizetype end = finder.toNextBoundary();
        if (end <= start || end > text.size())
            break;
        fn(start, end);
        start = end;
    }
}

} // namespace

QString normalizeShortcutTrigger(const QString &value) {
    if (value.isEmpty())
        return {};

    const QString lowered = value.toLower();
    QString normalized;
    normalized.reserve(lowered.size());
    bool pendingSpace = false;

    forEachGrapheme(lowered, [&lowered, &normalized, &pendingSpace](qsizetype start, qsizetype end) {
        const QString cluster = lowered.mid(start, end - start);
        const QString mapped = mappedQuoteCluster(cluster);
        if (isKeptCluster(mapped)) {
            if (pendingSpace && !normalized.isEmpty())
                normalized.append(QLatin1Char(' '));
            normalized.append(mapped);
            pendingSpace = false;
        } else {
            pendingSpace = true;
        }
    });

    return normalized;
}

int shortcutScalarCount(const QString &value) {
    int count = 0;
    for (qsizetype i = 0; i < value.size(); ++i) {
        const QChar ch = value.at(i);
        if (ch.isHighSurrogate() && i + 1 < value.size() && value.at(i + 1).isLowSurrogate())
            ++i;
        ++count;
    }
    return count;
}

QString truncateShortcutToScalars(const QString &value, int maxScalars) {
    if (maxScalars <= 0)
        return {};
    if (shortcutScalarCount(value) <= maxScalars)
        return value;

    QString result;
    int used = 0;
    bool full = false;
    forEachGrapheme(value, [&value, &result, &used, &full, maxScalars](qsizetype start, qsizetype end) {
        if (full)
            return;
        const QString cluster = value.mid(start, end - start);
        const int clusterScalars = shortcutScalarCount(cluster);
        if (used + clusterScalars > maxScalars) {
            full = true;
            return;
        }
        used += clusterScalars;
        result.append(cluster);
    });
    return result;
}

bool isSingleWordTrigger(const QString &trigger) {
    const QString normalized = normalizeShortcutTrigger(trigger);
    return !normalized.isEmpty() && !normalized.contains(QLatin1Char(' '));
}

bool hasNoLetters(const QString &trigger) {
    return !trigger.trimmed().isEmpty() && normalizeShortcutTrigger(trigger).isEmpty();
}

bool hasDuplicateTrigger(const QString &trigger,
                         const QList<ShortcutTriggerEntry> &existing,
                         const QString &excludeId) {
    const QString normalized = normalizeShortcutTrigger(trigger);
    if (normalized.isEmpty())
        return false;

    for (const ShortcutTriggerEntry &entry : existing) {
        if (!excludeId.isEmpty() && entry.id == excludeId)
            continue;
        if (normalizeShortcutTrigger(entry.trigger) == normalized)
            return true;
    }
    return false;
}

bool hasDuplicateTrigger(const QString &trigger, const QStringList &existingTriggers) {
    const QString normalized = normalizeShortcutTrigger(trigger);
    if (normalized.isEmpty())
        return false;

    for (const QString &existing : existingTriggers) {
        if (normalizeShortcutTrigger(existing) == normalized)
            return true;
    }
    return false;
}

ShortcutValidationResult validateShortcut(const QString &trigger,
                                          const QString &replacement,
                                          const QString &description) {
    if (trigger.trimmed().isEmpty()) {
        return {ShortcutValidationKind::TriggerBlank,
                QStringLiteral("say what you'd speak — the trigger can't be empty")};
    }
    if (replacement.trimmed().isEmpty()) {
        return {ShortcutValidationKind::ReplacementBlank,
                QStringLiteral("add the text the trigger should expand to")};
    }
    if (shortcutScalarCount(trigger) > kShortcutTriggerMaxScalars) {
        return {ShortcutValidationKind::TriggerTooLong,
                QStringLiteral("triggers max out at 120 characters")};
    }
    if (shortcutScalarCount(replacement) > kShortcutReplacementMaxScalars) {
        return {ShortcutValidationKind::ReplacementTooLong,
                QStringLiteral("replacements max out at 16,000 characters")};
    }
    if (shortcutScalarCount(description) > kShortcutDescriptionMaxScalars) {
        return {ShortcutValidationKind::DescriptionTooLong,
                QStringLiteral("descriptions max out at 1,000 characters")};
    }
    return {};
}

ShortcutConflict classifyShortcutConflict(int httpStatus, const QString &body) {
    if (httpStatus == 409) {
        if (body.contains(QStringLiteral("limit"), Qt::CaseInsensitive))
            return {ShortcutConflictKind::ActiveLimit};
        return {ShortcutConflictKind::Duplicate};
    }
    return {ShortcutConflictKind::Other};
}

} // namespace Kivi
