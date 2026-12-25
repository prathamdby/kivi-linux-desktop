#include "account/usage.h"

#include <QDate>
#include <QDateTime>
#include <QJsonValue>
#include <QLocale>
#include <QTimeZone>

#include <algorithm>
#include <cmath>

namespace Kivi {

namespace {

bool numberValue(const QJsonObject &object, const char *key, qint64 *out) {
    const QJsonValue value = object.value(QString::fromLatin1(key));
    if (value.isDouble()) {
        const double number = value.toDouble();
        if (!std::isfinite(number))
            return false;
        *out = static_cast<qint64>(number);
        return true;
    }
    if (value.isString()) {
        bool ok = false;
        const qint64 parsed = value.toString().trimmed().toLongLong(&ok);
        if (ok) {
            *out = parsed;
            return true;
        }
    }
    return false;
}

QString textValue(const QJsonObject &object, const char *key) {
    const QJsonValue value = object.value(QString::fromLatin1(key));
    return value.isString() ? value.toString() : QString();
}

bool boolValue(const QJsonObject &object, const char *key, bool *out) {
    const QJsonValue value = object.value(QString::fromLatin1(key));
    if (!value.isBool())
        return false;
    *out = value.toBool();
    return true;
}

QDate isoDate(const QString &text) {
    return QDate::fromString(text.trimmed(), QStringLiteral("yyyy-MM-dd"));
}

QString monthDay(const QString &periodEnd) {
    const QDate date = isoDate(periodEnd);
    if (!date.isValid())
        return {};
    return QLocale(QLocale::English, QLocale::UnitedKingdom)
        .toString(date, QStringLiteral("d MMMM"));
}

QString windowText(bool weekly, bool capital = false) {
    if (weekly)
        return capital ? QStringLiteral("This week") : QStringLiteral("this week");
    return capital ? QStringLiteral("This month") : QStringLiteral("this month");
}

enum class Block { None, Disabled, MonthAudio, WeekWords, MonthWords };

Block blockOf(const PlanUsage &usage) {
    if (usage.disabled)
        return Block::Disabled;
    if (usage.allowed) {
        if (!usage.hasWeeklyRemaining || usage.weeklyRemaining > 0) {
            if (!usage.hasWordsRemaining || usage.wordsRemaining > 0)
                return Block::None;
        }
    }
    if (usage.reason == QLatin1String("org_disabled"))
        return Block::Disabled;
    if (usage.reason == QLatin1String("monthly_audio_limit_exceeded"))
        return Block::MonthAudio;
    if (usage.reason == QLatin1String("monthly_word_limit_exceeded"))
        return Block::MonthWords;
    if (usage.reason == QLatin1String("weekly_word_limit_exceeded"))
        return Block::WeekWords;
    return usage.weekly ? Block::WeekWords : Block::MonthWords;
}

} // namespace

QString formatIndianNumber(qint64 value) {
    return QLocale(QLocale::English, QLocale::India).toString(value);
}

PlanUsage parseUsage(const QJsonObject &usage) {
    PlanUsage result;
    result.valid = true;
    bool flag = true;
    if (boolValue(usage, "allowed", &flag))
        result.allowed = flag;
    flag = false;
    if (boolValue(usage, "disabled", &flag))
        result.disabled = flag;
    result.reason = textValue(usage, "reason");
    result.plan = textValue(usage, "plan").trimmed().toLower();
    result.periodEnd = textValue(usage, "period_end");

    qint64 weeklyLimit = 0;
    if (numberValue(usage, "weekly_word_limit", &weeklyLimit) && weeklyLimit >= 0) {
        result.weekly = true;
        result.hasLimit = true;
        result.limit = weeklyLimit;
        qint64 words = 0;
        if (numberValue(usage, "weekly_billable_word_count", &words))
            result.words = std::max<qint64>(0, words);
    } else {
        qint64 monthlyLimit = 0;
        if (numberValue(usage, "monthly_word_limit", &monthlyLimit) && monthlyLimit >= 0) {
            result.hasLimit = true;
            result.limit = monthlyLimit;
        }
        qint64 words = 0;
        if (numberValue(usage, "billable_word_count", &words))
            result.words = std::max<qint64>(0, words);
    }

    qint64 remaining = 0;
    if (numberValue(usage, "weekly_words_remaining", &remaining)) {
        result.hasWeeklyRemaining = true;
        result.weeklyRemaining = remaining;
    }
    if (numberValue(usage, "words_remaining", &remaining)) {
        result.hasWordsRemaining = true;
        result.wordsRemaining = remaining;
    }
    return result;
}

PlanUsage applyEntitlement(PlanUsage usage, const QJsonObject &entitlement) {
    usage.entitlementLoaded = true;
    usage.entitlementPlan = textValue(entitlement, "plan").trimmed().toLower();
    usage.planExpiresAt = textValue(entitlement, "plan_expires_at");
    const QJsonObject grant = entitlement.value(QStringLiteral("grant")).toObject();
    const QString expires = textValue(grant, "expires_at").trimmed();
    if (!expires.isEmpty()) {
        usage.hasGrant = true;
        usage.grantExpiresAt = expires;
        usage.grantOrgName = textValue(grant, "org_name");
        bool applies = true;
        if (boolValue(entitlement, "grant_applies_to_session", &applies))
            usage.grantAppliesToSession = applies;
        else
            usage.grantAppliesToSession = true;
    }
    return usage;
}

bool PlanUsage::limitReached() const {
    return valid && blockOf(*this) != Block::None;
}

double PlanUsage::fraction() const {
    if (!valid)
        return 0.0;
    if (limitReached())
        return 1.0;
    if (!hasLimit || limit <= 0)
        return 0.0;
    return std::clamp(static_cast<double>(words) / static_cast<double>(limit), 0.0, 1.0);
}

bool PlanUsage::isHigh() const {
    return fraction() >= 0.9;
}

bool PlanUsage::isCapped() const {
    return valid && (hasLimit || limitReached());
}

QString PlanUsage::planDisplay() const {
    const QString raw = plan.isEmpty() ? entitlementPlan : plan;
    const QString normalized = raw.trimmed().toLower();
    if (normalized.isEmpty())
        return {};
    QString display = normalized;
    display[0] = display.at(0).toUpper();
    return display;
}

QString PlanUsage::usageText() const {
    if (!valid)
        return {};
    const QString window = windowText(weekly);
    if (hasLimit) {
        return QStringLiteral("%1 / %2 words %3")
            .arg(formatIndianNumber(words), formatIndianNumber(limit), window);
    }
    return QStringLiteral("%1 words %2").arg(formatIndianNumber(words), window);
}

QString PlanUsage::tooltip() const {
    if (!valid)
        return {};
    const QString window = windowText(weekly);
    if (hasLimit) {
        return QStringLiteral("%1 of %2 words %3")
            .arg(formatIndianNumber(words), formatIndianNumber(limit), window);
    }
    return QStringLiteral("%1 words %2").arg(formatIndianNumber(words), window);
}

QString PlanUsage::resetLine() const {
    if (!valid)
        return {};
    const QString date = monthDay(periodEnd);
    const QString resetDay = weekly ? QStringLiteral("Monday") : date;
    switch (blockOf(*this)) {
    case Block::Disabled:
        return QStringLiteral("This account is turned off. Contact Sarvam support to turn it back on.");
    case Block::MonthAudio:
        if (!date.isEmpty())
            return QStringLiteral("You've used this month's recording time. It resets on %1.").arg(date);
        return QStringLiteral("You've used this month's recording time.");
    case Block::WeekWords:
        return QStringLiteral("You've used this week's words. They reset on Monday.");
    case Block::MonthWords:
        if (!date.isEmpty())
            return QStringLiteral("You've used this month's words. They reset on %1.").arg(date);
        return QStringLiteral("You've used this month's words.");
    case Block::None:
        if (hasLimit && limit > 0 && words >= limit) {
            if (weekly)
                return QStringLiteral("You've used this week's words. They reset on Monday.");
            if (!date.isEmpty())
                return QStringLiteral("You've used this month's words. They reset on %1.").arg(date);
            return QStringLiteral("You've used this month's words.");
        }
        if (!resetDay.isEmpty())
            return QStringLiteral("Resets on %1").arg(resetDay);
        return {};
    }
    return {};
}

QString PlanUsage::limitText() const {
    if (!valid)
        return {};
    if (allowed) {
        if (!hasWeeklyRemaining || weeklyRemaining > 0) {
            if (!hasWordsRemaining || wordsRemaining > 0)
                return {};
        }
    }
    if (reason == QLatin1String("weekly_word_limit_exceeded"))
        return QStringLiteral("You've used this week's words. They reset on Monday.");
    if (reason == QLatin1String("monthly_word_limit_exceeded"))
        return QStringLiteral("You've used this month's words. They renew next month.");
    if (reason == QLatin1String("monthly_audio_limit_exceeded"))
        return QStringLiteral("You've used this month's talking time. It renews next month.");
    if (reason == QLatin1String("org_disabled"))
        return QStringLiteral("Your workspace is turned off. Ask its admin to turn it back on.");
    if (hasWeeklyRemaining && weeklyRemaining <= 0)
        return QStringLiteral("You've used this week's words. They reset on Monday.");
    if (hasWordsRemaining && wordsRemaining <= 0)
        return QStringLiteral("You've used this month's words. They renew next month.");
    return QStringLiteral("Kivi can't take new words right now. Settings ▸ Plan & billing says why.");
}

QString PlanUsage::remainingText() const {
    if (!valid)
        return {};
    qint64 remaining = 0;
    bool known = false;
    if (hasWeeklyRemaining) {
        remaining = weeklyRemaining;
        known = true;
    } else if (hasWordsRemaining) {
        remaining = wordsRemaining;
        known = true;
    } else if (hasLimit) {
        remaining = std::max<qint64>(0, limit - words);
        known = true;
    }
    if (!known)
        return {};
    return QStringLiteral("%1 left").arg(formatIndianNumber(std::max<qint64>(0, remaining)));
}

QString PlanUsage::wordsBenefit() const {
    if (!valid)
        return QStringLiteral("Unavailable");
    if (hasLimit)
        return QStringLiteral("%1 / %2")
            .arg(formatIndianNumber(limit), weekly ? QStringLiteral("week") : QStringLiteral("month"));
    return QStringLiteral("Unlimited");
}

QString PlanUsage::licenceText() const {
    if (!hasGrant || grantExpiresAt.trimmed().isEmpty())
        return {};
    QDateTime expiry = QDateTime::fromString(grantExpiresAt, Qt::ISODate);
    if (!expiry.isValid())
        expiry = QDateTime::fromString(grantExpiresAt, Qt::ISODateWithMs);
    if (!expiry.isValid())
        return QStringLiteral("Active");
    return QStringLiteral("Active until %1")
        .arg(QLocale(QLocale::English, QLocale::UnitedKingdom)
                 .toString(expiry.toLocalTime().date(), QStringLiteral("d MMM yyyy")));
}

QString PlanUsage::licenceNote() const {
    if (!hasGrant || grantAppliesToSession)
        return {};
    if (!grantOrgName.trimmed().isEmpty()) {
        return QStringLiteral("This license is on %1. Switch to it to use Pro.")
            .arg(grantOrgName.trimmed());
    }
    return QStringLiteral("This license is on your personal account. Switch to it to use Pro.");
}

} // namespace Kivi
