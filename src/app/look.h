#pragma once

#include <QString>

class QGuiApplication;
class QQmlApplicationEngine;

namespace kivi::app {

// `omarchy agent look app` runs the window offscreen with OMARCHY_LOOK_* set, to
// see it without a display: resize, press keys, scroll, save a picture and quit.
void lookAtWindow(QGuiApplication &app, QQmlApplicationEngine &engine, const QString &picture);

} // namespace kivi::app
