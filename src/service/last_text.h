#pragma once

#include "store/history.h"
#include "store/text_ring.h"

namespace kivi::service {

// Copies the newest dictated take for the signed-in org and workspace into the ring.
class LastText {
public:
    LastText(store::TextRing &ring, HistoryStore &history);

    void remember();

private:
    store::TextRing &m_ring;
    HistoryStore &m_history;
};

} // namespace kivi::service
