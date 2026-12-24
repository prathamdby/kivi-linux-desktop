#pragma once

#include <QJsonObject>
#include <QString>
#include <QtGlobal>

namespace Kivi {

// Normalized account usage/plan state derived from /v1/usage and
// /v1/billing/entitlement, mirroring the Windows ShellUsage/AccountUsage
// presentation rules.
struct PlanUsage {
    bool valid = false;
    bool allowed = true;
    bool disabled = false;
    bool weekly = false;
    bool hasLimit = false;
    qint64 words = 0;
    qint64 limit = 0;
    bool hasWordsRemaining = false;
    qint64 wordsRemaining = 0;
    bool hasWeeklyRemaining = false;
    qint64 weeklyRemaining = 0;
    QString reason;
    QString plan;
    QString periodEnd;
    QString entitlementPlan;
    QString planExpiresAt;
    bool entitlementLoaded = false;
    bool hasGrant = false;
    QString grantExpiresAt;
    QString grantOrgName;
    bool grantAppliesToSession = true;

    bool limitReached() const;
    double fraction() const;
    bool isHigh() const;
    bool isCapped() const;
    QString planDisplay() const;
    QString usageText() const;
    QString tooltip() const;
    QString resetLine() const;
    QString limitText() const;
    QString remainingText() const;
    QString wordsBenefit() const;
    QString licenceText() const;
    QString licenceNote() const;
};

PlanUsage parseUsage(const QJsonObject &usage);
PlanUsage applyEntitlement(PlanUsage usage, const QJsonObject &entitlement);
QString formatIndianNumber(qint64 value);

} // namespace Kivi
