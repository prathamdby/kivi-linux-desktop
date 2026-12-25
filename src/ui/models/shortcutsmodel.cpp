#include "ui/models/shortcutsmodel.h"

#include <QJsonArray>
#include <QJsonObject>

namespace kivi::ui {

ShortcutsModel::ShortcutsModel(kivi::ipc::Client &client, QObject *parent) : Model(client, parent) {
    connect(&client, &kivi::ipc::Client::event, this, [this](const QString &topic, const QJsonObject &payload) {
        if (topic == QLatin1String("shortcuts"))
            applyEvent(unwrapEvent(payload));
    });
}

void ShortcutsModel::refresh() {
    m_error.clear();
    if (!signedIn()) {
        m_loading = false;
        m_items.clear();
        m_activeCount = 0;
        m_activeLimit = 0;
        emit changed();
        return;
    }
    if (!client()->connected()) {
        m_loading = false;
        m_error = tr("Kivi is not running.");
        emit changed();
        return;
    }
    m_loading = true;
    emit changed();
    request(QStringLiteral("shortcuts_list"), {{QStringLiteral("limit"), 100}},
            [this](bool ok, const QJsonObject &, const Message &error) {
                if (ok)
                    return;
                m_loading = false;
                m_error = error.raw;
                emit changed();
            });
}

int ShortcutsModel::createShortcut(const QString &trigger, const QString &replacement,
                                   const QString &description) {
    return mutation(QStringLiteral("shortcuts_create"),
                    {{QStringLiteral("trigger"), trigger},
                     {QStringLiteral("replacement"), replacement},
                     {QStringLiteral("description"), description}});
}

int ShortcutsModel::updateShortcut(const QString &itemId, const QString &trigger,
                                   const QString &replacement, const QString &description) {
    return mutation(QStringLiteral("shortcuts_update"),
                    {{QStringLiteral("itemId"), itemId},
                     {QStringLiteral("trigger"), trigger},
                     {QStringLiteral("replacement"), replacement},
                     {QStringLiteral("description"), description}});
}

void ShortcutsModel::deleteShortcut(const QString &itemId) {
    m_error.clear();
    if (!client()->connected()) {
        m_error = tr("Kivi is not running.");
        emit changed();
        return;
    }
    m_loading = true;
    emit changed();
    request(QStringLiteral("shortcuts_delete"), {{QStringLiteral("itemId"), itemId}},
            [this](bool ok, const QJsonObject &, const Message &error) {
                if (ok)
                    return;
                m_loading = false;
                m_error = error.raw;
                emit changed();
            });
}

int ShortcutsModel::mutation(const QString &command, const QJsonObject &params) {
    m_error.clear();
    if (!client()->connected()) {
        m_error = tr("Kivi is not running.");
        emit changed();
        return -1;
    }
    m_loading = true;
    emit changed();
    const int ticket = ++m_nextTicket;
    request(command, params, [this, ticket](bool ok, const QJsonObject &, const Message &error) {
        if (!ok) {
            m_loading = false;
            m_error = error.raw;
            emit changed();
        }
        emit requestFinished(ticket, ok);
    });
    return ticket;
}

void ShortcutsModel::applyEvent(const QJsonObject &payload) {
    m_items = payload.value(QStringLiteral("shortcuts")).toArray().toVariantList();
    m_loading = payload.value(QStringLiteral("loading")).toBool(false);
    m_error = errorText(payload);
    m_activeCount = payload.value(QStringLiteral("activeCount")).toInt(0);
    m_activeLimit = payload.value(QStringLiteral("activeLimit")).toInt(0);
    emit changed();
}

} // namespace kivi::ui
