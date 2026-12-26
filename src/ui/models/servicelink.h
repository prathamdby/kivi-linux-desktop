#pragma once

#include "ui/models/model.h"

namespace kivi::ui {

class ServiceLink : public Model {
    Q_OBJECT
    Q_PROPERTY(bool connected READ connected NOTIFY changed)
    Q_PROPERTY(bool showing READ showing NOTIFY changed)
    Q_PROPERTY(bool serviceFailed READ serviceFailed NOTIFY changed)
    Q_PROPERTY(bool outdated READ outdated NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)

public:
    explicit ServiceLink(kivi::ipc::Client &client, QObject *parent = nullptr);

    bool connected() const;
    bool showing() const;
    bool serviceFailed() const;
    bool outdated() const;
    QString error() const { return m_error; }

    Q_INVOKABLE void clearError();
    void showError(const QString &text);

signals:
    void changed();

private:
    void updateConnection();
    void applyStateError(const QJsonObject &state);

    QString m_error;
};

} // namespace kivi::ui
