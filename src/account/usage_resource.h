#pragma once

#include "account/resource.h"
#include "account/usage.h"

namespace kivi::account {

// The plan and how much of it is used.
class UsageResource : public Resource {
    Q_OBJECT

public:
    UsageResource(KiviApi &api, int retryMs) : Resource(api), m_retryMs(retryMs) {}

    // With `retry`, a failed read is tried once more a moment later.
    void refresh(bool retry, Reply reply = {});

private:
    void read(const Finish &finish) override;
    void addFields(QJsonObject &event) const override;
    void forget() override;

    Kivi::PlanUsage m_usage;
    int m_retryMs;
    bool m_retry = false;
    quint64 m_generation = 0;
};

} // namespace kivi::account
