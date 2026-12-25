#include "ui/models/shortcutrules.h"

#include <QChar>
#include <QLocale>
#include <QStringList>
#include <QStringView>
#include <QTextBoundaryFinder>

namespace kivi::ui {

namespace {

using namespace Qt::StringLiterals;

constexpr int kDuplicateTitleLimit = 48;
constexpr int kOneWordTitleLimit = 32;

int scalars(QStringView value) {
    int count = 0;
    for (const QChar ch : value) {
        if (!ch.isLowSurrogate())
            ++count;
    }
    return count;
}

int textElements(const QString &value) {
    QTextBoundaryFinder finder(QTextBoundaryFinder::Grapheme, value);
    int count = 0;
    while (finder.toNextBoundary() != -1)
        ++count;
    return count;
}

QString takeElements(const QString &value, int count) {
    if (count <= 0)
        return {};
    QString out;
    QTextBoundaryFinder finder(QTextBoundaryFinder::Grapheme, value);
    int kept = 0;
    int start = 0;
    while (kept < count) {
        const int end = finder.toNextBoundary();
        if (end < 0)
            return value;
        out.append(QStringView(value).mid(start, end - start));
        start = end;
        ++kept;
    }
    return out;
}

QString collapsed(const QString &value) {
    QStringList tokens;
    QString current;
    const auto flush = [&] {
        if (current.isEmpty())
            return;
        tokens.append(current);
        current.clear();
    };
    for (const QChar ch : value) {
        if (ch.isSpace())
            flush();
        else
            current.append(ch);
    }
    flush();
    return tokens.join(u' ');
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
    const QString text = collapsed(value);
    if (limit <= 0)
        return {};
    if (textElements(text) <= limit)
        return text;
    return takeElements(text, limit - 1).trimmed() + u"…"_s;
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

QString ShortcutRules::groupedCount(int count) {
    return QLocale().toString(count);
}

Message ShortcutRules::textCount(int count) {
    if (count < textCountFrom)
        return {};
    if (count >= textLimit)
        return Message{QT_TRANSLATE_NOOP("Kivi", "16,000 characters is the most a shortcut can hold."), {}, {}};
    return Message{QT_TRANSLATE_NOOP("Kivi", "%1 of %2 characters"),
                   {groupedCount(count), groupedCount(textLimit)},
                   {}};
}

Message ShortcutRules::matchCount(int count) {
    const char *source = count == 1 ? QT_TRANSLATE_NOOP("Kivi", "%1 shortcut")
                                    : QT_TRANSLATE_NOOP("Kivi", "%1 shortcuts");
    return Message{source, {groupedCount(count)}, {}};
}

bool ShortcutRules::refreshComplete(bool stillHasMore) {
    return !stillHasMore;
}

} // namespace kivi::ui
