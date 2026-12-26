#include "ui/models/limitnotice.h"

using namespace Qt::StringLiterals;

namespace kivi::ui {
namespace {

Message weekUsed() {
    return {QT_TRANSLATE_NOOP("Kivi", "You’ve used this week’s words. They reset on Monday."), {}, {}};
}

Message monthUsed() {
    return {QT_TRANSLATE_NOOP("Kivi", "You’ve used this month’s words. They renew next month."), {}, {}};
}

} // namespace

Message LimitNotice::limit(const UsageLeft &usage) {
    const bool noneThisWeek = usage.hasWeeklyRemaining && usage.weeklyRemaining <= 0;
    const bool noneThisMonth = usage.hasWordsRemaining && usage.wordsRemaining <= 0;
    if (!usage.loaded || (usage.allowed && !noneThisWeek && !noneThisMonth))
        return {};
    if (usage.reason == "weekly_word_limit_exceeded"_L1)
        return weekUsed();
    if (usage.reason == "monthly_word_limit_exceeded"_L1)
        return monthUsed();
    if (usage.reason == "monthly_audio_limit_exceeded"_L1)
        return {QT_TRANSLATE_NOOP("Kivi", "You’ve used this month’s talking time. It renews next month."),
                {},
                {}};
    if (usage.reason == "org_disabled"_L1)
        return {QT_TRANSLATE_NOOP("Kivi", "Your workspace is turned off. Ask its admin to turn it back on."), {}, {}};
    if (noneThisWeek)
        return weekUsed();
    if (noneThisMonth)
        return monthUsed();
    return {QT_TRANSLATE_NOOP("Kivi", "Kivi can’t take new words right now. Settings ▸ Plan says why."), {}, {}};
}

} // namespace kivi::ui
