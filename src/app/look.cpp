#include "app/look.h"

#include "core/timings.h"

#include <QGuiApplication>
#include <QKeySequence>
#include <QQmlApplicationEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QTimer>

using namespace Qt::StringLiterals;

namespace kivi::app {
namespace {

QQuickWindow *mainWindow(const QQmlApplicationEngine &engine) {
    return qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
}

void press(const QQmlApplicationEngine &engine, const QKeySequence &key) {
    for (QObject *shortcut : engine.rootObjects().constFirst()->findChildren<QObject *>()) {
        if (qstrcmp(shortcut->metaObject()->className(), "QQuickShortcut") == 0
            && shortcut->property("enabled").toBool()
            && QKeySequence(shortcut->property("sequence").toString()) == key) {
            QMetaObject::invokeMethod(shortcut, "activated");
            return;
        }
    }
}

bool shown(const QQuickItem *item) {
    for (; item; item = item->parentItem()) {
        if (!item->isVisible())
            return false;
    }
    return true;
}

// Scrolls every visible flickable under `item`.
void scroll(QQuickItem *item, qreal to) {
    if (item->property("contentY").isValid() && item->property("contentHeight").isValid() && shown(item)) {
        const qreal end = qMax<qreal>(0, item->property("contentHeight").toReal() - item->height());
        item->setProperty("contentY", qMin(to, end));
    }
    for (QQuickItem *child : item->childItems())
        scroll(child, to);
}

} // namespace

void lookAtWindow(QGuiApplication &app, QQmlApplicationEngine &engine, const QString &picture) {
    const auto &timings = Kivi::kTimings.app;
    const QStringList size = qEnvironmentVariable("OMARCHY_LOOK_SIZE").split(u'x');
    if (QQuickWindow *window = mainWindow(engine); window && size.size() == 2)
        window->resize(size.at(0).toInt(), size.at(1).toInt());

    const QStringList keys = qEnvironmentVariable("OMARCHY_LOOK_KEYS").split(u' ', Qt::SkipEmptyParts);
    int at = timings.previewFirstKey;
    for (const QString &key : keys) {
        QTimer::singleShot(at, &app, [&engine, sequence = QKeySequence(key)] { press(engine, sequence); });
        at += timings.previewKeyGap;
    }

    if (qEnvironmentVariableIsSet("OMARCHY_LOOK_SCROLL")) {
        const qreal to = qEnvironmentVariable("OMARCHY_LOOK_SCROLL").toDouble();
        QTimer::singleShot(at + timings.previewKeyGap, &app, [&engine, to] {
            if (QQuickWindow *window = mainWindow(engine))
                scroll(window->contentItem(), to);
        });
    }

    const int delay = qEnvironmentVariableIsSet("OMARCHY_LOOK_DELAY_MS")
                          ? qEnvironmentVariableIntValue("OMARCHY_LOOK_DELAY_MS")
                          : timings.previewShot;
    QTimer::singleShot(at + delay, &app, [&engine, picture] {
        if (QQuickWindow *window = mainWindow(engine))
            window->grabWindow().save(picture);
        QCoreApplication::quit();
    });
}

} // namespace kivi::app
