#pragma once

#include "desktop/a11y/walk.h"

#include "core/types.h"

#include <QList>
#include <QString>

#include <optional>

namespace kivi::desktop {

struct Node {
    Ref ref;
    QString role;
    QList<uint> states;
    QString title;
    QString description;
    QString identifier;
    bool secure = false;
    QString id() const { return ref.service + QLatin1Char('|') + ref.path; }
};

std::optional<Node> focusedNode(Budget &budget, const Target &target);
FieldState readField(Budget &budget, const Target &target, const Node &node);
bool selectInField(Budget &budget, const std::optional<FocusedWindow> &window, const QString &fieldId, int start,
                   int length);

} // namespace kivi::desktop
