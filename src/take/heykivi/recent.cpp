#include "take/heykivi/recent.h"

#include <QDateTime>

namespace kivi::take::heykivi {

void Recent::dictated(const FocusedWindow &window, const QString &raw, const QString &pasted) {
    if (pasted.isEmpty() || m_desktop.isKivi(window) || m_desktop.isTerminal(window) || m_desktop.isSensitive(window))
        return;
    const Dictation dictation{window.appId, {}, raw, pasted, {}, QDateTime::currentMSecsSinceEpoch()};
    m_dictations.remember(dictation);
    m_desktop.focusedField(window, m_reads.get(), [this, dictation](const FieldState &field) {
        const auto current = m_dictations.find(dictation.appId, dictation.at);
        if (!current || current->at != dictation.at || current->pasted != dictation.pasted)
            return;
        if (field.secure || field.terminal) {
            m_dictations.forget(dictation.appId);
        } else if (field.answered) {
            Dictation read = dictation;
            read.fieldId = field.id;
            if (field.value && field.value->contains(dictation.pasted))
                read.valueAfter = *field.value;
            m_dictations.remember(read);
        }
    });
}

void Recent::wroteOver(const QString &windowId, const QString &fieldId, const QString &text) {
    m_spent = {windowId, fieldId, text, {}};
    m_spent.since.start();
}

void Recent::clear() {
    m_reads = std::make_unique<QObject>();
    m_dictations.clear();
}

} // namespace kivi::take::heykivi
