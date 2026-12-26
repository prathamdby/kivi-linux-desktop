#include "ui/pill_window.h"

#include "core/paths.h"
#include "desktop/targets.h"
#include "ipc/client.h"
#include "ui/models/models.h"
#include "ui/theme.h"
#include "ui/translator.h"

#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickView>
#include <QTextStream>
#include <QTimer>
#include <QUrl>
#include <QVariant>

namespace kivi::ui {
namespace {

QString cannotShowPill() {
    return QCoreApplication::translate(
        "Desktop", QT_TRANSLATE_NOOP("Desktop", "Kivi can't show the pill on this desktop."));
}

void applyLayout(QQmlContext &context, PillPlacement &placement) {
    bool top = false;
    double scale = 1.3;
    if (QObject *settings = context.contextProperty(QStringLiteral("settingsModel")).value<QObject *>()) {
        const QString position = settings->property("pillPosition").toString();
        if (!position.isEmpty())
            top = position == QLatin1String("top");
        const QVariant scaleValue = settings->property("pillScale");
        if (scaleValue.canConvert<double>() && scaleValue.toDouble() > 0)
            scale = scaleValue.toDouble();
    }
    placement.setLayout(top, scale);
}

} // namespace

std::unique_ptr<Theme> makePillTheme(const QString &directory, kivi::desktop::Compositor &compositor, QObject *parent) {
    return std::make_unique<Theme>(directory, &compositor, parent);
}

void followCapsule(QQuickWindow &window, kivi::desktop::PillSurface &surface) {
    QQuickItem *root = window.contentItem();
    if (!root)
        return;
    // The body is sized by restW/restH or takeW/takeH, so its geometry is the capsule.
    QQuickItem *capsule = root->findChild<QQuickItem *>(QStringLiteral("capsule"));
    if (!capsule)
        return;
    QQuickItem *pill = capsule->parentItem();
    auto push = [&surface, capsule, pill] {
        // Empty the shape only at opacity 0, so a fade-out stays visible until it ends.
        const bool shown = !pill || !qFuzzyIsNull(pill->opacity());
        if (!shown) {
            surface.setCapsule(QRect(), 0, false);
            return;
        }
        if (capsule->width() <= 0 || capsule->height() <= 0)
            return;
        const QPointF topLeft = capsule->mapToScene(QPointF(0, 0));
        const QRect rect(qRound(topLeft.x()), qRound(topLeft.y()), qRound(capsule->width()),
                         qRound(capsule->height()));
        surface.setCapsule(rect, qRound(capsule->property("radius").toReal()), true);
    };
    push();
    QObject::connect(capsule, &QQuickItem::widthChanged, &window, push);
    QObject::connect(capsule, &QQuickItem::heightChanged, &window, push);
    QObject::connect(capsule, &QQuickItem::xChanged, &window, push);
    QObject::connect(capsule, &QQuickItem::yChanged, &window, push);
    if (pill)
        QObject::connect(pill, &QQuickItem::opacityChanged, &window, push);
}

int runPill(QGuiApplication &app) {
    app.setDesktopFileName(QString::fromLatin1(kivi::desktop::kAppId));
    app.setQuitOnLastWindowClosed(false);

    Translator translator;
    app.installTranslator(&translator);

    KiviPaths::ensureDir(KiviPaths::runtimeDir());
    QLockFile lock(KiviPaths::runtimeDir() + QStringLiteral("/pill.lock"));
    if (!takePillLock(lock))
        return 0;

    const auto surface = kivi::desktop::makePillSurface();
    if (!surface) {
        QTextStream(stderr) << cannotShowPill() << '\n';
        return 1;
    }

    // The view holds the theme, and the theme holds the compositor.
    std::unique_ptr<kivi::desktop::Compositor> compositor;
    std::unique_ptr<Theme> theme;

    QQuickView view;
    view.setColor(Qt::transparent);
    view.setResizeMode(QQuickView::SizeRootObjectToView);
    if (!surface->attach(&view)) {
        QTextStream(stderr) << cannotShowPill() << '\n';
        return 1;
    }
    QObject::connect(&translator, &Translator::changed, view.engine(), &QQmlEngine::retranslate);
    view.rootContext()->setContextProperty(QStringLiteral("translator"), &translator);

    compositor = kivi::desktop::makeCompositor();
    theme = makePillTheme({}, *compositor, &app);
    view.rootContext()->setContextProperty(QStringLiteral("theme"), theme.get());

    kivi::ipc::Client client(QStringLiteral("pill"), &app);
    addViewModels(client, *view.rootContext(),
                  [theme = theme.get()](const QString &appearance) { theme->setAppearance(appearance); });

    view.setSource(QUrl(QStringLiteral("qrc:/Pill.qml")));
    if (view.status() == QQuickView::Error)
        return 1;

    PillPlacement placement(&view, *surface, *compositor);
    applyLayout(*view.rootContext(), placement);
    followCapsule(view, *surface);
    QObject::connect(&client, &kivi::ipc::Client::event, &view,
                     [&](const QString &topic, const QJsonObject &) {
                         if (topic == QLatin1String("state"))
                             applyLayout(*view.rootContext(), placement);
                     });

    bool everConnected = false;
    QObject::connect(&client, &kivi::ipc::Client::connectedChanged, &app, [&] {
        if (client.connected()) {
            everConnected = true;
            applyLayout(*view.rootContext(), placement);
            return;
        }
        if (everConnected)
            QCoreApplication::quit();
    });
    QTimer::singleShot(Kivi::kTimings.app.pillGiveUp, &app, [&] {
        if (!everConnected)
            QCoreApplication::quit();
    });
    client.connectToService();
    return app.exec();
}

} // namespace kivi::ui
