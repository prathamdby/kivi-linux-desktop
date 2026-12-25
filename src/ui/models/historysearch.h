#pragma once

#include "ui/models/historytake.h"

#include <QString>
#include <QStringList>
#include <QVector>

namespace kivi::ui {

// A stretch of a text that a search word covers.
struct HistoryMark {
    int start = 0;
    int length = 0;
};

// Search words for one history query. The query is capped, edge marks on a word are
// trimmed, and stop words are dropped unless that leaves nothing. A word matches the
// take when it occurs in the take's text with case and nonspacing marks ignored.
class HistorySearch {
public:
    explicit HistorySearch(const QString &query);

    bool matches(const HistoryTake &take) const;
    // Where the words occur in text, in order, with overlaps joined.
    QVector<HistoryMark> marks(const QString &text) const;
    bool empty() const;
    QString query() const { return m_query; }

private:
    QString m_query;
    QStringList m_words;
};

} // namespace kivi::ui
