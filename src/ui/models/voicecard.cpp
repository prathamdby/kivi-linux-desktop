#include "ui/models/voicecard.h"

#include "ui/models/text.h"

#include <algorithm>

using namespace Qt::StringLiterals;

namespace kivi::ui {
namespace {

Message message(const char *source, const QStringList &args = {}) {
    return {source, args, {}};
}

int onDay(const QVector<QDateTime> &times, const QDateTime &nowLocal) {
    return int(std::count_if(times.cbegin(), times.cend(),
                             [&nowLocal](const QDateTime &at) { return sameDay(at, nowLocal); }));
}

void invite(VoiceCardCopy &card, const QStringList &heyKiviKeys) {
    card.label = message(QT_TRANSLATE_NOOP("Kivi", "Voice edit and Hey Kivi. Ask Kivi"));
    card.headline = message(QT_TRANSLATE_NOOP("Kivi", "Ask Kivi"));
    if (heyKiviKeys.isEmpty())
        card.line = message(QT_TRANSLATE_NOOP("Kivi", "Turn on the Hey Kivi key in Settings first."));
    else
        card.line = message(QT_TRANSLATE_NOOP("Kivi", "Select text, press %1 and ask for changes"),
                            {heyKiviKeys.join(u" + "_s)});
}

void count(VoiceCardCopy &card, const VoiceUse &use) {
    card.label = message(QT_TRANSLATE_NOOP("Kivi", "Voice edit and Hey Kivi. %1 and %2 today"),
                         {counted(use.edits, QT_TRANSLATE_NOOP("Kivi", "voice edit"),
                                  QT_TRANSLATE_NOOP("Kivi", "voice edits")),
                          counted(use.asks, QT_TRANSLATE_NOOP("Kivi", "Hey Kivi ask"),
                                  QT_TRANSLATE_NOOP("Kivi", "Hey Kivi asks"))});
    card.askLabel = message(QT_TRANSLATE_NOOP("Kivi", "Ask Kivi"));
    card.counts = {{use.edits,
                    message(use.edits == 1 ? QT_TRANSLATE_NOOP("Kivi", "voice edit")
                                           : QT_TRANSLATE_NOOP("Kivi", "voice edits")),
                    message(QT_TRANSLATE_NOOP("Kivi", "Voice edits today"))},
                   {use.asks,
                    message(use.asks == 1 ? QT_TRANSLATE_NOOP("Kivi", "Hey Kivi ask")
                                          : QT_TRANSLATE_NOOP("Kivi", "Hey Kivi asks")),
                    message(QT_TRANSLATE_NOOP("Kivi", "Hey Kivi asks today"))}};
}

QVariantMap countMap(const VoiceCount &count) {
    const QString figure = grouped(count.count);
    return {{u"count"_s, count.count},
            {u"figure"_s, figure},
            {u"caption"_s, shown(count.caption)},
            {u"tip"_s, shown(count.tip)},
            {u"accessibleName"_s, figure + u' ' + shown(count.caption)}};
}

} // namespace

VoiceUse VoiceCard::use(const QVector<RecentFinished> &takes, const Conversations &conversations,
                        const QDateTime &nowLocal) {
    VoiceUse use{0, 0, conversations.usedEdit, conversations.usedHey};
    for (const RecentFinished &take : takes) {
        if (take.mode != RecentMode::Edit)
            continue;
        use.usedEdit = true;
        if (hasResult(take) && sameDay(take.atUtc, nowLocal))
            ++use.edits;
    }
    const int editTurns = onDay(conversations.editTurnsUtc, nowLocal);
    use.edits += editTurns;
    use.asks = qMax(0, onDay(conversations.turnsUtc, nowLocal) - editTurns);
    return use;
}

VoiceCardCopy VoiceCard::copy(const VoiceUse &use, const QStringList &heyKiviKeys, bool firstDay) {
    VoiceCardCopy card;
    card.asks = {message(QT_TRANSLATE_NOOP("Kivi", "Make this a short reply in Hindi")),
                 message(QT_TRANSLATE_NOOP("Kivi", "Turn this into bullets"))};
    card.foot = message(QT_TRANSLATE_NOOP("Kivi", "How it works"));
    // Someone who only ever edited by voice is shown Hey Kivi next.
    card.howTo = use.usedEdit && !use.usedHey ? VoiceHowToTab::HeyKivi : VoiceHowToTab::Edit;
    card.everUsed = (use.usedEdit || use.usedHey) && !firstDay;
    if (card.everUsed)
        count(card, use);
    else
        invite(card, heyKiviKeys);
    return card;
}

QVariantMap voiceCardMap(const VoiceCardCopy &card) {
    QStringList asks;
    for (const Message &ask : card.asks)
        asks.append(shown(ask));
    QVariantList counts;
    for (const VoiceCount &count : card.counts)
        counts.append(countMap(count));
    return {{u"label"_s, shown(card.label)},
            {u"headline"_s, shown(card.headline)},
            {u"line"_s, shown(card.line)},
            {u"askLabel"_s, shown(card.askLabel)},
            {u"asks"_s, asks},
            {u"counts"_s, counts},
            {u"foot"_s, shown(card.foot)},
            {u"howToTab"_s, card.howTo == VoiceHowToTab::HeyKivi ? u"hey"_s : u"edit"_s},
            {u"everUsed"_s, card.everUsed}};
}

} // namespace kivi::ui
