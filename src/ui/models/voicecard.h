#pragma once

#include "core/types.h"
#include "ui/models/recentlayout.h"

#include <QDateTime>
#include <QString>
#include <QStringList>
#include <QVariantMap>
#include <QVector>

namespace kivi::ui {

struct VoiceUse {
    int edits = 0;
    int asks = 0;
    bool usedEdit = false;
    bool usedHey = false;
};

// One of today's two counts.
struct VoiceCount {
    int count = 0;
    Message caption;
    Message tip;
};

enum class VoiceHowToTab { Edit, HeyKivi };

struct VoiceCardCopy {
    Message label;
    Message headline; // empty when the counts stand in its place
    Message line;
    Message askLabel;
    QVector<Message> asks;
    QVector<VoiceCount> counts;
    Message foot;
    VoiceHowToTab howTo = VoiceHowToTab::Edit;
    bool everUsed = false;
};

// The voice quick card: today's edits and asks, and the how-to line.
class VoiceCard {
public:
    static VoiceUse use(const QVector<RecentFinished> &takes, const Conversations &conversations,
                        const QDateTime &nowLocal);
    static VoiceCardCopy copy(const VoiceUse &use, const QStringList &heyKiviKeys, bool firstDay);

private:
    VoiceCard() = delete;
};

QVariantMap voiceCardMap(const VoiceCardCopy &card);

} // namespace kivi::ui
