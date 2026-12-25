#include "ui/models/dictionarymodel.h"

#include "ui/models/memoryrows.h"

#include <QJsonObject>

namespace kivi::ui {

DictionaryModel::DictionaryModel(kivi::ipc::Client &client, QObject *parent) : Model(client, parent) {
    connect(&client, &kivi::ipc::Client::event, this, [this](const QString &topic, const QJsonObject &payload) {
        if (topic == QLatin1String("memory"))
            applyEvent(unwrapEvent(payload));
    });
}

void DictionaryModel::applyEvent(const QJsonObject &payload) {
    const QJsonObject forest = payload.value(QStringLiteral("forest")).toObject();
    m_terms = dictionaryRows(forest);
    m_loading = payload.value(QStringLiteral("loading")).toBool(false);
    m_loaded = payload.value(QStringLiteral("loaded")).toBool(false);
    m_error = errorText(payload);
    emit changed();
}

void DictionaryModel::refresh() {
    m_error.clear();
    if (!signedIn()) {
        m_terms.clear();
        m_loading = false;
        m_loaded = false;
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
    request(QStringLiteral("memory_get"), {}, [this](bool ok, const QJsonObject &, const Message &error) {
        if (ok)
            return;
        m_loading = false;
        m_error = error.raw;
        emit changed();
    });
}

int DictionaryModel::createTerm(const QString &word, const QString &description,
                                const QString &category, const QString &heardForm) {
    if (!prepareMutation())
        return -1;
    return mutation(QStringLiteral("memory_create"),
                    {{QStringLiteral("canonicalWords"), word},
                     {QStringLiteral("description"), description},
                     {QStringLiteral("category"), category},
                     {QStringLiteral("heardForm"), heardForm}});
}

int DictionaryModel::updateTerm(const QString &itemId, const QString &word, const QString &description,
                                const QString &category) {
    if (!prepareMutation())
        return -1;
    return mutation(QStringLiteral("memory_update"),
                    {{QStringLiteral("itemId"), itemId},
                     {QStringLiteral("canonicalWords"), word},
                     {QStringLiteral("description"), description},
                     {QStringLiteral("category"), category}});
}

void DictionaryModel::deleteTerm(const QString &itemId) {
    if (!prepareMutation())
        return;
    voidMutation(QStringLiteral("memory_delete"), {{QStringLiteral("itemId"), itemId}});
}

int DictionaryModel::addAlias(const QString &ownerId, const QString &heardForm) {
    if (!prepareMutation())
        return -1;
    return mutation(QStringLiteral("memory_add_alias"),
                    {{QStringLiteral("ownerId"), ownerId}, {QStringLiteral("heardForm"), heardForm}});
}

int DictionaryModel::removeAlias(const QString &aliasId) {
    if (!prepareMutation())
        return -1;
    return mutation(QStringLiteral("memory_delete_alias"), {{QStringLiteral("itemId"), aliasId}});
}

bool DictionaryModel::prepareMutation() {
    m_error.clear();
    if (!signedIn() || !client()->connected()) {
        m_error = client()->connected() ? tr("Sign in to manage memory.") : tr("Kivi is not running.");
        emit changed();
        return false;
    }
    m_loading = true;
    emit changed();
    return true;
}

int DictionaryModel::mutation(const QString &command, const QJsonObject &params) {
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

void DictionaryModel::voidMutation(const QString &command, const QJsonObject &params) {
    request(command, params, [this](bool ok, const QJsonObject &, const Message &error) {
        if (ok)
            return;
        m_loading = false;
        m_error = error.raw;
        emit changed();
    });
}

} // namespace kivi::ui
