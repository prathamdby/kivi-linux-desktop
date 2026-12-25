#include "service/last_text.h"

using namespace Qt::StringLiterals;

namespace kivi::service {

LastText::LastText(store::TextRing &ring, HistoryStore &history) : m_ring(ring), m_history(history) {}

void LastText::remember() {
    if (m_history.owner().isEmpty())
        return;
    const QString org = m_history.orgId();
    const QString workspace = m_history.workspaceId();
    const QVariantList rows = m_history.list(20);
    for (const QVariant &value : rows) {
        const QVariantMap row = value.toMap();
        const QString mode = row.value(u"mode"_s).toString();
        if (mode != u"dictate"_s && mode != u"edit"_s && mode != u"dictateEdit"_s)
            continue;
        const QString status = row.value(u"status"_s).toString();
        if (status == u"rawOnly"_s || status == u"audioPending"_s)
            continue;
        const std::optional<TakeRecord> found = m_history.find(row.value(u"id"_s).toString());
        if (!found || found->orgId != org || found->workspaceId != workspace)
            continue;
        const QString text = found->formattedText.trimmed().isEmpty() ? found->rawText : found->formattedText;
        if (text.trimmed().isEmpty())
            continue;
        m_ring.remember(text, found->createdAt);
        return;
    }
}

} // namespace kivi::service
