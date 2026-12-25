#pragma once

#include <QVariantList>

namespace kivi::ui {

// One page of a list the caller already loaded. It does not fetch.
class ListPage {
public:
    struct Pager {
        bool earlier = false;
        bool newer = false;
    };

    explicit ListPage(int pageSize, int windowSize);

    void setTotal(int total) { m_total = total; }
    void setOffset(int offset) { m_offset = offset; }

    int offset() const { return m_offset; }
    int total() const { return m_total; }

    void resolve(int fetchLimit, int page, int windowOffset, bool rolling);
    void moveEarlier();
    void moveNewer();

    Pager pager(int visibleCount) const;
    QVariantList rows(const QVariantList &loaded) const;

private:
    int m_pageSize;
    int m_windowSize;
    int m_offset = 0;
    int m_total = 0;
};

} // namespace kivi::ui
