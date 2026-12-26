#pragma once

#include "ui/theme.h"

#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickItem>
#include <QtTest>

namespace support {

// The item with this objectName anywhere under `from`, or nothing.
inline QQuickItem *item(QQuickItem *from, const QString &name) {
    for (auto *child : from->childItems()) {
        if (child->objectName() == name)
            return child;
        if (auto *found = item(child, name))
            return found;
    }
    return nullptr;
}

} // namespace support
