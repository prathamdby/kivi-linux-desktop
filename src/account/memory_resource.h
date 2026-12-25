#pragma once

#include "account/resource.h"

namespace kivi::account {

// The memory forest: remembered words, their wrong forms, and forgotten ones.
// Every change answers with the whole forest.
class MemoryResource : public Resource {
    Q_OBJECT

public:
    using Resource::Resource;

    void create(const QString &words, const QString &description, const QString &category,
                const QString &heardForm, Reply reply);
    void update(const QString &itemId, const QString &words, const QString &description, const QString &category,
                Reply reply);
    // A word, or one of its wrong forms.
    void remove(const QString &itemId, Reply reply);
    void addAlias(const QString &ownerId, const QString &heardForm, Reply reply);
    void removeAlias(const QString &itemId, Reply reply);
    void setLearning(const QString &itemId, bool enabled, Reply reply);
    void restore(const QString &tombstoneId, Reply reply);

private:
    void read(const Finish &finish) override;
    void addFields(QJsonObject &event) const override;
    void forget() override { m_forest = {}; }

    Outcome apply(const QJsonObject &forest);
    void mutate(const QByteArray &method, const QString &path, const std::optional<QJsonObject> &body, Reply reply);

    QJsonObject m_forest;
};

} // namespace kivi::account
