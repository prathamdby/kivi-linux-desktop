#include "ui/models/dictionarymodel.h"

#include "ui/models/memoryrows.h"

#include <QJsonObject>

namespace kivi::ui {

DictionaryModel::DictionaryModel(kivi::ipc::Client &client, QObject *parent)
    : AccountPage(client, tr("Sign in to manage memory."), true, parent) {
    connect(&client, &kivi::ipc::Client::event, this, [this](const QString &topic, const QJsonObject &payload) {
        if (topic == QLatin1String("memory"))
            applyEvent(unwrapEvent(payload));
    });
}

void DictionaryModel::clearAccountData() {}

void DictionaryModel::applyEvent(const QJsonObject &payload) {
    const QJsonObject forest = payload.value(QStringLiteral("forest")).toObject();
    m_terms = dictionaryRows(forest);
    setLoading(payload.value(QStringLiteral("loading")).toBool(false));
    m_loaded = payload.value(QStringLiteral("loaded")).toBool(false);
    setError(errorText(payload));
    emit changed();
}

void DictionaryModel::refresh() {
    setError(QString());
    if (!signedIn()) {
        m_terms.clear();
        setLoading(false);
        m_loaded = false;
        emit changed();
        return;
    }
    QString offline;
    if (unavailable(offline)) {
        setError(offline);
        setLoading(false);
        emit changed();
        return;
    }
    setLoading(true);
    emit changed();
    request(QStringLiteral("memory_get"), {}, [this](bool ok, const QJsonObject &, const Message &error) {
        noteReply(ok, error);
    });
}

int DictionaryModel::createTerm(const QString &word, const QString &description,
                                const QString &category, const QString &heardForm) {
    if (!beginChange())
        return -1;
    return mutation(QStringLiteral("memory_create"),
                    {{QStringLiteral("canonicalWords"), word},
                     {QStringLiteral("description"), description},
                     {QStringLiteral("category"), category},
                     {QStringLiteral("heardForm"), heardForm}});
}

int DictionaryModel::updateTerm(const QString &itemId, const QString &word, const QString &description,
                                const QString &category) {
    if (!beginChange())
        return -1;
    return mutation(QStringLiteral("memory_update"),
                    {{QStringLiteral("itemId"), itemId},
                     {QStringLiteral("canonicalWords"), word},
                     {QStringLiteral("description"), description},
                     {QStringLiteral("category"), category}});
}

void DictionaryModel::deleteTerm(const QString &itemId) {
    if (!beginChange())
        return;
    voidMutation(QStringLiteral("memory_delete"), {{QStringLiteral("itemId"), itemId}});
}

int DictionaryModel::addAlias(const QString &ownerId, const QString &heardForm) {
    if (!beginChange())
        return -1;
    return mutation(QStringLiteral("memory_add_alias"),
                    {{QStringLiteral("ownerId"), ownerId}, {QStringLiteral("heardForm"), heardForm}});
}

int DictionaryModel::removeAlias(const QString &aliasId) {
    if (!beginChange())
        return -1;
    return mutation(QStringLiteral("memory_delete_alias"), {{QStringLiteral("itemId"), aliasId}});
}

int DictionaryModel::mutation(const QString &command, const QJsonObject &params) {
    const int ticket = ++m_nextTicket;
    request(command, params, [this, ticket](bool ok, const QJsonObject &, const Message &error) {
        noteReply(ok, error);
        emit requestFinished(ticket, ok);
    });
    return ticket;
}

void DictionaryModel::voidMutation(const QString &command, const QJsonObject &params) {
    request(command, params, [this](bool ok, const QJsonObject &, const Message &error) {
        noteReply(ok, error);
    });
}

} // namespace kivi::ui
