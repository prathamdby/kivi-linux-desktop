#pragma once

#include "core/ports.h"
#include "take/heykivi/rules.h"

#include <QElapsedTimer>
#include <QObject>

#include <memory>

namespace kivi::take::heykivi {

// A selection that has just been written over. A desktop can go on reporting it
// for a moment, and it must not be rewritten twice.
struct SpentSelection {
    QString windowId, fieldId, text;
    QElapsedTimer since;

    bool matches(const QString &window, const QString &field, const QString &selection, int forMs) const {
        return since.isValid() && !since.hasExpired(forMs) && window == windowId && field == fieldId
               && selection == text;
    }
};

// What has just been typed into other apps, by dictation or by Hey Kivi.
class Recent {
public:
    explicit Recent(DesktopPort &desktop) : m_desktop(desktop) {}

    void dictated(const FocusedWindow &window, const QString &raw, const QString &pasted);
    void wroteOver(const QString &windowId, const QString &fieldId, const QString &text);
    void clear();

    LastDictations &dictations() { return m_dictations; }
    const SpentSelection &spent() const { return m_spent; }

private:
    DesktopPort &m_desktop;
    LastDictations m_dictations;
    SpentSelection m_spent;
    std::unique_ptr<QObject> m_reads = std::make_unique<QObject>();
};

} // namespace kivi::take::heykivi
