#pragma once

#include "account/resource.h"
#include "account/usage.h"

#include <QTimer>

namespace kivi::account {

// The plan and how much of it is used.
class UsageResource : public Resource {
    Q_OBJECT

public:
    UsageResource(KiviApi &api, int retryMs);

    // With `retry`, a failed read is tried once more a moment later.
    void refresh(bool retry, Reply reply = {});

private:
    void read(const Finish &finish) override;
    void addFields(QJsonObject &event) const override;
    void forget() override;

    Kivi::PlanUsage m_usage;
    // Stopped by whatever makes the retry pointless: a newer read, or forgetting.
    QTimer m_retry;
    bool m_retryOnFailure = false;
};

} // namespace kivi::account
