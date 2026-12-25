#include "ui/models/shortcutrules.h"

#include "ui/models/text.h"

#include <QChar>
#include <QLocale>
#include <QRegularExpression>
#include <QStringView>
#include <QTextBoundaryFinder>

#include <algorithm>

using namespace Qt::StringLiterals;

namespace kivi::ui {

namespace {

constexpr int kDuplicateTitleLimit = 48;
constexpr int kOneWordTitleLimit = 32;
constexpr int kNoMatchTitleLimit = 48;
constexpr int kNoMatchAddLimit = 32;
constexpr int kNearLineStart = 80;
constexpr int kExcerptLead = 24;

QString number(int value) {
    return QLocale().toString(value);
}

bool isNewline(QChar ch) {
    return ch == u'\n' || ch == u'\r' || ch == u'\v' || ch == u'\f' || ch == QChar(0x0085) || ch == QChar(0x2028)
           || ch == QChar(0x2029);
}

int scalars(QStringView value) {
    int count = 0;
    for (const QChar ch : value) {
        if (!ch.isLowSurrogate())
            ++count;
    }
    return count;
}

bool isLetterOrNumber(const QString &cluster) {
    const QList<uint> points = cluster.toUcs4();
    if (points.isEmpty())
        return false;
    const uint point = points.first();
    return QChar::isLetter(point) || QChar::isNumber(point);
}

QString normalized(const QString &value) {
    QString out;
    bool gap = false;
    const QString lowered = value.toLower();
    QTextBoundaryFinder finder(QTextBoundaryFinder::Grapheme, lowered);
    int start = 0;
    while (finder.toNextBoundary() != -1) {
        const int end = finder.position();
        QString cluster = lowered.mid(start, end - start);
        start = end;
        if (cluster == u"‘"_s || cluster == u"’"_s)
            cluster = u"'"_s;
        else if (cluster == u"“"_s || cluster == u"”"_s)
            cluster = u"\""_s;
        if (isLetterOrNumber(cluster) || cluster == u"'"_s || cluster == u"\""_s) {
            if (gap && !out.isEmpty())
                out.append(u' ');
            out.append(cluster);
            gap = false;
        } else {
            gap = true;
        }
    }
    return out;
}

struct FoldUnit {
    QChar ch;
    int originStart = 0;
    int originEnd = 0;
};

QList<FoldUnit> foldUnits(const QString &text) {
    QList<FoldUnit> units;
    for (int i = 0; i < text.size();) {
        const int start = i;
        char32_t codePoint = text.at(i).unicode();
        int step = 1;
        if (text.at(i).isHighSurrogate() && i + 1 < text.size() && text.at(i + 1).isLowSurrogate()) {
            codePoint = QChar::surrogateToUcs4(text.at(i), text.at(i + 1));
            step = 2;
        }
        i += step;
        const QString piece = QString::fromUcs4(&codePoint, 1)
                                  .normalized(QString::NormalizationForm_D)
                                  .toLower()
                                  .normalized(QString::NormalizationForm_D);
        bool emitted = false;
        for (const QChar ch : piece) {
            if (ch.category() == QChar::Mark_NonSpacing)
                continue;
            units.append(FoldUnit{ch, start, i});
            emitted = true;
        }
        if (!emitted && !units.isEmpty())
            units.last().originEnd = i;
    }
    return units;
}

QString folded(const QList<FoldUnit> &units) {
    QString out;
    out.reserve(units.size());
    for (const FoldUnit &unit : units)
        out.append(unit.ch);
    return out;
}

} // namespace

QString ShortcutRules::clamp(const QString &value, int limit) {
    if (limit <= 0)
        return {};
    if (scalars(value) <= limit)
        return value;
    int counted = 0;
    int end = 0;
    int previous = 0;
    QTextBoundaryFinder finder(QTextBoundaryFinder::Grapheme, value);
    while (finder.toNextBoundary() != -1) {
        const int next = finder.position();
        const int add = scalars(QStringView(value).mid(previous, next - previous));
        if (counted + add > limit)
            break;
        counted += add;
        end = next;
        previous = next;
    }
    return value.mid(0, end);
}

QString ShortcutRules::shortTitle(const QString &value, int limit) {
    const QString text = collapsed(value).trimmed();
    if (limit <= 0)
        return {};
    if (shortened(text, limit) == text)
        return text;
    return shortened(text, limit - 1).trimmed() + u"…"_s;
}

QList<ShortcutRules::Range> ShortcutRules::matchRanges(const QString &text, const QString &query) {
    QList<Range> ranges;
    const QString needleText = query.trimmed();
    if (needleText.isEmpty())
        return ranges;
    const QList<FoldUnit> hay = foldUnits(text);
    const QList<FoldUnit> needleUnits = foldUnits(needleText);
    if (needleUnits.isEmpty())
        return ranges;
    const QString hayFold = folded(hay);
    const QString needle = folded(needleUnits);
    int from = 0;
    while (from <= hayFold.size() - needle.size()) {
        const int found = hayFold.indexOf(needle, from);
        if (found < 0)
            break;
        Range range;
        range.start = hay.at(found).originStart;
        range.length = hay.at(found + needle.size() - 1).originEnd - range.start;
        if (range.length > 0)
            ranges.append(range);
        from = found + needle.size();
    }
    return ranges;
}

bool ShortcutRules::matches(const QString &trigger, const QString &replacement, const QString &query) {
    const QString text = query.trimmed();
    if (text.isEmpty() || !matchRanges(trigger, text).isEmpty() || !matchRanges(replacement, text).isEmpty())
        return true;
    const QString heard = normalized(text);
    return !heard.isEmpty() && normalized(trigger).contains(heard);
}

QString ShortcutRules::preview(const QString &text) {
    static const QRegularExpression newline(u"[\\n\\r\\x{0B}\\x{0C}\\x{85}\\x{2028}\\x{2029}]"_s);
    const auto blank = [](QChar ch) { return ch == u' ' || ch == u'\t'; };
    QStringList lines;
    for (QStringView line : QStringView(text).split(newline)) {
        while (!line.isEmpty() && blank(line.front()))
            line = line.sliced(1);
        while (!line.isEmpty() && blank(line.back()))
            line.chop(1);
        if (!line.isEmpty())
            lines.append(line.toString());
    }
    return lines.join(u'\n');
}

QString ShortcutRules::excerpt(const QString &text, const QString &query) {
    const QList<Range> found = matchRanges(text, query);
    if (found.isEmpty())
        return text;
    const int match = found.first().start;
    int lineStart = 0;
    int linesAbove = 0;
    for (int i = 0; i < match; ++i) {
        if (!isNewline(text.at(i)))
            continue;
        lineStart = i + 1;
        if (!(text.at(i) == u'\n' && i > 0 && text.at(i - 1) == u'\r'))
            ++linesAbove;
    }
    const int onLine = match - lineStart;
    if (linesAbove < 2 && onLine < kNearLineStart)
        return text;
    int start = match - std::min(kExcerptLead, onLine);
    if (start > 0 && text.at(start).isLowSurrogate())
        --start;
    if (start > lineStart) {
        const qsizetype space = text.indexOf(u' ', start);
        if (space >= 0 && space < match)
            start = static_cast<int>(space) + 1;
    }
    return u"…"_s + text.mid(start);
}

QString ShortcutRules::rowPreview(const QString &text, const QString &query) {
    return preview(shortened(excerpt(text, query), rowLimit));
}

ShortcutRules::TriggerNote ShortcutRules::triggerNote(const QString &draftId, const QString &trigger,
                                                      const QList<Phrase> &phrases) {
    TriggerNote note;
    const QString trimmed = trigger.trimmed();
    if (trimmed.isEmpty())
        return note;
    const QString heard = normalized(trimmed);
    if (heard.isEmpty()) {
        note.kind = NoteKind::NoLetters;
        note.message = Message{QT_TRANSLATE_NOOP("Kivi", "Use at least one letter or number."), {}, {}};
        return note;
    }
    for (const Phrase &phrase : phrases) {
        if (!draftId.isEmpty() && phrase.id == draftId)
            continue;
        if (normalized(phrase.trigger) != heard)
            continue;
        note.kind = NoteKind::Duplicate;
        note.duplicateId = phrase.id;
        note.message = Message{QT_TRANSLATE_NOOP("Kivi", "You already have “%1”."),
                               {shortTitle(phrase.trigger, kDuplicateTitleLimit)},
                               {}};
        return note;
    }
    if (!heard.contains(QLatin1Char(' '))) {
        note.kind = NoteKind::OneWord;
        note.message = Message{
            QT_TRANSLATE_NOOP("Kivi",
                              "Kivi will type this every time you say “%1” on its own. Two or three words are safer."),
            {shortTitle(trimmed, kOneWordTitleLimit)},
            {}};
        return note;
    }
    return note;
}

bool ShortcutRules::canSave(const QString &trigger, const QString &text, bool isNew, bool dirty, bool canCreate,
                            NoteKind note) {
    if (trigger.trimmed().isEmpty() || text.trimmed().isEmpty())
        return false;
    if (note == NoteKind::Duplicate || note == NoteKind::NoLetters)
        return false;
    if (!isNew)
        return dirty;
    return canCreate;
}

bool ShortcutRules::isDirty(const QString &trigger, const QString &text, const QString &baseTrigger,
                            const QString &baseText) {
    return trigger.trimmed() != baseTrigger.trimmed() || text != baseText;
}

Message ShortcutRules::textCount(const QString &text) {
    const int count = scalars(text);
    if (count < textCountFrom)
        return {};
    if (count >= textLimit)
        return Message{QT_TRANSLATE_NOOP("Kivi", "16,000 characters is the most a shortcut can hold."), {}, {}};
    return Message{QT_TRANSLATE_NOOP("Kivi", "%1 of %2 characters"), {number(count), number(textLimit)}, {}};
}

Message ShortcutRules::matchCount(int count) {
    const char *source = count == 1 ? QT_TRANSLATE_NOOP("Kivi", "%1 shortcut")
                                    : QT_TRANSLATE_NOOP("Kivi", "%1 shortcuts");
    return Message{source, {number(count)}, {}};
}

Message ShortcutRules::atLimit(int activeCount, int activeLimit) {
    if (activeLimit <= 0 || activeCount < activeLimit)
        return {};
    return Message{
        QT_TRANSLATE_NOOP("Kivi", "You have %1 shortcuts, the most Kivi keeps. Delete one to add another."),
        {number(activeLimit)},
        {}};
}

Message ShortcutRules::deleted(const QString &trigger) {
    return Message{QT_TRANSLATE_NOOP("Kivi", "Deleted “%1”"), {shortTitle(trigger)}, {}};
}

Message ShortcutRules::deleteFailed(const QString &trigger) {
    return Message{QT_TRANSLATE_NOOP("Kivi", "We couldn’t delete “%1”. Try again."), {shortTitle(trigger)}, {}};
}

Message ShortcutRules::noMatchTitle(const QString &query) {
    return Message{
        QT_TRANSLATE_NOOP("Kivi", "No shortcuts match “%1”"), {shortTitle(query, kNoMatchTitleLimit)}, {}};
}

Message ShortcutRules::noMatchAdd(const QString &query) {
    return Message{QT_TRANSLATE_NOOP("Kivi", "Add “%1”"), {shortTitle(query, kNoMatchAddLimit)}, {}};
}

ShortcutRules::SaveFailure ShortcutRules::saveFailure(int httpStatus, const QString &reply) {
    if (httpStatus != 409)
        return SaveFailure::Other;
    return reply.contains(u"limit"_s, Qt::CaseInsensitive) ? SaveFailure::Limit : SaveFailure::Duplicate;
}

Message ShortcutRules::saveError(SaveFailure failure, bool isNew, int activeLimit) {
    switch (failure) {
    case SaveFailure::Duplicate:
        return Message{
            QT_TRANSLATE_NOOP("Kivi", "You already have a shortcut with this phrase. Try another one."), {}, {}};
    case SaveFailure::Limit:
        return Message{
            QT_TRANSLATE_NOOP("Kivi", "You have %1 shortcuts, the most Kivi keeps. Delete one to add this."),
            {number(activeLimit)},
            {}};
    case SaveFailure::Gone:
        return Message{
            QT_TRANSLATE_NOOP("Kivi", "This shortcut was deleted. Copy your text, then add it again."), {}, {}};
    case SaveFailure::Other:
        break;
    }
    if (isNew)
        return Message{
            QT_TRANSLATE_NOOP("Kivi", "We couldn’t add this shortcut. It’s still here, so try again."), {}, {}};
    return Message{
        QT_TRANSLATE_NOOP("Kivi", "We couldn’t save your changes. They’re still here, so try again."), {}, {}};
}

QString ShortcutRules::selectionAfterDelete(const QStringList &visibleIds, const QString &deletedId) {
    const qsizetype at = std::max<qsizetype>(0, visibleIds.indexOf(deletedId));
    QStringList rest = visibleIds;
    rest.removeAll(deletedId);
    return rest.isEmpty() ? QString() : rest.at(std::min(at, rest.size() - 1));
}

} // namespace kivi::ui
