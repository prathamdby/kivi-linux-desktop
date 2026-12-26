#include "ui/models/historymodel.h"

#include <QJsonArray>
#include <QJsonObject>

namespace kivi::ui {

HistoryModel::HistoryModel(kivi::ipc::Client &client, QObject *parent) : Model(client, parent) {
    connect(&client, &kivi::ipc::Client::event, this, [this](const QString &topic, const QJsonObject &payload) {
        if (topic != QLatin1String("history"))
            return;
        if (m_query.isEmpty())
            applyItems(unwrapEvent(payload).value(QStringLiteral("items")));
        else
            refresh();
    });
}

void HistoryModel::signedOut() {
    Model::signedOut();
    if (!m_query.isEmpty())
        refresh();
}

void HistoryModel::refresh() {
    QJsonObject arguments{{QStringLiteral("limit"), 200}};
    if (!m_query.isEmpty())
        arguments.insert(QStringLiteral("query"), m_query);
    request(QStringLiteral("history_list"), arguments,
            [this](bool ok, const QJsonObject &result, const Message &error) {
                if (!ok) {
                    reportNotice(error.raw);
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
            [this](bool ok, const QJsonObject &, const Message &error) {
                if (!ok && !error.raw.isEmpty())
                    reportNotice(error.raw);
            });
    if (!m_query.isEmpty())
        refresh();
}

void HistoryModel::clear() {
    request(QStringLiteral("history_clear"), {},
            [this](bool ok, const QJsonObject &, const Message &error) {
                if (!ok && !error.raw.isEmpty())
                    reportNotice(error.raw);
            });
    if (!m_query.isEmpty())
        refresh();
}

void HistoryModel::retry(const QString &takeId) {
    if (takeId.isEmpty())
        return;
    request(QStringLiteral("take_retry"), {{QStringLiteral("takeId"), takeId}},
            [this](bool ok, const QJsonObject &, const Message &error) {
                if (!ok)
                    reportNotice(error.raw);
            });
}

void HistoryModel::retryAll() {
    request(QStringLiteral("take_retry_all"), {},
            [this](bool ok, const QJsonObject &, const Message &error) {
                if (!ok && !error.raw.isEmpty())
                    reportNotice(error.raw);
            });
}

void HistoryModel::applyItems(const QJsonValue &items) {
    m_items = items.toArray().toVariantList();
    emit changed();
}

} // namespace kivi::ui
