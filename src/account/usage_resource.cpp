#include "account/usage_resource.h"

#include <QTimer>
#include <memory>

namespace kivi::account {

void UsageResource::refresh(bool retry, Reply reply) {
    m_retry = retry;
    load(std::move(reply));
}

void UsageResource::forget() {
    ++m_generation;
    m_usage = {};
}

void UsageResource::read(const Finish &finish) {
    struct Answers {
        int missing = 2;
        bool usageOk = false;
        bool entitlementOk = false;
        QJsonObject usage;
        QJsonObject entitlement;
        Message error;
    };
    auto answers = std::make_shared<Answers>();
    const quint64 generation = ++m_generation;
    const auto done = [this, answers, finish, generation, retry = std::exchange(m_retry, false)] {
        if (--answers->missing)
            return;
        if (!answers->usageOk) {
            if (retry)
                QTimer::singleShot(m_retryMs, this, [this, generation] {
                    if (generation == m_generation)
                        load();
                });
            Message error = answers->error;
            if (error.english().isEmpty())
                error = {QT_TRANSLATE_NOOP("Kivi", "Could not load usage."), {}, {}};
            finish({false, {}, error});
            return;
        }
        m_usage = Kivi::parseUsage(answers->usage);
        if (answers->entitlementOk)
            m_usage = Kivi::applyEntitlement(m_usage, answers->entitlement);
        markLoaded();
        // What the window reads: the event as it will be once this read is over.
        QJsonObject result{{QStringLiteral("loaded"), true},
                           {QStringLiteral("loading"), false},
                           {QStringLiteral("error"), QString()}};
        addFields(result);
        finish({true, result, {}});
    };
    send("GET", QStringLiteral("v1/usage"), std::nullopt,
         [answers, done](bool ok, int, const QJsonDocument &document, const Message &error) {
             answers->usageOk = ok;
             answers->usage = document.object();
             answers->error = error;
             done();
         });
    send("GET", QStringLiteral("v1/billing/entitlement"), std::nullopt,
         [answers, done](bool ok, int, const QJsonDocument &document, const Message &) {
             answers->entitlementOk = ok;
             answers->entitlement = document.object();
             done();
         });
}

void UsageResource::addFields(QJsonObject &event) const {
    const Kivi::PlanUsage &usage = m_usage;
    const QJsonObject fields{
        {QStringLiteral("valid"), usage.valid},
        {QStringLiteral("plan"), usage.planDisplay()},
        {QStringLiteral("weekly"), usage.weekly},
        {QStringLiteral("hasLimit"), usage.hasLimit},
        {QStringLiteral("words"), static_cast<double>(usage.words)},
        {QStringLiteral("limit"), static_cast<double>(usage.limit)},
        {QStringLiteral("fraction"), usage.fraction()},
        {QStringLiteral("high"), usage.isHigh()},
        {QStringLiteral("capped"), usage.isCapped()},
        {QStringLiteral("limitReached"), usage.limitReached()},
        {QStringLiteral("usageText"), usage.usageText()},
        {QStringLiteral("tooltip"), usage.tooltip()},
        {QStringLiteral("resetLine"), usage.resetLine()},
        {QStringLiteral("limitText"), usage.limitText()},
        {QStringLiteral("remainingText"), usage.remainingText()},
        {QStringLiteral("wordsBenefit"), usage.wordsBenefit()},
        {QStringLiteral("licenceActive"), usage.hasGrant && !usage.licenceText().isEmpty()},
        {QStringLiteral("licenceText"), usage.licenceText()},
        {QStringLiteral("licenceNote"), usage.licenceNote()},
        {QStringLiteral("grantOrgName"), usage.grantOrgName},
        {QStringLiteral("grantAppliesToSession"), usage.grantAppliesToSession},
        {QStringLiteral("periodEnd"), usage.periodEnd},
        {QStringLiteral("planExpiresAt"), usage.planExpiresAt},
        {QStringLiteral("allowed"), usage.allowed},
        {QStringLiteral("reason"), usage.reason},
    };
    for (auto it = fields.begin(); it != fields.end(); ++it)
        event.insert(it.key(), it.value());
}

} // namespace kivi::account
