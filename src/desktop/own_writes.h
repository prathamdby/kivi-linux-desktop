#pragma once

#include "desktop/backends.h"

#include <QList>
#include <QMutex>
#include <QPair>

namespace kivi::desktop {

// What Kivi itself put on the clipboard lately, which history must not record.
// Safe to ask from another thread.
class OwnWrites {
public:
    void add(const QString &text);
    void add(const Formats &formats);
    void removeLast();
    bool contains(const QString &text) const;

private:
    mutable QMutex m_lock;
    QList<QPair<qint64, QString>> m_written;
};

} // namespace kivi::desktop
