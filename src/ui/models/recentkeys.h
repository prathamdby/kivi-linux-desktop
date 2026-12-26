#pragma once

#include <QString>
#include <QStringList>

namespace kivi::ui {

struct RecentKeyDecision {
    bool handled = false;
    bool selectionChanged = false;
    QString selectedId;
    bool copy = false;
    bool open = false;
};

// What a key does to the selection. key is Qt::Key. modifiers is Qt::KeyboardModifiers.
// Text-box focus is the page's guard, not this class's.
class RecentKeys {
public:
    static RecentKeyDecision decide(int key, int modifiers, const QStringList &shownIds, const QString &selectedId,
                                    bool selectedHasCopy);

private:
    RecentKeys() = delete;
};

} // namespace kivi::ui
