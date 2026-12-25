#include "desktop/desktop.h"

#include "core/screen.h"
#include "core/timings.h"

#include <QEventLoop>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTimer>

#include <optional>

namespace kivi::desktop {
namespace {

template <typename T, typename Call>
T waitFor(Call call) {
    QEventLoop loop;
    QObject context;
    std::optional<T> value;
    call(&context, [&](T result) {
        value = std::move(result);
        loop.quit();
    });
    QTimer::singleShot(Kivi::kTimings.desktop.requestLimit, &loop, &QEventLoop::quit);
    loop.exec();
    return value.value_or(T{});
}

std::optional<FocusedWindow> targetFromArgs(const QStringList &args, Desktop &desktop) {
    int index = args.indexOf(QStringLiteral("--context-preview"));
    QStringList rest;
    if (index >= 0)
        rest = args.mid(index + 1);
    else if (!args.isEmpty() && !args.first().startsWith(QLatin1String("--")))
        rest = args;
    if (!rest.isEmpty() && !rest.first().startsWith(QLatin1String("--"))) {
        FocusedWindow window;
        window.appId = rest.at(0);
        if (rest.size() > 1)
            window.title = rest.at(1);
        if (rest.size() > 2)
            window.pid = rest.at(2).toLongLong();
        return window;
    }
    return waitFor<std::optional<FocusedWindow>>([&](QObject *context, auto done) {
        desktop.focusedWindow(context, std::move(done));
    });
}

QByteArray printJson(const QJsonObject &object) {
    return QJsonDocument(object).toJson(QJsonDocument::Indented);
}

} // namespace

QByteArray selectionPreview() {
    const auto desktop = Desktop::detect();
    return selectionPreview(*desktop);
}

QByteArray contextPreview(const QStringList &args) {
    const auto desktop = Desktop::detect();
    return contextPreview(args, *desktop);
}

QByteArray selectionPreview(Desktop &desktop) {
    const auto window = waitFor<std::optional<FocusedWindow>>([&](QObject *context, auto done) {
        desktop.focusedWindow(context, std::move(done));
    });
    const Selection selected = waitFor<Selection>([&](QObject *context, auto done) {
        desktop.selection(window, context, std::move(done));
    });
    QJsonObject object;
    object.insert(QStringLiteral("app"), window ? window->appId : QString());
    object.insert(QStringLiteral("selected"), selected.text);
    return printJson(object);
}

QByteArray contextPreview(const QStringList &args, Desktop &desktop) {
    const std::optional<FocusedWindow> window = targetFromArgs(args, desktop);
    const Kivi::ScreenContext context = waitFor<Kivi::ScreenContext>([&](QObject *contextObject, auto done) {
        desktop.screenContext(window, Kivi::kTimings.desktop.screenContext, contextObject, std::move(done));
    });
    return printJson(Kivi::screenContextJson(context));
}

} // namespace kivi::desktop
