#pragma once

#include "ui/models/model.h"

#include <QVariantList>

namespace kivi::ui {

// Whether each desktop job works here, as the service reports it. It belongs to
// this computer, so signing out leaves it.
class DesktopModel : public Model {
    Q_OBJECT
    Q_PROPERTY(QVariantList jobs READ jobs NOTIFY changed)
    Q_PROPERTY(bool needsAccess READ needsAccess NOTIFY changed)

public:
    explicit DesktopModel(kivi::ipc::Client &client, QObject *parent = nullptr);

    QVariantList jobs() const { return m_jobs; }
    bool needsAccess() const;

    Q_INVOKABLE void requestAccess();

signals:
    void changed();

private:
    void applyJobs(const QJsonArray &jobs);

    QVariantList m_jobs;
};

} // namespace kivi::ui
