#include "desktop/window/compositors.h"

#include "core/timings.h"
#include "desktop/loop.h"
#include "desktop/window/sway_ipc.h"

#include <QJsonArray>
#include <QJsonDocument>

namespace kivi::desktop {

namespace {

class HyprlandTracker : public WindowTracker {
public:
    std::optional<FocusedWindow> current() override {
        const auto out = run(QStringLiteral("hyprctl"), {QStringLiteral("-j"), QStringLiteral("activewindow")},
                             Kivi::kTimings.desktop.compositorQuery);
        if (!out)
            return std::nullopt;
        return parseHyprlandWindow(QJsonDocument::fromJson(*out).object());
    }
    Identity identity() const override { return Identity::Full; }
};

class SwayTracker : public WindowTracker {
public:
    explicit SwayTracker(QString socket) : m_socket(std::move(socket)) {}
    std::optional<FocusedWindow> current() override {
        const auto tree = sway::query(m_socket, sway::kGetTree, Kivi::kTimings.desktop.compositorQuery);
        if (!tree)
            return std::nullopt;
        return focusedInSwayTree(tree->object());
    }
    Identity identity() const override { return Identity::Full; }

private:
    const QString m_socket;
};

class AccessibilityTracker : public WindowTracker {
public:
    explicit AccessibilityTracker(AccessibilityReader &reader) : m_reader(reader) {}
    std::optional<FocusedWindow> current() override {
        return m_reader.activeWindow(Kivi::kTimings.desktop.activeWindow);
    }
    Identity identity() const override { return Identity::NameOnly; }

private:
    AccessibilityReader &m_reader;
};

} // namespace

std::optional<FocusedWindow> parseHyprlandWindow(const QJsonObject &object) {
    FocusedWindow window;
    window.appId = object.value(QStringLiteral("class")).toString();
    window.title = object.value(QStringLiteral("title")).toString();
    window.id = object.value(QStringLiteral("address")).toString().trimmed();
    window.pid = object.value(QStringLiteral("pid")).toInteger();
    if (window.appId.isEmpty() && window.title.isEmpty())
        return std::nullopt;
    return window;
}

std::optional<FocusedWindow> focusedInSwayTree(const QJsonObject &tree) {
    QList<QJsonObject> nodes{tree};
    while (!nodes.isEmpty()) {
        const QJsonObject node = nodes.takeLast();
        if (node.value(QStringLiteral("focused")).toBool() && node.contains(QStringLiteral("pid"))) {
            FocusedWindow window;
            window.appId = node.value(QStringLiteral("app_id")).toString();
            if (window.appId.isEmpty()) {
                const QJsonObject properties = node.value(QStringLiteral("window_properties")).toObject();
                window.appId = properties.value(QStringLiteral("class")).toString();
            }
            window.title = node.value(QStringLiteral("name")).toString();
            window.id = QString::number(node.value(QStringLiteral("id")).toInteger());
            window.pid = node.value(QStringLiteral("pid")).toInteger();
            return window;
        }
        for (const char *key : {"nodes", "floating_nodes"}) {
            for (const QJsonValue &child : node.value(QLatin1String(key)).toArray())
                nodes.append(child.toObject());
        }
    }
    return std::nullopt;
}

std::unique_ptr<WindowTracker> makeHyprlandTracker() {
    return std::make_unique<HyprlandTracker>();
}

std::unique_ptr<WindowTracker> makeSwayTracker(const QString &socket) {
    return std::make_unique<SwayTracker>(socket);
}

std::unique_ptr<WindowTracker> makeAccessibilityTracker(AccessibilityReader &reader) {
    return std::make_unique<AccessibilityTracker>(reader);
}

} // namespace kivi::desktop
