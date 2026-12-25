#pragma once

#include "ui/backend.h"
#include "ui/theme.h"
#include "ui/translator.h"

#include <QColor>
#include <QCoreApplication>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickWindow>
#include <QtTest>

#include <cmath>

namespace support {

inline double contrastRatio(const QColor &a, const QColor &b) {
    const auto luminance = [](const QColor &color) {
        const auto linear = [](double value) {
            return value <= 0.04045 ? value / 12.92 : std::pow((value + 0.055) / 1.055, 2.4);
        };
        return 0.2126 * linear(color.redF()) + 0.7152 * linear(color.greenF())
               + 0.0722 * linear(color.blueF());
    };
    const double left = luminance(a);
    const double right = luminance(b);
    return (qMax(left, right) + 0.05) / (qMin(left, right) + 0.05);
}

inline QQuickItem *item(QQuickItem *from, const QString &name) {
    for (auto *child : from->childItems()) {
        if (child->objectName() == name)
            return child;
        if (auto *found = item(child, name))
            return found;
    }
    return nullptr;
}

inline QQuickWindow *loadMain(QQmlApplicationEngine &engine, Translator &translator, Theme &theme, Backend &backend) {
    engine.rootContext()->setContextProperty(QStringLiteral("translator"), &translator);
    engine.rootContext()->setContextProperty(QStringLiteral("theme"), &theme);
    engine.rootContext()->setContextProperty(QStringLiteral("backend"), &backend);
    engine.load(QUrl(QStringLiteral("qrc:/Main.qml")));
    return engine.rootObjects().isEmpty() ? nullptr
                                          : qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
}

// Main.qml bound to the running daemon.
struct AppWindow {
    explicit AppWindow(const QString &dir) : translator(dir + "/language"), theme(dir + "/theme") {
        QCoreApplication::installTranslator(&translator);
        backend.connectToDaemon();
        engine.rootContext()->setContextProperty(QStringLiteral("translator"), &translator);
        engine.rootContext()->setContextProperty(QStringLiteral("theme"), &theme);
        engine.rootContext()->setContextProperty(QStringLiteral("backend"), &backend);
    }
    ~AppWindow() {
        if (window) {
            window->contentItem()->forceActiveFocus(Qt::OtherFocusReason);
            QTest::qWait(100);
        }
        QCoreApplication::removeTranslator(&translator);
    }
    bool open() {
        if (!QTest::qWaitFor([this] { return backend.connected(); }, 2000))
            return false;
        engine.load(QUrl(QStringLiteral("qrc:/Main.qml")));
        if (engine.rootObjects().isEmpty())
            return false;
        window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        if (!window || !QTest::qWaitForWindowExposed(window))
            return false;
        window->requestActivate();
        return QTest::qWaitForWindowActive(window);
    }

    Translator translator;
    Theme theme;
    Backend backend;
    QQmlApplicationEngine engine;
    QQuickWindow *window = nullptr;
};

} // namespace support
