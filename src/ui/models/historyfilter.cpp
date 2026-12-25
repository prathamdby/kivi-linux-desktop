#include "ui/models/historyfilter.h"

#include <QCoreApplication>
#include <QLocale>
#include <QRegularExpression>
#include <QSet>
#include <QTextBoundaryFinder>
#include <QTime>
#include <QTimeZone>

#include <algorithm>
#include <dlfcn.h>
#include <link.h>

using UChar = char16_t;
using UErrorCode = int32_t;
using UDateTimePatternGenerator = void;

namespace kivi::ui {

namespace {

using namespace Qt::StringLiterals;

constexpr int kQueryCap = 512;
constexpr int kWordCap = 4;

QString cappedQuery(const QString &query) {
    return query.size() <= kQueryCap ? query : query.left(kQueryCap);
}

bool clusterIsEdge(const QString &cluster) {
    for (const uint codePoint : cluster.toUcs4()) {
        if (!(QChar::isPunct(codePoint) || QChar::isSymbol(codePoint)))
            return false;
    }
    return true;
}

QString trimEnds(const QString &word) {
    QList<QPair<int, int>> ranges;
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
        return {};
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
        u"a"_s,        u"about"_s, u"an"_s,     u"and"_s,   u"are"_s,  u"at"_s,    u"be"_s,     u"did"_s,
        u"do"_s,       u"does"_s,  u"find"_s,   u"for"_s,   u"from"_s, u"have"_s,  u"how"_s,    u"i"_s,
        u"in"_s,       u"is"_s,    u"it"_s,     u"me"_s,    u"my"_s,   u"of"_s,    u"on"_s,     u"please"_s,
        u"show"_s,     u"tell"_s,  u"that"_s,   u"the"_s,   u"this"_s, u"to"_s,    u"up"_s,     u"was"_s,
        u"were"_s,     u"what"_s,  u"what's"_s, u"when"_s,  u"where"_s, u"which"_s, u"who"_s,   u"why"_s,
        u"with"_s,     u"you"_s,   u"your"_s,
    };
    return words;
}

QStringList uniqueTrimmed(const QStringList &words) {
    QSet<QString> seen;
    QStringList list;
    for (const QString &word : words) {
        const QString trimmed = trimEnds(word);
        if (trimmed.isEmpty() || seen.contains(trimmed))
            continue;
        seen.insert(trimmed);
        list.append(trimmed);
    }
    if (!list.isEmpty())
        return list;
    for (const QString &word : words) {
        if (seen.contains(word))
            continue;
        seen.insert(word);
        list.append(word);
    }
    return list;
}

QStringList withoutStops(const QStringList &words) {
    QStringList filtered;
    for (const QString &word : words) {
        if (graphemeCount(word) > 1 && !stopWords().contains(word))
            filtered.append(word);
    }
    return filtered.isEmpty() ? words : filtered;
}

QStringList longestWords(const QStringList &words) {
    if (words.size() <= kWordCap)
        return words;
    QList<QPair<int, int>> ranked;
    for (int i = 0; i < words.size(); ++i)
        ranked.append({graphemeCount(words.at(i)), i});
    std::stable_sort(ranked.begin(), ranked.end(), [](const QPair<int, int> &left, const QPair<int, int> &right) {
        if (left.first != right.first)
            return left.first > right.first;
        return left.second < right.second;
    });
    QSet<int> keep;
    for (int i = 0; i < kWordCap; ++i)
        keep.insert(ranked.at(i).second);
    QStringList out;
    for (int i = 0; i < words.size(); ++i) {
        if (keep.contains(i))
            out.append(words.at(i));
    }
    return out;
}

QStringList searchWords(const QString &query) {
    const QString text = cappedQuery(query).trimmed();
    if (text.isEmpty())
        return {};
    QString folded = text;
    for (QChar &character : folded) {
        if (character == QChar(0x2019))
            character = u'\'';
    }
    QStringList lower;
    for (const QString &word : folded.split(QRegularExpression(u"\\s+"_s), Qt::SkipEmptyParts))
        lower.append(word.toLower());
    return longestWords(withoutStops(uniqueTrimmed(lower)));
}

QString fold(const QString &value) {
    QString out = value;
    out.replace(QChar(0x2019), u'\'');
    out.replace(QChar(0x2018), u'\'');
    return out.toLower();
}

QString haystack(const HistoryTake &take) {
    QString text = take.formattedText + u'\n' + take.rawText;
    if (take.kind == HistoryKind::Dictation)
        return text;
    if (take.conversationCopyText)
        text += u'\n' + *take.conversationCopyText;
    if (take.conversationStatusText)
        text += u'\n' + *take.conversationStatusText;
    return text + u'\n' + take.conversationAsk + u'\n' + take.conversationTitle;
}

bool asciiOnly(const QString &text) {
    for (const QChar character : text) {
        if (character.unicode() > 0x7F)
            return false;
    }
    return true;
}

QString stripNonspacing(const QString &value) {
    const QString decomposed = value.normalized(QString::NormalizationForm_D);
    QString out;
    out.reserve(decomposed.size());
    for (const QChar character : decomposed) {
        if (character.category() != QChar::Mark_NonSpacing)
            out.append(character);
    }
    return out;
}

bool matchesWords(const HistoryTake &take, const QStringList &words) {
    if (words.isEmpty())
        return true;
    const QString folded = fold(haystack(take));
    for (const QString &word : words) {
        if (asciiOnly(folded) && asciiOnly(word)) {
            if (!folded.contains(word))
                return false;
            continue;
        }
        if (!stripNonspacing(folded).contains(stripNonspacing(word), Qt::CaseInsensitive))
            return false;
    }
    return true;
}

QDate resolved(const QDate &today) {
    return today.isValid() ? today : QDate::currentDate();
}

QDateTime dayStartUtc(const QDate &date) {
    return QDateTime(date, QTime(0, 0), QTimeZone(QTimeZone::LocalTime)).toUTC();
}

struct Bounds {
    QDateTime start;
    QDateTime end;
};

std::optional<Bounds> boundsFor(HistoryWindow window, const HistorySpan &span, const QDate &today) {
    QDate start;
    QDate end;
    switch (window) {
    case HistoryWindow::Today:
        start = today;
        end = today.addDays(1);
        break;
    case HistoryWindow::Yesterday:
        start = today.addDays(-1);
        end = today;
        break;
    case HistoryWindow::Last7Days:
        start = today.addDays(-6);
        end = today.addDays(1);
        break;
    case HistoryWindow::Last30Days:
        start = today.addDays(-29);
        end = today.addDays(1);
        break;
    case HistoryWindow::Last90Days:
        start = today.addDays(-89);
        end = today.addDays(1);
        break;
    case HistoryWindow::Custom:
        if (!span.start.isValid() || !span.end.isValid())
            return std::nullopt;
        start = span.start;
        end = span.end.addDays(1);
        break;
    case HistoryWindow::AllTime:
        return std::nullopt;
    }
    return Bounds{dayStartUtc(start), dayStartUtc(end)};
}

QString loadedIcuVersion() {
    QString version;
    dl_iterate_phdr([](dl_phdr_info *info, size_t, void *data) {
        const QString path = QString::fromUtf8(info->dlpi_name);
        const QString marker = u"libicui18n.so."_s;
        const int at = path.lastIndexOf(marker);
        if (at < 0)
            return 0;
        *static_cast<QString *>(data) = path.mid(at + marker.size());
        return 1;
    }, &version);
    QString digits;
    for (const QChar character : version) {
        if (!character.isDigit())
            break;
        digits += character;
    }
    return digits;
}

void *icuSymbol(const char *base) {
    const QString version = loadedIcuVersion();
    if (version.isEmpty())
        return nullptr;
    const QByteArray name = QByteArray(base) + '_' + version.toUtf8();
    return dlsym(RTLD_DEFAULT, name.constData());
}

// The process already has this library loaded.
QString monthDayPattern(const QLocale &locale) {
    using Open = UDateTimePatternGenerator *(*)(const char *, UErrorCode *);
    using Close = void (*)(UDateTimePatternGenerator *);
    using Best = int32_t (*)(UDateTimePatternGenerator *, const UChar *, int32_t, UChar *, int32_t, UErrorCode *);
    static const auto open = reinterpret_cast<Open>(icuSymbol("udatpg_open"));
    static const auto close = reinterpret_cast<Close>(icuSymbol("udatpg_close"));
    static const auto best = reinterpret_cast<Best>(icuSymbol("udatpg_getBestPattern"));
    if (!open || !close || !best)
        return {};
    UErrorCode status = 0;
    const QByteArray name = locale.name().toUtf8();
    UDateTimePatternGenerator *generator = open(name.constData(), &status);
    if (!generator || status > 0) {
        if (generator)
            close(generator);
        return {};
    }
    const UChar skeleton[] = {u'M', u'M', u'M', u'M', u'd'};
    UChar pattern[64];
    status = 0;
    const int32_t length = best(generator, skeleton, 5, pattern, 64, &status);
    close(generator);
    if (status > 0 || length <= 0)
        return {};
    QString out;
    out.reserve(length);
    for (int32_t i = 0; i < length; ++i)
        out.append(QChar(pattern[i]));
    return out;
}

bool dayFirst() {
    return !monthDayPattern(QLocale()).trimmed().startsWith(u'M');
}

QString monthShort(const QDate &date) {
    return QLocale().monthName(date.month(), QLocale::ShortFormat);
}

QString formatMonthDay(const QDate &date, bool dayComesFirst, bool withYear) {
    const QString month = monthShort(date);
    QString text = dayComesFirst ? QString::number(date.day()) + u' ' + month
                                 : month + u' ' + QString::number(date.day());
    if (!withYear)
        return text;
    return dayComesFirst ? text + u' ' + QString::number(date.year()) : text + u", " + QString::number(date.year());
}

QString rangeTitle(const QDate &start, const QDate &end, const QDate &today) {
    const bool withYear = start.year() != today.year() || end.year() != today.year();
    const bool dayComesFirst = dayFirst();
    if (start == end)
        return formatMonthDay(start, dayComesFirst, withYear);
    if (!withYear && start.year() == end.year() && start.month() == end.month()) {
        if (dayComesFirst)
            return QString::number(start.day()) + u" \u2013 " + QString::number(end.day()) + u' ' + monthShort(end);
        return monthShort(start) + u' ' + QString::number(start.day()) + u" \u2013 " + QString::number(end.day());
    }
    return formatMonthDay(start, dayComesFirst, withYear) + u" \u2013 " + formatMonthDay(end, dayComesFirst, withYear);
}

const char *windowSource(HistoryWindow window) {
    switch (window) {
    case HistoryWindow::Today:
        return QT_TRANSLATE_NOOP("Kivi", "Today");
    case HistoryWindow::Yesterday:
        return QT_TRANSLATE_NOOP("Kivi", "Yesterday");
    case HistoryWindow::Last7Days:
        return QT_TRANSLATE_NOOP("Kivi", "Last 7 days");
    case HistoryWindow::Last30Days:
        return QT_TRANSLATE_NOOP("Kivi", "Last 30 days");
    case HistoryWindow::Last90Days:
        return QT_TRANSLATE_NOOP("Kivi", "Last 90 days");
    case HistoryWindow::AllTime:
    case HistoryWindow::Custom:
        break;
    }
    return QT_TRANSLATE_NOOP("Kivi", "Any time");
}

HistorySpan orderedSpan(HistorySpan span) {
    if (span.start.isValid() && span.end.isValid() && span.start > span.end) {
        const QDate first = span.end;
        span.end = span.start;
        span.start = first;
    }
    return span;
}

} // namespace

HistoryFilter::HistoryFilter(QDate today, QString query, QString appKey, std::optional<HistoryKind> kind,
                             HistoryWindow window, HistorySpan span)
    : m_today(today), m_query(std::move(query)), m_appKey(std::move(appKey)), m_kind(kind), m_window(window),
      m_span(orderedSpan(span)) {}

bool HistoryFilter::matches(const HistoryTake &take) const {
    if (!matchesWords(take, searchWords(m_query)))
        return false;
    if (!m_appKey.isEmpty() && take.appKey.compare(m_appKey, Qt::CaseInsensitive) != 0)
        return false;
    if (m_kind && take.kind != *m_kind)
        return false;
    const std::optional<Bounds> bounds = boundsFor(m_window, m_span, resolved(m_today));
    if (!bounds)
        return true;
    const QDateTime created = take.createdAt.toUTC();
    return created >= bounds->start && created < bounds->end;
}

QString HistoryFilter::title() const {
    const QDate today = resolved(m_today);
    if (m_window == HistoryWindow::Custom && boundsFor(m_window, m_span, today))
        return rangeTitle(m_span.start, m_span.end, today);
    return QCoreApplication::translate("Kivi", windowSource(m_window));
}

} // namespace kivi::ui
