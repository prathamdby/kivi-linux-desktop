#pragma once

#include "ui/models/model.h"

#include <QVariantList>

namespace kivi::ui {

class DictionaryModel : public Model {
    Q_OBJECT
    Q_PROPERTY(QVariantList terms READ terms NOTIFY changed)
    Q_PROPERTY(bool loading READ loading NOTIFY changed)
    Q_PROPERTY(bool loaded READ loaded NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)

public:
    explicit DictionaryModel(kivi::ipc::Client &client, QObject *parent = nullptr);

    QVariantList terms() const { return m_terms; }
    bool loading() const { return m_loading; }
    bool loaded() const { return m_loaded; }
    QString error() const { return m_error; }

    Q_INVOKABLE void refresh();
    Q_INVOKABLE int createTerm(const QString &word, const QString &description,
                               const QString &category, const QString &heardForm = QString());
    Q_INVOKABLE int updateTerm(const QString &itemId, const QString &word, const QString &description,
                               const QString &category);
    Q_INVOKABLE void deleteTerm(const QString &itemId);
    Q_INVOKABLE int addAlias(const QString &ownerId, const QString &heardForm);
    Q_INVOKABLE int removeAlias(const QString &aliasId);

signals:
    void changed();
    void requestFinished(int requestId, bool ok);

private:
    void applyEvent(const QJsonObject &payload);
    bool prepareMutation();
    int mutation(const QString &command, const QJsonObject &params);
    void voidMutation(const QString &command, const QJsonObject &params);

    QVariantList m_terms;
    bool m_loading = false;
    bool m_loaded = false;
    QString m_error;
    int m_nextTicket = 0;
};

} // namespace kivi::ui
