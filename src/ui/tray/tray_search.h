#pragma once

#include <QString>
#include <QStringList>

// The tray's search, matching what the Windows popover finds.
namespace Kivi::Tray {

// The words a query searches for: at most four, without edge punctuation and,
// unless nothing else is left, without single letters and filler words.
QStringList searchWords(const QString &query);

// `text` ready for comparing: curly apostrophes, case and Latin accents folded.
QString foldForSearch(const QString &text);

// Whether each word appears in the formatted or the raw text.
bool everyWordIn(const QStringList &words, const QString &formattedText, const QString &rawText);

} // namespace Kivi::Tray
