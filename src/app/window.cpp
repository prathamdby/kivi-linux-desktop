#include "app/window.h"

#include "app/look.h"
#include "desktop/targets.h"
#include "ipc/client.h"
#include "ipc/oneshot.h"
#include "ui/models/models.h"
#include "ui/theme.h"
#include "ui/translator.h"

#include <QFont>
#include <QFontDatabase>
#include <QGuiApplication>
#include <QIcon>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>

using namespace Qt::StringLiterals;

namespace kivi::app {
namespace {

void loadBrandFonts(QGuiApplication &app) {
    for (const char *path : {":/fonts/kivireading-500.ttf", ":/fonts/kivireading-600.ttf", ":/fonts/kivireading-700.ttf",
                             ":/fonts/petrona-semibold.ttf", ":/fonts/spacegrotesk-medium.ttf",
                             ":/fonts/spacegrotesk-semibold.ttf"}) {
        QFontDatabase::addApplicationFont(QString::fromLatin1(path));
    }
    QFont font;
    font.setFamilies({u"Kivi Reading"_s, u"Noto Sans"_s, u"DejaVu Sans"_s});
    app.setFont(font);
}

} // namespace

int runWindow(QGuiApplication &app) {
    app.setDesktopFileName(QString::fromLatin1(desktop::kAppId));
    loadBrandFonts(app);
    app.setWindowIcon(QIcon::fromTheme(u"kivi"_s, QIcon(u":/brand/kivi-app-icon.png"_s)));
    QQuickStyle::setStyle(u"Material"_s);

    // So the first frame already shows what the service holds. A failure shows in the window.
    ipc::ensureService();

    Translator translator;
    app.installTranslator(&translator);

    ui::Theme theme;
    ipc::Client client;
    client.keepServiceRunning(ipc::startService);

    QQmlApplicationEngine engine;
    QObject::connect(&translator, &Translator::changed, &engine, &QQmlEngine::retranslate);
    engine.rootContext()->setContextProperty(u"translator"_s, &translator);
    engine.rootContext()->setContextProperty(u"theme"_s, &theme);
    ui::addViewModels(client, *engine.rootContext(),
                      [&theme](const QString &appearance) { theme.setAppearance(appearance); });
    client.connectToService();
    engine.load(QUrl(u"qrc:/Main.qml"_s));
    if (engine.rootObjects().isEmpty())
        return 1;

    if (const QString picture = qEnvironmentVariable("OMARCHY_LOOK_SCREENSHOT"); !picture.isEmpty())
        lookAtWindow(app, engine, picture);
    return app.exec();
}

} // namespace kivi::app
