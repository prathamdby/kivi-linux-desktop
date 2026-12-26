#pragma once

#include "ui/models/model.h"

#include <QVariantMap>

namespace kivi::ui {

class UsageModel : public Model {
    Q_OBJECT
    Q_PROPERTY(QVariantMap planUsage READ planUsage NOTIFY changed)

public:
    explicit UsageModel(kivi::ipc::Client &client, QObject *parent = nullptr);

    QVariantMap planUsage() const { return m_planUsage; }

    Q_INVOKABLE void refresh();

signals:
    void changed();

protected:
    void signedOut() override;

private:
    void applyUsage(const QJsonObject &payload);

    QVariantMap m_planUsage;
};

} // namespace kivi::ui
