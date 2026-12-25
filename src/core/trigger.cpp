#include "core/trigger.h"

namespace Kivi {
namespace {

int scalarCount(const QString &text) {
    int count = 0;
    for (qsizetype i = 0; i < text.size(); ++i) {
        if (text.at(i).isHighSurrogate() && i + 1 < text.size() && text.at(i + 1).isLowSurrogate())
            ++i;
        ++count;
    }
    return count;
}

QString collapseTriggerPunctuation(const QString &text) {
    const QString collapsed = collapseWhitespace(text);
    qsizetype start = 0;
    qsizetype end = collapsed.size();
    while (start < end && collapsed.at(start).isPunct())
        ++start;
    while (end > start && collapsed.at(end - 1).isPunct())
        --end;
    return collapsed.mid(start, end - start);
}

} // namespace

QString collapseWhitespace(const QString &text) {
    QString output;
    output.reserve(text.size());
    bool pendingSpace = false;
    for (const QChar ch : text) {
        if (ch.isSpace()) {
            if (!output.isEmpty())
                pendingSpace = true;
            continue;
        }
        if (pendingSpace) {
            output.append(QLatin1Char(' '));
            pendingSpace = false;
        }
        output.append(ch);
    }
    return output;
}

QString normalizeVoiceSendTrigger(const QString &value) {
    return collapseTriggerPunctuation(value);
}

bool isValidVoiceSendTrigger(const QString &value) {
    const QString normalized = normalizeVoiceSendTrigger(value);
    if (normalized.isEmpty() || scalarCount(normalized) > kVoiceSendTriggerMaxCodePoints)
        return false;
    for (const QChar ch : normalized) {
        if (ch.isLetterOrNumber())
            return true;
    }
    return false;
}

} // namespace Kivi
