#include "desktop/pill/answer.h"

#include "desktop/pill/wayland_commit.h"
#include "desktop/pill/x11_host.h"
#include "desktop/wayland/connection.h"

#include <QGuiApplication>
#include <QPointer>
#include <QScreen>
#include <QTimer>
#include <QWindow>

#include <LayerShellQt/Window>

#include <cstdlib>

using namespace Qt::StringLiterals;

namespace kivi::desktop {
namespace {

bool waylandPlatform() {
    return QGuiApplication::platformName().contains(u"wayland"_s, Qt::CaseInsensitive);
}

bool x11Platform() {
    const QString name = QGuiApplication::platformName();
    return name == u"xcb"_s || name == u"x11"_s;
}

Qt::WindowFlags answerFlags(bool bypass) {
    Qt::WindowFlags flags = Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint | Qt::WindowDoesNotAcceptFocus;
    if (bypass)
        flags |= Qt::X11BypassWindowManagerHint;
    return flags;
}

void anchorAt(LayerShellQt::Window *layer, const QPoint &topLeft) {
    LayerShellQt::Window::Anchors anchors;
    anchors.setFlag(LayerShellQt::Window::AnchorLeft);
    anchors.setFlag(LayerShellQt::Window::AnchorTop);
    layer->setAnchors(anchors);
    layer->setMargins(QMargins(topLeft.x(), topLeft.y(), 0, 0));
}

class X11AnswerSurface : public QObject, public AnswerSurface {
public:
    bool attach(QWindow *window) override {
        if (!window)
            return false;
        m_window = window;
        window->setFlags(answerFlags(true));
        watchX11Stack(window, this, {});
        return true;
    }

    void moveTo(QScreen *screen, const QPoint &topLeft) override {
        if (!m_window || !screen)
            return;
        m_window->setScreen(screen);
        m_window->setPosition(screen->geometry().topLeft() + topLeft);
        if (m_window->isVisible()) {
            raiseX11Window(m_window);
            applyKeyboard();
        } else {
            showMapped();
        }
    }

    void setKeyboard(bool keyboard) override {
        m_keyboard = keyboard;
        applyKeyboard();
    }

private:
    void showMapped() {
        if (!m_window)
            return;
        if (m_window->isVisible())
            m_window->hide();
        m_window->show();
        raiseX11Window(m_window);
        applyKeyboard();
        QTimer::singleShot(0, this, [this] {
            raiseX11Window(m_window);
            applyKeyboard();
        });
    }

    void applyKeyboard() {
        const X11Window x11 = x11Window(m_window);
        if (!x11.connection)
            return;
        if (m_keyboard) {
            if (!m_held)
                rememberFocus(x11);
            xcb_set_input_focus(x11.connection, XCB_INPUT_FOCUS_POINTER_ROOT, x11.id, XCB_CURRENT_TIME);
            m_held = true;
        } else if (m_held) {
            if (m_previous)
                xcb_set_input_focus(x11.connection, XCB_INPUT_FOCUS_POINTER_ROOT, m_previous, XCB_CURRENT_TIME);
            m_previous = 0;
            m_held = false;
        }
        xcb_flush(x11.connection);
    }

    void rememberFocus(const X11Window &x11) {
        xcb_get_input_focus_reply_t *reply =
            xcb_get_input_focus_reply(x11.connection, xcb_get_input_focus(x11.connection), nullptr);
        if (!reply)
            return;
        if (reply->focus > 1 && reply->focus != x11.id)
            m_previous = reply->focus;
        free(reply);
    }

    QPointer<QWindow> m_window;
    xcb_window_t m_previous = 0;
    bool m_keyboard = false;
    bool m_held = false;
};

class LayerAnswerSurface : public QObject, public AnswerSurface {
public:
    bool attach(QWindow *window) override {
        if (!window)
            return false;
        m_window = window;
        window->setFlags(answerFlags(false));
        m_layer = LayerShellQt::Window::get(window);
        if (!m_layer)
            return false;
        m_layer->setLayer(LayerShellQt::Window::LayerOverlay);
        m_layer->setScope(u"kivi-answer"_s);
        m_layer->setExclusiveZone(0);
        m_layer->setKeyboardInteractivity(LayerShellQt::Window::KeyboardInteractivityNone);
        m_layer->setActivateOnShow(false);
        m_layer->setCloseOnDismissed(false);
        connect(window, &QWindow::widthChanged, this, [this] { followSize(); });
        connect(window, &QWindow::heightChanged, this, [this] { followSize(); });
        return true;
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
        m_layer->setDesiredSize(m_window->size());
        anchorAt(m_layer, topLeft);
        if (!shown || screenChanged) {
            if (shown)
                m_window->hide();
            m_window->show();
        }
        commitWaylandWindow(m_window);
    }

    void setKeyboard(bool keyboard) override {
        if (!m_layer)
            return;
        m_layer->setKeyboardInteractivity(keyboard ? LayerShellQt::Window::KeyboardInteractivityExclusive
                                                   : LayerShellQt::Window::KeyboardInteractivityNone);
        if (m_window && m_window->isVisible())
            commitWaylandWindow(m_window);
    }

private:
    void followSize() {
        if (!m_layer || !m_window || m_window->size().isEmpty())
            return;
        m_layer->setDesiredSize(m_window->size());
        if (m_window->isVisible())
            commitWaylandWindow(m_window);
    }

    QPointer<QWindow> m_window;
    QPointer<LayerShellQt::Window> m_layer;
};

} // namespace

std::unique_ptr<AnswerSurface> makeAnswerSurface() {
    if (waylandPlatform()) {
        const auto connection = WaylandConnection::open();
        if (!connection || !connection->has("zwlr_layer_shell_v1"))
            return nullptr;
        return std::make_unique<LayerAnswerSurface>();
    }
    if (x11Platform())
        return std::make_unique<X11AnswerSurface>();
    return nullptr;
}

} // namespace kivi::desktop
