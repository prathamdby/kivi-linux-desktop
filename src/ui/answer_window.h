#pragma once

#include <QObject>
#include <QPoint>
#include <QQuickView>

class QQmlContext;
class QScreen;

namespace kivi::ui {

class HeyKiviModel;
class SettingsModel;

// The answer box in a window of its own, at the pill's edge of the screen. It takes the keyboard only
// while the person is typing in it, so that the app Hey Kivi writes into keeps the focus.
class AnswerWindow : public QObject {
    Q_OBJECT

public:
    // `pill` lends the theme and the translator the box is drawn with.
    AnswerWindow(const QQmlContext &pill, HeyKiviModel &model, const SettingsModel &settings,
                 QObject *parent = nullptr);

private slots:
    void follow(); // shows or hides the window, and puts it where it belongs
    void followTyping();

private:
    void moveTo(QScreen *screen, const QPoint &topLeft);
    void setKeyboard(bool on);

    HeyKiviModel &m_model;
    const SettingsModel &m_settings;
    QQuickView m_view;
};

} // namespace kivi::ui
