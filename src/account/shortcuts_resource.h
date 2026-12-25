#pragma once

#include "account/resource.h"

#include <QJsonArray>

namespace kivi::account {

// Spoken shortcuts.
class ShortcutsResource : public Resource {
    Q_OBJECT

public:
    using Resource::Resource;

    void create(const QString &trigger, const QString &replacement, const QString &description, Reply reply);
    void update(const QString &itemId, const QString &trigger, const QString &replacement,
                const QString &description, Reply reply);
    void remove(const QString &itemId, Reply reply);

private:
    void read(const Finish &finish) override;
    void addFields(QJsonObject &event) const override;
    void forget() override;

    // A change is followed by a fresh read of the list.
    void changeThenRead(const QByteArray &method, const QString &path, const std::optional<QJsonObject> &body,
                        Reply reply);

    QJsonArray m_shortcuts;
    int m_activeCount = 0;
    int m_activeLimit = 0;
};

} // namespace kivi::account
