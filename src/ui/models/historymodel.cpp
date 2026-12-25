#include "ui/models/historymodel.h"

#include <QJsonArray>
#include <QJsonObject>

namespace kivi::ui {

HistoryModel::HistoryModel(ServiceClient *client, QObject *parent) : Model(client, parent) {
    connect(client, &ServiceClient::event, this, [this](const QString &topic, const QJsonObject &payload) {
        if (topic == QLatin1String("history"))
            applyItems(unwrapEvent(payload).value(QStringLiteral("items")));
    });
}

void HistoryModel::refresh() {
    QJsonObject arguments{{QStringLiteral("limit"), 200}};
    if (!m_query.isEmpty())
        arguments.insert(QStringLiteral("query"), m_query);
    request(QStringLiteral("history_list"), arguments,
            [this](bool ok, const QJsonObject &result, const QString &error) {
                if (!ok) {
                    reportNotice(error);
                    return;
                }
                if (result.value(QStringLiteral("items")).isArray())
                    applyItems(result.value(QStringLiteral("items")));
            });
}

void HistoryModel::search(const QString &query) {
    m_query = query.trimmed();
    refresh();
}

void HistoryModel::deleteTake(const QString &takeId) {
    request(QStringLiteral("history_delete"), {{QStringLiteral("takeId"), takeId}},
            [this](bool ok, const QJsonObject &, const QString &error) {
                if (!ok && !error.isEmpty())
                    reportNotice(error);
            });
    if (!m_query.isEmpty())
        refresh();
}

void HistoryModel::clear() {
    request(QStringLiteral("history_clear"), {},
            [this](bool ok, const QJsonObject &, const QString &error) {
                if (!ok && !error.isEmpty())
                    reportNotice(error);
            });
    if (!m_query.isEmpty())
        refresh();
}

void HistoryModel::retry(const QString &takeId) {
    if (takeId.isEmpty())
        return;
    request(QStringLiteral("take_retry"), {{QStringLiteral("takeId"), takeId}},
            [this](bool ok, const QJsonObject &, const QString &error) {
                if (!ok)
                    reportNotice(error);
            });
}

void HistoryModel::retryAll() {
    request(QStringLiteral("take_retry_all"), {},
            [this](bool ok, const QJsonObject &, const QString &error) {
                if (!ok && !error.isEmpty())
                    reportNotice(error);
            });
}

void HistoryModel::applyItems(const QJsonValue &items) {
    m_items = items.toArray().toVariantList();
    emit changed();
}

} // namespace kivi::ui
