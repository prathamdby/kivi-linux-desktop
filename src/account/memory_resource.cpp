#include "account/memory_resource.h"

#include "account/memory.h"

#include <QUrl>
#include <QUuid>

namespace kivi::account {

namespace {

QString forestPath(const QString &kind, const QString &id, const QString &rest = {}) {
    return QStringLiteral("v1/memory-forest/") + kind + QString::fromLatin1(QUrl::toPercentEncoding(id)) + rest
           + QStringLiteral("?dictionary_metadata=1");
}

QString newId() {
    return QUuid::createUuid().toString(QUuid::WithoutBraces);
}

bool missing(const QString &value, const char *why, const Reply &reply) {
    if (!value.isEmpty())
        return false;
    reply(false, {}, {why, {}, {}});
    return true;
}

} // namespace

MemoryResource::Outcome MemoryResource::apply(const QJsonObject &forest) {
    m_forest = forest;
    markLoaded();
    return {true, forest, {}};
}

void MemoryResource::read(const Finish &finish) {
    request("GET", QStringLiteral("v1/memory-forest?dictionary_metadata=1"), std::nullopt,
            [this](int, const QJsonObject &forest) { return apply(forest); })(finish);
}

void MemoryResource::mutate(const QByteArray &method, const QString &path, const std::optional<QJsonObject> &body,
                            Reply reply) {
    change(request(method, path, body, [this](int, const QJsonObject &forest) { return apply(forest); }),
           std::move(reply));
}

void MemoryResource::create(const QString &words, const QString &description, const QString &category,
                            const QString &heardForm, Reply reply) {
    if (missing(words.trimmed(), QT_TRANSLATE_NOOP("Kivi", "Add a word or name first."), reply))
        return;
    const QString scopeId = Kivi::everywhereScopeId(m_forest);
    if (missing(scopeId, QT_TRANSLATE_NOOP("Kivi", "Memory is still loading. Try again."), reply))
        return;
    mutate("POST", QStringLiteral("v1/memory-forest?dictionary_metadata=1"),
           Kivi::buildCreateMemoryRequest(newId(), words.trimmed(), description.trimmed(), category, scopeId,
                                          heardForm.trimmed()),
           std::move(reply));
}

void MemoryResource::update(const QString &itemId, const QString &words, const QString &description,
                            const QString &category, Reply reply) {
    if (missing(itemId.isEmpty() ? QString() : words.trimmed(),
                QT_TRANSLATE_NOOP("Kivi", "Add a word or name first."), reply))
        return;
    change(
        [this, itemId, words = words.trimmed(), description = description.trimmed(), category](const Finish &finish) {
            // Read the categories when the request goes out, after any save before it.
            request("PATCH", forestPath(QStringLiteral("objects/"), itemId),
                    Kivi::buildEditMemoryRequest(words, description, category,
                                                 Kivi::resolvedMemoryEditCategories(m_forest, itemId, category)),
                    [this](int, const QJsonObject &forest) { return apply(forest); })(finish);
        },
        std::move(reply));
}

void MemoryResource::remove(const QString &itemId, Reply reply) {
    if (!missing(itemId, QT_TRANSLATE_NOOP("Kivi", "Missing memory id."), reply))
        mutate("DELETE", forestPath(QStringLiteral("objects/"), itemId) + QStringLiteral("&mode=object"), std::nullopt,
               std::move(reply));
}

void MemoryResource::removeAlias(const QString &itemId, Reply reply) {
    if (!missing(itemId, QT_TRANSLATE_NOOP("Kivi", "Missing alias id."), reply))
        mutate("DELETE", forestPath(QStringLiteral("objects/"), itemId) + QStringLiteral("&mode=object"), std::nullopt,
               std::move(reply));
}

void MemoryResource::addAlias(const QString &ownerId, const QString &heardForm, Reply reply) {
    if (missing(ownerId.isEmpty() ? QString() : heardForm.trimmed(),
                QT_TRANSLATE_NOOP("Kivi", "Add a wrong form first."), reply))
        return;
    mutate("POST", forestPath(QStringLiteral("objects/"), ownerId, QStringLiteral("/aliases")),
           Kivi::buildCreateAliasRequest(newId(), heardForm.trimmed()), std::move(reply));
}

void MemoryResource::setLearning(const QString &itemId, bool enabled, Reply reply) {
    if (!missing(itemId, QT_TRANSLATE_NOOP("Kivi", "Missing memory id."), reply))
        mutate("PUT", forestPath(QStringLiteral("objects/"), itemId, QStringLiteral("/learning-enabled")),
               QJsonObject{{QStringLiteral("learning_enabled"), enabled}}, std::move(reply));
}

void MemoryResource::restore(const QString &tombstoneId, Reply reply) {
    if (!missing(tombstoneId, QT_TRANSLATE_NOOP("Kivi", "Missing tombstone id."), reply))
        mutate("POST", forestPath(QStringLiteral("tombstones/"), tombstoneId, QStringLiteral("/restore")), QJsonObject(),
               std::move(reply));
}

void MemoryResource::addFields(QJsonObject &event) const {
    event.insert(QStringLiteral("forest"), m_forest);
}

} // namespace kivi::account
