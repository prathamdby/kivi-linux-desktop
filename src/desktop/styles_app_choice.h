#pragma once

#include <QString>

namespace Kivi {

// Result of accepting a path the user picked for the Styles apps panel.
// Linux accepts a .desktop file or an executable. Windows .lnk shortcuts and
// .exe-only picks are rejected; identity is a desktop id or window class, not
// an exe leaf.
struct StylesAppChoice {
    bool accepted = false;
    QString identityKey;
    QString displayName;
    QString notice;
};

StylesAppChoice acceptStylesAppChoice(const QString &path);

} // namespace Kivi
