#include "ui/models/shortcutsmodel.h"

#include <QJsonArray>
#include <QJsonObject>

namespace kivi::ui {

ShortcutsModel::ShortcutsModel(kivi::ipc::Client &client, QObject *parent)
    : AccountPage(client, QString(), false, parent) {
    connect(&client, &kivi::ipc::Client::event, this, [this](const QString &topic, const QJsonObject &payload) {
        if (topic == QLatin1String("shortcuts"))
            applyEvent(unwrapEvent(payload));
    });
}

void ShortcutsModel::clearAccountData() {}

void ShortcutsModel::refresh() {
    setError(QString());
    if (!signedIn()) {
        setLoading(false);
        m_items.clear();
        m_activeCount = 0;
        m_activeLimit = 0;
        emit changed();
        return;
    }
    QString offline;
    if (unavailable(offline)) {
        setLoading(false);
        setError(offline);
        emit changed();
        return;
    }
    setLoading(true);
    emit changed();
    request(QStringLiteral("shortcuts_list"), {{QStringLiteral("limit"), 100}},
            [this](bool ok, const QJsonObject &, const Message &error) { noteReply(ok, error); });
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
    if (!beginChange())
        return;
    request(QStringLiteral("shortcuts_delete"), {{QStringLiteral("itemId"), itemId}},
            [this](bool ok, const QJsonObject &, const Message &error) { noteReply(ok, error); });
}

int ShortcutsModel::mutation(const QString &command, const QJsonObject &params) {
    if (!beginChange())
        return -1;
    const int ticket = ++m_nextTicket;
    request(command, params, [this, ticket](bool ok, const QJsonObject &, const Message &error) {
        noteReply(ok, error);
        emit requestFinished(ticket, ok);
    });
    return ticket;
}

void ShortcutsModel::applyEvent(const QJsonObject &payload) {
    m_items = payload.value(QStringLiteral("shortcuts")).toArray().toVariantList();
    setLoading(payload.value(QStringLiteral("loading")).toBool(false));
    setError(errorText(payload));
    m_activeCount = payload.value(QStringLiteral("activeCount")).toInt(0);
    m_activeLimit = payload.value(QStringLiteral("activeLimit")).toInt(0);
    emit changed();
}

} // namespace kivi::ui
