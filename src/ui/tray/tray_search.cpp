#include "ui/tray/tray_search.h"

#include <QRegularExpression>
#include <QSet>
#include <QTextBoundaryFinder>

#include <algorithm>

namespace Kivi::Tray {

namespace {

constexpr int MaxWords = 4;

bool isFiller(const QString &word) {
    static const QStringList words = QStringLiteral(
        "a about an and are at be did do does find for from have how i in is it me my of on please show tell that "
        "the this to up was were what what's when where which who why with you your").split(QLatin1Char(' '));
    return words.contains(word);
}

int characters(const QString &word) {
    QTextBoundaryFinder finder(QTextBoundaryFinder::Grapheme, word);
    int count = 0;
    while (finder.toNextBoundary() >= 0)
        ++count;
    return count;
}

QString trimmedOfPunctuation(const QString &word) {
    int from = 0;
    int to = word.size();
    const auto isEdge = [](QChar c) { return c.isPunct() || c.isSymbol(); };
    while (from < to && isEdge(word.at(from)))
        ++from;
    while (to > from && isEdge(word.at(to - 1)))
        --to;
    return word.mid(from, to - from);
}

} // namespace

QStringList searchWords(const QString &query) {
    static const QRegularExpression space(QStringLiteral("\\s+"), QRegularExpression::UseUnicodePropertiesOption);
    QString normalized = query;
    normalized.replace(QChar(0x2019), QLatin1Char('\''));
    const QStringList typed = normalized.toLower().split(space, Qt::SkipEmptyParts);

    QStringList words;
    for (const QString &word : typed) {
        const QString trimmed = trimmedOfPunctuation(word);
        if (!trimmed.isEmpty())
            words.append(trimmed);
    }
    // A query of punctuation alone searches for that punctuation.
    if (words.isEmpty())
        words = typed;
    words.removeDuplicates();

    QStringList telling;
    for (const QString &word : std::as_const(words)) {
        if (characters(word) > 1 && !isFiller(word))
            telling.append(word);
    }
    if (!telling.isEmpty())
        words = telling;
    if (words.size() <= MaxWords)
        return words;

    QStringList longest = words;
    std::stable_sort(longest.begin(), longest.end(),
                     [](const QString &left, const QString &right) { return characters(left) > characters(right); });
    longest = longest.mid(0, MaxWords);
    words.removeIf([&longest](const QString &word) { return !longest.contains(word); });
    return words;
}

QString foldForSearch(const QString &text) {
    QString folded = text.normalized(QString::NormalizationForm_D).toCaseFolded();
    // Only the Latin accent block: in Indic scripts the marks are vowels.
    folded.removeIf([](QChar c) { return c.unicode() >= 0x0300 && c.unicode() <= 0x036F; });
    folded.replace(QChar(0x2019), QLatin1Char('\''));
    return folded;
}

bool everyWordIn(const QStringList &words, const QString &formattedText, const QString &rawText) {
    const QString formatted = foldForSearch(formattedText);
    const QString raw = foldForSearch(rawText);
    return std::all_of(words.begin(), words.end(), [&](const QString &word) {
        const QString needle = foldForSearch(word);
        return formatted.contains(needle) || raw.contains(needle);
    });
}

} // namespace Kivi::Tray
