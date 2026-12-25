#pragma once

#include <QJsonObject>
#include <QStringList>

#include <functional>

class QCoreApplication;

// The `kivi` command line. What other modules provide is passed in.
namespace kivi::app {

struct Hooks {
    std::function<QJsonObject()> selectionPreview;
    std::function<QJsonObject(const QStringList &args)> contextPreview;
    // Takes the socket and starts serving; false when another service owns it.
    std::function<bool()> daemon;
};

void installQuitSignalHandlers(QCoreApplication &app);

// False for the arguments that open the window or the pill.
bool isCommandLine(const QStringList &args);

int runCli(QCoreApplication &app, const QStringList &args, const Hooks &hooks);

} // namespace kivi::app
