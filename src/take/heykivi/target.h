#pragma once

#include "take/heykivi/field.h"
#include "take/heykivi/rules.h"

#include <QJsonObject>

#include <memory>
#include <optional>

namespace kivi::take::heykivi {

enum class TargetKind {
    None,
    Selection,
    LastDictation,
    FocusedDestination,
    AppBoundDestination,
    UnsafeSurface,
    ShownText,  // Kivi's own answer box
    ChangedField // the field moved on before the request was sent
};

// What an instruction is about, as found when the key went down.
struct Target {
    TargetKind kind = TargetKind::None;
    QString label, text, revisesTurnId;
    std::optional<FocusedWindow> window;
    QString fieldId;
    bool fromCopy = false;
    bool secure = false;
    bool unreadSelection = false;
    std::optional<bool> editable, canReplace;
    std::optional<Keep> refuseRewrite;
    std::shared_ptr<HeldSelection> held;
    QString openingRaw, openingPasted;
    bool openingShown = false;
    QJsonObject screen;
    QString warning;
};

} // namespace kivi::take::heykivi
