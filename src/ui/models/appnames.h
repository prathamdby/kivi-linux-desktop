#pragma once

#include <QString>

namespace kivi::ui {

// The saved name, else the installed name, else a readable form of the id.
// There is no table of program names.
struct AppName {
    QString saved;
    QString installed;
    QString id;
};

QString appName(const AppName &app);

} // namespace kivi::ui
