#include "ui/answer_window.h"

#include "desktop/pill/answer.h"
#include "ui/models/heykivimodel.h"
#include "ui/models/settingsmodel.h"
#include "ui/pill.h"
#include "ui/translator.h"

#include <QCursor>
#include <QGuiApplication>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickItem>
#include <QScreen>

using namespace Qt::StringLiterals;

namespace kivi::ui {

namespace {

constexpr int kAbovePill = 8;
constexpr Qt::WindowFlags kFlags = Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint;

} // namespace

AnswerWindow::AnswerWindow(const QQmlContext &pill, HeyKiviModel &model, const SettingsModel &settings,
                           QObject *parent)
    : QObject(parent), m_model(model), m_settings(settings) {
    m_view.setColor(Qt::transparent);
    m_view.setTitle(u"Kivi"_s);
    m_view.setFlags(kFlags | Qt::WindowDoesNotAcceptFocus);
    m_view.setResizeMode(QQuickView::SizeViewToRootObject);
    QObject *translator = pill.contextProperty(u"translator"_s).value<QObject *>();
    m_view.rootContext()->setContextProperty(u"theme"_s, pill.contextProperty(u"theme"_s));
    m_view.rootContext()->setContextProperty(u"heyKiviModel"_s, &model);
    if (auto *language = qobject_cast<Translator *>(translator))
        connect(language, &Translator::changed, m_view.engine(), &QQmlEngine::retranslate);
    m_view.setSource(QUrl(u"qrc:/heykivi/BoxHost.qml"_s));
    if (!m_view.rootObject())
        return;
    m_surface = desktop::makeAnswerSurface();
    if (m_surface && !m_surface->attach(&m_view))
        m_surface.reset();

    connect(&model, &HeyKiviModel::boxChanged, this, &AnswerWindow::follow);
    connect(&settings, &SettingsModel::changed, this, &AnswerWindow::follow);
    connect(&m_view, &QWindow::heightChanged, this, &AnswerWindow::follow);
    connect(&m_view, &QWindow::widthChanged, this, &AnswerWindow::follow);
    connect(m_view.rootObject(), SIGNAL(typingChanged()), this, SLOT(followTyping()));
    follow();
}

AnswerWindow::~AnswerWindow() = default;

void AnswerWindow::follow() {
    if (!m_model.box().value(u"open"_s).toBool()) {
        setKeyboard(false);
        m_view.hide();
        return;
    }
    QScreen *screen = QGuiApplication::screenAt(QCursor::pos());
    if (!screen)
        screen = QGuiApplication::primaryScreen();
    if (!screen)
        return;
    const QRect area = screen->geometry();
    const bool top = m_settings.pillPosition() == "top"_L1;
    const double scale = m_settings.pillScale();
    const QMargins pill = KiviPill::layerMargins(scale, top, area.width());
    const int clear = (top ? pill.top() : pill.bottom()) + KiviPill::windowSize(scale).height() + kAbovePill;
    const int y = top ? clear : area.height() - clear - m_view.height();
    showAt(screen, {(area.width() - m_view.width()) / 2, y});
}

void AnswerWindow::followTyping() {
    setKeyboard(m_view.rootObject()->property("typing").toBool());
}

void AnswerWindow::showAt(QScreen *screen, const QPoint &topLeft) {
    if (m_surface) {
        m_surface->moveTo(screen, topLeft);
        return;
    }
    m_view.setScreen(screen);
    m_view.setPosition(screen->geometry().topLeft() + topLeft);
    m_view.show();
}

void AnswerWindow::setKeyboard(bool on) {
    if (m_surface) {
        m_surface->setKeyboard(on);
        return;
    }
    const Qt::WindowFlags wanted = on ? kFlags : kFlags | Qt::WindowDoesNotAcceptFocus;
    if (m_view.flags() == wanted)
        return;
    m_view.setFlags(wanted);
    if (on)
        m_view.requestActivate();
}

} // namespace kivi::ui
