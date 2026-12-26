#pragma once

#include <QString>

// The RemoteDesktop grant, kept so the person is asked only once.
namespace kivi::desktop::portal {

QString savedRestoreToken();

// Each token works once, so the one just handed out replaces the last. True when
// a later session can use it.
bool saveRestoreToken(const QString &token);

} // namespace kivi::desktop::portal
