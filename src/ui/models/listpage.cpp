#include "ui/models/listpage.h"

#include <algorithm>

namespace kivi::ui {

namespace {

int resolvedOffset(int total, int fetchLimit, int page, int windowOffset, bool rolling) {
    if (fetchLimit <= 0)
        return 0;
    if (rolling) {
        if (windowOffset < total)
            return windowOffset;
        return std::max(0, total - std::min(fetchLimit, total));
    }
    const qint64 limit = fetchLimit;
    const qint64 pages = std::max(qint64{1}, (qint64{total} + limit - 1) / limit);
    const qint64 index = std::min(std::max(qint64{0}, qint64{page}), pages - 1);
    return static_cast<int>(index * limit);
}

int earlierOffset(int currentOffset, int total, int windowSize, int pageSize) {
    const qint64 end = std::max(qint64{0}, qint64{total} - windowSize);
    const qint64 step = std::max(qint64{0}, qint64{currentOffset}) + pageSize;
    return static_cast<int>(std::min(end, step));
}

int newerOffset(int currentOffset, int pageSize) {
    return static_cast<int>(std::max(qint64{0}, qint64{currentOffset} - pageSize));
}

bool canLoadEarlier(int offset, int visibleCount, int total) {
    const qint64 covered = std::max(qint64{0}, qint64{offset}) + std::max(qint64{0}, qint64{visibleCount});
    return covered < std::max(0, total);
}

bool canLoadNewer(int offset) {
    return offset > 0;
}

} // namespace

ListPage::ListPage(int pageSize, int windowSize) : m_pageSize(pageSize), m_windowSize(windowSize) {}

void ListPage::resolve(int fetchLimit, int page, int windowOffset, bool rolling) {
    m_offset = resolvedOffset(m_total, fetchLimit, page, windowOffset, rolling);
}

void ListPage::moveEarlier() {
    m_offset = earlierOffset(m_offset, m_total, m_windowSize, m_pageSize);
}

void ListPage::moveNewer() {
    m_offset = newerOffset(m_offset, m_pageSize);
}

ListPage::Pager ListPage::pager(int visibleCount) const {
    return {canLoadEarlier(m_offset, visibleCount, m_total), canLoadNewer(m_offset)};
}

QVariantList ListPage::rows(const QVariantList &loaded) const {
    if (m_pageSize <= 0)
        return {};
    const int start = std::max(0, m_offset);
    if (start >= loaded.size())
        return {};
    return loaded.mid(start, m_pageSize);
}

} // namespace kivi::ui
