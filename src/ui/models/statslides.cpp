#include "ui/models/statslides.h"

#include "ui/models/text.h"
#include "ui/models/wordladder.h"

#include <cmath>

using namespace Qt::StringLiterals;

namespace kivi::ui {
namespace {

Message message(const char *source, const QStringList &args = {}) {
    return {source, args, {}};
}

StatSlide todaySlide(const DayStats &day, const QString &dictateKey) {
    StatSlide slide{u"today"_s, message(QT_TRANSLATE_NOOP("Kivi", "Words today")), {}, {}, {}, false};
    slide.figure = day.words == 0 ? message(QT_TRANSLATE_NOOP("Kivi", "No words yet"))
                                  : Message::text(grouped(day.words));
    if (!day.hasEverTaken && !dictateKey.isEmpty()) {
        slide.caption = message(QT_TRANSLATE_NOOP("Kivi", "Hold %1 to dictate"), {dictateKey});
        slide.firstDay = true;
    } else if (day.words == 0) {
        slide.caption = message(QT_TRANSLATE_NOOP("Kivi", "today"));
    } else if (day.takes == 1) {
        slide.caption = message(day.words == 1 ? QT_TRANSLATE_NOOP("Kivi", "word today, in 1 take")
                                               : QT_TRANSLATE_NOOP("Kivi", "words today, in 1 take"));
    } else {
        slide.caption = message(day.words == 1 ? QT_TRANSLATE_NOOP("Kivi", "word today, in %1 takes")
                                               : QT_TRANSLATE_NOOP("Kivi", "words today, in %1 takes"),
                                {grouped(day.takes)});
    }
    return slide;
}

// Minutes that typing today's words would have taken beyond saying them.
std::optional<StatSlide> savedSlide(const DayStats &day) {
    if (!day.durationsKnown || day.words == 0)
        return std::nullopt;
    const int saved = int(std::floor(day.words / TakeStats::typingWpm - day.seconds / 60.0));
    if (saved <= 0)
        return std::nullopt;
    const auto [figure, unit] = TakeStats::minutes(saved);
    return StatSlide{u"saved"_s,
                     message(QT_TRANSLATE_NOOP("Kivi", "Saved today")),
                     Message::text(figure),
                     unit,
                     message(QT_TRANSLATE_NOOP("Kivi", "of typing saved today")),
                     false};
}

std::optional<StatSlide> topAppSlide(const DayStats &day) {
    if (day.apps.isEmpty() || day.apps.first().name.isEmpty())
        return std::nullopt;
    const DayStats::App &top = day.apps.first();
    const char *line = top.words == 1 ? QT_TRANSLATE_NOOP("Kivi", "is where you talk most: %1 word today")
                                      : QT_TRANSLATE_NOOP("Kivi", "is where you talk most: %1 words today");
    return StatSlide{u"topApp"_s,
                     message(QT_TRANSLATE_NOOP("Kivi", "Where you talk most")),
                     Message::text(top.name),
                     {},
                     message(line, {grouped(top.words)}),
                     false};
}

Message allTimeCaption(qint64 words, bool historyWhole) {
    const bool one = words == 1;
    if (!historyWhole)
        return message(one ? QT_TRANSLATE_NOOP("Kivi", "word on this PC so far")
                           : QT_TRANSLATE_NOOP("Kivi", "words on this PC so far"));
    if (const std::optional<LadderPick> pick = WordLadder::pick(words))
        return message(one ? QT_TRANSLATE_NOOP("Kivi", "word since you started.\nAbout %1.")
                           : QT_TRANSLATE_NOOP("Kivi", "words since you started.\nAbout %1."),
                       {pick->big});
    return message(one ? QT_TRANSLATE_NOOP("Kivi", "word since you started")
                       : QT_TRANSLATE_NOOP("Kivi", "words since you started"));
}

std::optional<StatSlide> allTimeSlide(const DayStats &day, bool historyWhole) {
    StatSlide slide{u"allTime"_s, message(QT_TRANSLATE_NOOP("Kivi", "Words, all time")), {}, {}, {}, false};
    if (!day.lifetimeWords) {
        slide.figure = message(QT_TRANSLATE_NOOP("Kivi", "Counting…"));
        slide.caption = message(QT_TRANSLATE_NOOP("Kivi", "your words since you started"));
        return slide;
    }
    if (*day.lifetimeWords <= 0)
        return std::nullopt;
    slide.figure = Message::text(grouped(*day.lifetimeWords));
    slide.caption = allTimeCaption(*day.lifetimeWords, historyWhole);
    return slide;
}

QString spokenName(const StatSlide &slide) {
    if (slide.firstDay)
        return shown(slide.figure) + u". "_s + shown(slide.caption);
    const QString figure = (shown(slide.figure) + u' ' + shown(slide.unit)).trimmed();
    return shown(slide.label) + u": "_s + figure + u". "_s + shown(slide.caption);
}

} // namespace

QVector<StatSlide> StatSlides::slides(const DayStats &day, bool historyWhole, const QString &dictateKey) {
    QVector<StatSlide> slides{todaySlide(day, dictateKey)};
    if (!day.hasEverTaken)
        return slides;
    for (const std::optional<StatSlide> &slide :
         {savedSlide(day), topAppSlide(day), allTimeSlide(day, historyWhole)}) {
        if (slide)
            slides.append(*slide);
    }
    return slides;
}

QVariantMap statSlideMap(const StatSlide &slide) {
    return {{u"id"_s, slide.id},
            {u"label"_s, shown(slide.label)},
            {u"figure"_s, shown(slide.figure)},
            {u"unit"_s, shown(slide.unit)},
            {u"caption"_s, shown(slide.caption)},
            {u"firstDay"_s, slide.firstDay},
            {u"accessibleName"_s, spokenName(slide)}};
}

} // namespace kivi::ui
