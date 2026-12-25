#include "ui/tray/tray_popover_window.h"

#include "ui/tray/tray_popover_model.h"

#include <QGuiApplication>
#include <QQmlEngine>
#include <QQuickItem>
#include <QScreen>

#include <LayerShellQt/Window>

namespace Kivi::Tray {

namespace {

constexpr int Gap = 8;
constexpr int MaxHeight = 640;

} // namespace

Qt::Edges popoverEdges(const QPoint &pointer, const QRect &screen) {
    // Without a position, assume the usual place for a tray: top right.
    if (pointer.isNull())
        return Qt::TopEdge | Qt::RightEdge;
    Qt::Edges edges = pointer.y() > screen.center().y() ? Qt::BottomEdge : Qt::TopEdge;
    edges |= pointer.x() < screen.center().x() ? Qt::LeftEdge : Qt::RightEdge;
    return edges;
}

TrayPopoverWindow::TrayPopoverWindow(QQmlEngine *engine, TrayPopoverModel *model, QObject *parent)
    : QObject(parent), m_model(model), m_view(engine, nullptr) {
    m_view.setTitle(QStringLiteral("Kivi"));
    m_view.setFlags(Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint);
    m_view.setColor(Qt::transparent);
    m_view.setResizeMode(QQuickView::SizeViewToRootObject);
    m_view.setInitialProperties({{QStringLiteral("source"), QVariant::fromValue(static_cast<QObject *>(model))}});
    m_view.setSource(QUrl(QStringLiteral("qrc:/tray/BoundTrayPopover.qml")));

    if (QGuiApplication::platformName().startsWith(QLatin1String("wayland"))) {
        if (LayerShellQt::Window *layer = LayerShellQt::Window::get(&m_view)) {
            layer->setScope(QStringLiteral("kivi-tray"));
            layer->setLayer(LayerShellQt::Window::LayerTop);
            layer->setExclusiveZone(0);
            layer->setKeyboardInteractivity(LayerShellQt::Window::KeyboardInteractivityOnDemand);
        }
    }

    connect(model, &TrayPopoverModel::dismissRequested, this, &TrayPopoverWindow::hide);
    connect(&m_view, &QWindow::activeChanged, this, [this] {
        if (m_view.isActive())
            m_hadFocus = true;
        else if (m_hadFocus)
            hide();
    });
    connect(&m_view, &QWindow::heightChanged, this, [this] {
        if (m_view.isVisible())
            place(m_pointer);
    });
}

void TrayPopoverWindow::toggle(const QPoint &pointer) {
    if (m_view.isVisible())
        hide();
    else
        show(pointer);
}

void TrayPopoverWindow::show(const QPoint &pointer) {
    m_pointer = pointer;
    m_hadFocus = false;
    QScreen *screen = QGuiApplication::screenAt(pointer);
    if (!screen)
        screen = QGuiApplication::primaryScreen();
    if (screen) {
        m_view.setScreen(screen);
        if (m_view.rootObject())
            m_view.rootObject()->setProperty("availableHeight",
                                             std::min(MaxHeight, screen->availableGeometry().height() - Gap));
    }
    place(pointer);
    m_view.show();
    place(pointer);
    m_view.requestActivate();
    if (m_view.rootObject())
        QMetaObject::invokeMethod(m_view.rootObject(), "opened");
}

void TrayPopoverWindow::hide() {
    if (!m_view.isVisible())
        return;
    m_view.hide();
    m_model->reset();
}

void TrayPopoverWindow::place(const QPoint &pointer) {
    QScreen *screen = m_view.screen();
    if (!screen)
        return;
    const Qt::Edges edges = popoverEdges(pointer, screen->geometry());

    // A Wayland client cannot choose coordinates; a layer surface anchors to
    // screen edges instead.
    if (QGuiApplication::platformName().startsWith(QLatin1String("wayland"))) {
        if (LayerShellQt::Window *layer = LayerShellQt::Window::get(&m_view)) {
            LayerShellQt::Window::Anchors anchors;
            anchors.setFlag(edges.testFlag(Qt::TopEdge) ? LayerShellQt::Window::AnchorTop
                                                        : LayerShellQt::Window::AnchorBottom);
            anchors.setFlag(edges.testFlag(Qt::LeftEdge) ? LayerShellQt::Window::AnchorLeft
                                                         : LayerShellQt::Window::AnchorRight);
            layer->setAnchors(anchors);
            layer->setMargins(QMargins(Gap, Gap, Gap, Gap));
        }
        return;
    }

    const QRect area = screen->availableGeometry();
    const int x = edges.testFlag(Qt::LeftEdge) ? area.left() + Gap : area.right() - Gap - m_view.width() + 1;
    const int y = edges.testFlag(Qt::TopEdge) ? area.top() + Gap : area.bottom() - Gap - m_view.height() + 1;
    m_view.setPosition(x, y);
}

} // namespace Kivi::Tray
