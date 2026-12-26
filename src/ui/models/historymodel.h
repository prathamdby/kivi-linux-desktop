#pragma once

#include "ui/models/model.h"

#include <QVariantList>

namespace kivi::ui {

class HistoryModel : public Model {
    Q_OBJECT
    Q_PROPERTY(QVariantList items READ items NOTIFY changed)

public:
    explicit HistoryModel(kivi::ipc::Client &client, QObject *parent = nullptr);

    QVariantList items() const { return m_items; }

    Q_INVOKABLE void refresh();
    Q_INVOKABLE void search(const QString &query);
    Q_INVOKABLE void deleteTake(const QString &takeId);
    Q_INVOKABLE void clear();
    Q_INVOKABLE void retry(const QString &takeId);
    Q_INVOKABLE void retryAll();

signals:
    void changed();

protected:
    void signedOut() override;

private:
    void applyItems(const QJsonValue &items);

    QVariantList m_items;
    QString m_query;
};

} // namespace kivi::ui
