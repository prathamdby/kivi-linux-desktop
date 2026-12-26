#include "desktop/pill/surface.h"

#include "desktop/pill/wayland_commit.h"
#include "desktop/pill/x11_host.h"
#include "desktop/wayland/connection.h"

#include <QByteArray>
#include <QGuiApplication>
#include <QPointer>
#include <QScreen>
#include <QTimer>
#include <QWindow>

#include <LayerShellQt/Window>

using namespace Qt::StringLiterals;

namespace kivi::desktop {
namespace {

bool namesGnome(const QByteArray &value) {
    for (const QByteArray &part : value.toLower().split(':')) {
        if (part.startsWith("gnome"))
            return true;
    }
    return false;
}

bool gnomeSession() {
    return namesGnome(qgetenv("XDG_CURRENT_DESKTOP")) || namesGnome(qgetenv("XDG_SESSION_DESKTOP"));
}

bool waylandPlatform() {
    return QGuiApplication::platformName().contains(u"wayland"_s, Qt::CaseInsensitive);
}

bool x11Platform() {
    const QString name = QGuiApplication::platformName();
    return name == u"xcb"_s || name == u"x11"_s;
}

Qt::WindowFlags pillFlags(bool clickThrough, bool bypass) {
    Qt::WindowFlags flags = Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint | Qt::WindowDoesNotAcceptFocus;
    if (bypass)
        flags |= Qt::X11BypassWindowManagerHint;
    if (clickThrough)
        flags |= Qt::WindowTransparentForInput;
    return flags;
}

void setClickThrough(QWindow *window, bool through, bool bypass) {
    if (!window || window->flags().testFlag(Qt::WindowTransparentForInput) == through)
        return;
    window->setFlags(pillFlags(through, bypass));
}

// Layer-shell has no free position. Left and top anchors plus margins are the screen-local point.
void anchorAt(LayerShellQt::Window *layer, const QPoint &topLeft) {
    LayerShellQt::Window::Anchors anchors;
    anchors.setFlag(LayerShellQt::Window::AnchorLeft);
    anchors.setFlag(LayerShellQt::Window::AnchorTop);
    layer->setAnchors(anchors);
    layer->setMargins(QMargins(topLeft.x(), topLeft.y(), 0, 0));
}

// Qt treats an empty mask as the whole window. Click-through is the flag, not that mask.
void applyWaylandInput(QWindow *window, const QRegion &region) {
    if (!window)
        return;
    const bool through = region.isEmpty();
    if (!through)
        window->setMask(region);
    setClickThrough(window, through, false);
    if (through)
        window->setMask({});
    if (window->isVisible())
        commitWaylandWindow(window);
}

struct Capsule {
    QRect rect;
    QRect appliedRect;
    int radius = 0;
    int appliedRadius = 0;
    bool shown = true;
    bool appliedShown = true;
    bool has = false;
    bool applied = false;
    bool compositor = false;
};

class X11PillSurface : public QObject, public PillSurface {
public:
    bool attach(QWindow *window) override {
        if (!window)
            return false;
        m_window = window;
        window->setFlags(pillFlags(m_input.isEmpty(), true));
        watchX11Stack(window, this, [this] { reapply(true); });
        return true;
    }

    void place(QScreen *screen, bool top, const QSize &size, const QMargins &margins) override {
        if (!m_window || !screen)
            return;
        m_window->setScreen(screen);
        m_window->resize(size);
        const QRect area = screen->geometry();
        const int y = top ? area.y() + margins.top() : area.y() + area.height() - margins.bottom() - size.height();
        m_window->setPosition(area.x() + margins.left(), y);
        showMapped();
    }

    void moveTo(QScreen *screen, const QPoint &topLeft) override {
        if (!m_window || !screen)
            return;
        m_window->setScreen(screen);
        m_window->setPosition(screen->geometry().topLeft() + topLeft);
        if (m_window->isVisible())
            reapply(true);
        else
            showMapped();
    }

    void setInputRegion(const QRegion &region) override {
        m_input = region;
        setClickThrough(m_window, m_input.isEmpty(), true);
        applyInput(true);
    }

    void setCapsule(const QRect &rect, int radius, bool shown) override {
        if (m_capsule.has && rect == m_capsule.rect && radius == m_capsule.radius && shown == m_capsule.shown)
            return;
        m_capsule.rect = rect;
        m_capsule.radius = radius;
        m_capsule.shown = shown;
        m_capsule.has = true;
        applyCapsule(false);
    }

private:
    void showMapped() {
        if (!m_window)
            return;
        if (m_window->isVisible())
            m_window->hide();
        m_window->show();
        reapply(true);
        // Mapping clears a shape set before the window is mapped.
        QTimer::singleShot(0, this, [this] { reapply(true); });
    }

    void reapply(bool mappedAgain) {
        if (!m_window || !m_window->winId())
            return;
        setClickThrough(m_window, m_input.isEmpty(), true);
        raiseX11Window(m_window);
        if (m_capsule.has)
            applyCapsule(mappedAgain);
        applyInput(mappedAgain);
    }

    void applyCapsule(bool mappedAgain) {
        if (!m_capsule.has || !m_window || !m_window->winId())
            return;
        if (m_capsule.shown && m_capsule.rect.isEmpty())
            return;
        if (!x11Window(m_window).connection)
            return;
        const bool compositor = x11CompositorRunning(m_window);
        if (!mappedAgain && m_capsule.applied && m_capsule.appliedRect == m_capsule.rect
            && m_capsule.appliedRadius == m_capsule.radius && m_capsule.shown == m_capsule.appliedShown
            && m_capsule.compositor == compositor)
            return;
        applyX11Capsule(m_window, m_capsule.rect, m_capsule.radius, m_capsule.shown);
        m_capsule.appliedRect = m_capsule.rect;
        m_capsule.appliedRadius = m_capsule.radius;
        m_capsule.appliedShown = m_capsule.shown;
        m_capsule.compositor = compositor;
        m_capsule.applied = true;
    }

    void applyInput(bool mappedAgain) {
        if (!m_window || !m_window->winId())
            return;
        if (!mappedAgain && m_inputApplied && m_appliedInput == m_input)
            return;
        applyX11Input(m_window, m_input);
        m_appliedInput = m_input;
        m_inputApplied = true;
    }

    QPointer<QWindow> m_window;
    Capsule m_capsule;
    QRegion m_input;
    QRegion m_appliedInput;
    bool m_inputApplied = false;
};

class LayerPillSurface : public PillSurface {
public:
    bool attach(QWindow *window) override {
        if (!window)
            return false;
        m_window = window;
        window->setFlags(pillFlags(true, false));
        m_layer = LayerShellQt::Window::get(window);
        if (!m_layer)
            return false;
        m_layer->setLayer(LayerShellQt::Window::LayerOverlay);
        m_layer->setScope(u"kivi-pill"_s);
        m_layer->setExclusiveZone(0);
        m_layer->setKeyboardInteractivity(LayerShellQt::Window::KeyboardInteractivityNone);
        m_layer->setActivateOnShow(false);
        m_layer->setCloseOnDismissed(false);
        return true;
    }

    void place(QScreen *screen, bool top, const QSize &size, const QMargins &margins) override {
        if (!m_window || !m_layer || !screen)
            return;
        m_window->setScreen(screen);
        m_window->resize(size);
        m_layer->setDesiredSize(size);
        m_layer->setScreen(screen);
        LayerShellQt::Window::Anchors anchors;
        anchors.setFlag(LayerShellQt::Window::AnchorLeft);
        anchors.setFlag(top ? LayerShellQt::Window::AnchorTop : LayerShellQt::Window::AnchorBottom);
        m_layer->setAnchors(anchors);
        m_layer->setMargins(margins);
        if (m_window->isVisible())
            m_window->hide();
        m_window->show();
        applyWaylandInput(m_window, m_input);
    }

    void moveTo(QScreen *screen, const QPoint &topLeft) override {
        if (!m_window || !m_layer || !screen)
            return;
        const bool shown = m_window->isVisible();
        const bool screenChanged = m_layer->screen() != screen;
        m_window->setScreen(screen);
        m_layer->setScreen(screen);
        // Changing anchors with a null desired size asks the compositor for width 0.
        if (m_window->size().isEmpty())
            return;
        if (m_layer->desiredSize().isEmpty())
            m_layer->setDesiredSize(m_window->size());
        anchorAt(m_layer, topLeft);
        // The output is bound only when the shell surface is created.
        if (!shown || screenChanged) {
            if (shown)
                m_window->hide();
            m_window->show();
        } else {
            commitWaylandWindow(m_window);
        }
        applyWaylandInput(m_window, m_input);
    }

    void setInputRegion(const QRegion &region) override {
        m_input = region;
        applyWaylandInput(m_window, m_input);
    }

private:
    QPointer<QWindow> m_window;
    QPointer<LayerShellQt::Window> m_layer;
    QRegion m_input;
};

} // namespace

void preparePillPlatform() {
    const QByteArray platform = qgetenv("QT_QPA_PLATFORM");
    if (!platform.isEmpty() && !platform.startsWith("wayland"))
        return;
    // A GNOME Wayland window takes focus and sits under the app. XWayland does not.
    if (qgetenv("WAYLAND_DISPLAY").isEmpty() || qgetenv("DISPLAY").isEmpty() || !gnomeSession())
        return;
    qputenv("QT_QPA_PLATFORM", "xcb");
}

std::unique_ptr<PillSurface> makePillSurface() {
    if (waylandPlatform()) {
        const auto connection = WaylandConnection::open();
        if (!connection || !connection->has("zwlr_layer_shell_v1"))
            return nullptr;
        return std::make_unique<LayerPillSurface>();
    }
    if (x11Platform())
        return std::make_unique<X11PillSurface>();
    return nullptr;
}

} // namespace kivi::desktop
