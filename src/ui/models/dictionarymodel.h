#pragma once

#include "ui/models/accountpage.h"

#include <QVariantList>

namespace kivi::ui {

class DictionaryModel : public AccountPage {
    Q_OBJECT
    Q_PROPERTY(QVariantList terms READ terms NOTIFY changed)
    Q_PROPERTY(bool loaded READ loaded NOTIFY changed)

public:
    explicit DictionaryModel(kivi::ipc::Client &client, QObject *parent = nullptr);

    QVariantList terms() const { return m_terms; }
    bool loaded() const { return m_loaded; }

    Q_INVOKABLE void refresh();
    Q_INVOKABLE int createTerm(const QString &word, const QString &description,
                               const QString &category, const QString &heardForm = QString());
    Q_INVOKABLE int updateTerm(const QString &itemId, const QString &word, const QString &description,
                               const QString &category);
    Q_INVOKABLE void deleteTerm(const QString &itemId);
    Q_INVOKABLE int addAlias(const QString &ownerId, const QString &heardForm);
    Q_INVOKABLE int removeAlias(const QString &aliasId);

signals:
    void requestFinished(int requestId, bool ok);

protected:
    void clearAccountData() override;

private:
    void applyEvent(const QJsonObject &payload);
    int mutation(const QString &command, const QJsonObject &params);
    void voidMutation(const QString &command, const QJsonObject &params);

    QVariantList m_terms;
    bool m_loaded = false;
    int m_nextTicket = 0;
};

} // namespace kivi::ui
