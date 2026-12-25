#include "desktop/window/compositors.h"

#include "core/timings.h"

#include <QDBusConnection>
#include <QDBusMessage>

namespace kivi::desktop {

namespace {

QDBusMessage ask() {
    const QDBusMessage call = QDBusMessage::createMethodCall(
        QStringLiteral("org.gnome.Shell"), QStringLiteral("/io/github/prathamdby/kivi/Shell"),
        QStringLiteral("io.github.prathamdby.kivi.Shell"), QStringLiteral("GetFocusedWindow"));
    return QDBusConnection::sessionBus().call(call, QDBus::Block, Kivi::kTimings.desktop.gnomeReply);
}

class GnomeTracker : public WindowTracker {
public:
    std::optional<FocusedWindow> current() override {
        const QDBusMessage reply = ask();
        if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().size() < 4)
            return std::nullopt;
        const QVariantList arguments = reply.arguments();
        const FocusedWindow window{arguments.at(1).toString(), arguments.at(2).toString(), arguments.at(0).toString(),
                                   qint64(arguments.at(3).toUInt())};
        if (window.id.isEmpty())
            return std::nullopt;
        return window;
    }
    Identity identity() const override { return Identity::Full; }
};

} // namespace

std::unique_ptr<WindowTracker> makeGnomeTracker() {
    if (!QDBusConnection::sessionBus().isConnected() || ask().type() != QDBusMessage::ReplyMessage)
        return nullptr;
    return std::make_unique<GnomeTracker>();
}

} // namespace kivi::desktop
