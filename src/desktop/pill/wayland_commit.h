#pragma once

#include <QGuiApplication>
#include <QWindow>

#include <QtGui/qguiapplication_platform.h>

#include <wayland-client.h>

namespace kivi::desktop {

// Layer-shell position, size and keyboard requests sit pending until the surface commits.
inline void commitWaylandWindow(QWindow *window) {
    if (!window || !window->winId())
        return;
    if (!QGuiApplication::platformName().contains(QLatin1String("wayland"), Qt::CaseInsensitive))
        return;
    // On this platform the window id is the wl_surface.
    wl_surface_commit(reinterpret_cast<wl_surface *>(window->winId()));
    auto *app = qobject_cast<QGuiApplication *>(QCoreApplication::instance());
    if (!app)
        return;
    auto *wayland = app->nativeInterface<QNativeInterface::QWaylandApplication>();
    if (wayland && wayland->display())
        wl_display_flush(wayland->display());
}

} // namespace kivi::desktop
