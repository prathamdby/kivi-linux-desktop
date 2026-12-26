#pragma once

#include "ui/models/model.h"

#include <QVariantList>

namespace kivi::ui {

class ClipboardModel : public Model {
    Q_OBJECT
    Q_PROPERTY(QVariantList rows READ rows NOTIFY changed)
    Q_PROPERTY(int count READ count NOTIFY changed)
    Q_PROPERTY(bool enabled READ enabled NOTIFY changed)
    Q_PROPERTY(QString owner READ owner NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)
    Q_PROPERTY(bool loading READ loading NOTIFY changed)

public:
    explicit ClipboardModel(kivi::ipc::Client &client, QObject *parent = nullptr);

    QVariantList rows() const { return m_rows; }
    int count() const { return m_count; }
    bool enabled() const { return m_enabled; }
    QString owner() const { return m_owner; }
    QString error() const { return m_error; }
    bool loading() const { return m_loading; }

    Q_INVOKABLE void refresh();
    Q_INVOKABLE void copyText(const QString &text);
    Q_INVOKABLE void copyClip(const QString &text);
    Q_INVOKABLE void remove(const QString &text);
    Q_INVOKABLE void clear();

signals:
    void changed();

protected:
    void signedOut() override;

private:
    void applyPayload(const QJsonObject &payload);
    void copy(const QString &text, bool withSource);
    void mutate(const QString &command, const QJsonObject &params, const QString &signedOutError);

    QVariantList m_rows;
    int m_count = 0;
    bool m_enabled = false;
    QString m_owner;
    QString m_error;
    bool m_loading = false;
};

} // namespace kivi::ui
