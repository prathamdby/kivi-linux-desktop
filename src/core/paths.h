#pragma once

#include <QString>

// Where Kivi keeps its state. Every location can be redirected through the
// environment so tests run against a temporary directory and never touch the
// user's real settings, history, or sign-in.
namespace KiviPaths {

QString configDir();
QString dataDir();
QString runtimeDir();
QString socketPath();
QString settingsFile();
QString credentialsFile();
QString historyFile();
QString textRingFile();

// Creates a directory and every missing parent.
void ensureDir(const QString &path);

} // namespace KiviPaths
