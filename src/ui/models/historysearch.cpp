#include "ui/models/historysearch.h"

#include <QRegularExpression>
#include <QSet>
#include <QTextBoundaryFinder>

#include <algorithm>

using namespace Qt::StringLiterals;

namespace kivi::ui {

namespace {

constexpr int kQueryCap = 512;
constexpr int kWordCap = 4;

QStringList graphemes(const QString &word) {
    QStringList clusters;
    QTextBoundaryFinder finder(QTextBoundaryFinder::Grapheme, word);
    int start = 0;
    while (finder.toNextBoundary() != -1) {
        clusters.append(word.mid(start, finder.position() - start));
        start = finder.position();
    }
    return clusters;
}

bool isEdge(const QString &cluster) {
    for (const uint codePoint : cluster.toUcs4()) {
        if (!(QChar::isPunct(codePoint) || QChar::isSymbol(codePoint)))
            return false;
    }
    return true;
}

QString trimEnds(const QString &word) {
    QStringList clusters = graphemes(word);
    while (!clusters.isEmpty() && isEdge(clusters.constFirst()))
        clusters.removeFirst();
    while (!clusters.isEmpty() && isEdge(clusters.constLast()))
        clusters.removeLast();
    return clusters.join(QString());
}

const QSet<QString> &stopWords() {
    static const QSet<QString> words{
        u"a"_s,     u"about"_s, u"an"_s,    u"and"_s,   u"are"_s,   u"at"_s,     u"be"_s,    u"did"_s,   u"do"_s,
        u"does"_s,  u"find"_s,  u"for"_s,   u"from"_s,  u"have"_s,  u"how"_s,    u"i"_s,     u"in"_s,    u"is"_s,
        u"it"_s,    u"me"_s,    u"my"_s,    u"of"_s,    u"on"_s,    u"please"_s, u"show"_s,  u"tell"_s,  u"that"_s,
        u"the"_s,   u"this"_s,  u"to"_s,    u"up"_s,    u"was"_s,   u"were"_s,   u"what"_s,  u"what's"_s, u"when"_s,
        u"where"_s, u"which"_s, u"who"_s,   u"why"_s,   u"with"_s,  u"you"_s,    u"your"_s,
    };
    return words;
}

QStringList uniqueTrimmed(const QStringList &words) {
    QStringList list;
    for (const QString &word : words) {
        const QString trimmed = trimEnds(word);
        if (!trimmed.isEmpty())
            list.append(trimmed);
    }
    if (list.isEmpty())
        list = words;
    list.removeDuplicates();
    return list;
}

QStringList withoutStops(const QStringList &words) {
    QStringList filtered;
    for (const QString &word : words) {
        if (graphemes(word).size() > 1 && !stopWords().contains(word))
            filtered.append(word);
    }
    return filtered.isEmpty() ? words : filtered;
}

QStringList longestWords(const QStringList &words) {
    if (words.size() <= kWordCap)
        return words;
    QStringList ranked = words;
    std::stable_sort(ranked.begin(), ranked.end(), [](const QString &left, const QString &right) {
        return graphemes(left).size() > graphemes(right).size();
    });
    ranked.resize(kWordCap);
    QStringList kept;
    for (const QString &word : words) {
        if (ranked.contains(word))
            kept.append(word);
    }
    return kept;
}

QStringList wordsOf(QString query) {
    static const QRegularExpression space(u"\\s+"_s, QRegularExpression::UseUnicodePropertiesOption);
    query.replace(QChar(0x2019), u'\'');
    return longestWords(withoutStops(uniqueTrimmed(query.toLower().split(space, Qt::SkipEmptyParts))));
}

// A text with case, the typed apostrophe and nonspacing marks taken out, and where each character came from.
struct Folded {
    QString text;
    QVector<int> source;
};

Folded folded(const QString &text) {
    Folded out;
    for (int i = 0; i < text.size(); ++i) {
        QChar character = text.at(i);
        if (character == QChar(0x2019))
            character = u'\'';
        const QString parts = character.unicode() < 0x80 ? QString(character)
                                                         : QString(character).normalized(QString::NormalizationForm_D);
        for (const QChar part : parts) {
            if (part.category() == QChar::Mark_NonSpacing)
                continue;
            out.text.append(part.toCaseFolded());
            out.source.append(i);
        }
    }
    return out;
}

QString haystack(const HistoryTake &take) {
    QString text = take.formattedText + u'\n' + take.rawText;
    if (take.kind == HistoryKind::Dictation && !isConversation(take))
        return text;
    if (take.conversationCopyText)
        text += u'\n' + *take.conversationCopyText;
    if (take.conversationStatusText)
        text += u'\n' + *take.conversationStatusText;
    return text + u'\n' + take.conversationAsk + u'\n' + take.conversationTitle;
}

} // namespace

HistorySearch::HistorySearch(const QString &query) : m_query(query.left(kQueryCap)), m_words(wordsOf(m_query)) {}

bool HistorySearch::matches(const HistoryTake &take) const {
    const QString text = folded(haystack(take)).text;
    return std::all_of(m_words.begin(), m_words.end(),
                       [&text](const QString &word) { return text.contains(folded(word).text); });
}

QVector<HistoryMark> HistorySearch::marks(const QString &text) const {
    const Folded in = folded(text);
    QVector<HistoryMark> found;
    for (const QString &word : m_words) {
        const QString wanted = folded(word).text;
        if (wanted.isEmpty())
            continue;
        for (int at = in.text.indexOf(wanted); at >= 0; at = in.text.indexOf(wanted, at + wanted.size())) {
            const int start = in.source.at(at);
            int end = in.source.at(at + wanted.size() - 1) + 1;
            while (end < text.size() && text.at(end).category() == QChar::Mark_NonSpacing)
                ++end;
            found.append({start, end - start});
        }
    }
    std::sort(found.begin(), found.end(),
              [](const HistoryMark &left, const HistoryMark &right) { return left.start < right.start; });
    QVector<HistoryMark> joined;
    for (const HistoryMark &mark : found) {
        if (!joined.isEmpty() && mark.start <= joined.constLast().start + joined.constLast().length) {
            HistoryMark &last = joined.last();
            last.length = std::max(last.start + last.length, mark.start + mark.length) - last.start;
            continue;
        }
        joined.append(mark);
    }
    return joined;
}

bool HistorySearch::empty() const {
    return m_words.isEmpty();
}

} // namespace kivi::ui
