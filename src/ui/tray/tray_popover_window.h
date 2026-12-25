#pragma once

#include <QObject>
#include <QPoint>
#include <QQuickView>
#include <QRect>

class QQmlEngine;

namespace Kivi::Tray {

class TrayPopoverModel;

// Which screen corner the popover hangs from: the one nearest the click.
Qt::Edges popoverEdges(const QPoint &pointer, const QRect &screen);

// Top-left of the popover so its right edge meets the pointer and its bottom
// sits 8 px above, then both axes stay 4 px inside the work area.
QPoint popoverPosition(const QPoint &pointer, const QRect &workArea, int width, int height);

// The window around the popover. It opens beside the tray icon and closes on
// Escape, on losing focus and when one of its links is followed.
class TrayPopoverWindow : public QObject {
    Q_OBJECT
public:
    // `engine` provides the `theme` context property.
    TrayPopoverWindow(QQmlEngine *engine, TrayPopoverModel *model, QObject *parent = nullptr);

    bool visible() const { return m_view.isVisible(); }
    // `pointer` is where the icon was clicked, (0, 0) when the desktop does not say.
    void toggle(const QPoint &pointer);
    void hide();

    QQuickView *view() { return &m_view; }

private:
    void show(const QPoint &pointer);
    void place(const QPoint &pointer);

    TrayPopoverModel *m_model;
    QQuickView m_view;
    bool m_hadFocus = false;
    QPoint m_pointer;
};

} // namespace Kivi::Tray
