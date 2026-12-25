#pragma once

#include "core/ports.h"
#include "store/history.h"

#include <QByteArray>
#include <QJsonObject>
#include <QStringList>

#include <optional>

namespace Kivi {
class RetainedAudioStore;
}

namespace kivi::take {

// A take to run again: from its recording, or from its raw text when `pcm` is empty.
struct RetrySource {
    TakeRecord original;
    QByteArray pcm;
};

// What is stored beside a recording, enough to retry it without its history row.
QJsonObject recordingMeta(const TakeRecord &record, const QString &label);

// The unfinished takes that can be run again: those of the current workspace
// that still have a recording or raw text.
class RetrySources {
public:
    RetrySources(const HistoryStore &history, Kivi::RetainedAudioStore &recordings, const AccountPort &account);

    QStringList all() const; // newest first
    std::optional<RetrySource> load(const QString &takeId, Message *whyNot) const;

private:
    const HistoryStore &m_history;
    Kivi::RetainedAudioStore &m_recordings;
    const AccountPort &m_account;
};

} // namespace kivi::take
