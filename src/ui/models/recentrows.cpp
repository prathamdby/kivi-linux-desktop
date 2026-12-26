#include "ui/models/recentrows.h"

#include "ui/models/dates.h"
#include "ui/models/historytake.h"
#include "ui/models/text.h"

using namespace Qt::StringLiterals;

namespace kivi::ui {
namespace {

constexpr int kRowCharacters = 720;

QString sentence(const char *source) {
    return shown(Message{source, {}, {}});
}

// A conversation line keeps its first characters, cut at a word when it can.
QString rowText(QString text) {
    text = text.replace(u"\r\n"_s, u"\n"_s).trimmed();
    if (text.size() > kRowCharacters) {
        text.truncate(kRowCharacters);
        const qsizetype cut = qMax(text.lastIndexOf(u' '), text.lastIndexOf(u'\n'));
        if (cut > 0)
            text.truncate(cut);
        text += u'\u2026';
    }
    return collapsed(text);
}

RecentRowLook base(const RecentItem &item, const QDateTime &atUtc, const QDateTime &nowLocal,
                   const QString &appName, const QString &appId) {
    RecentRowLook look;
    look.id = item.id;
    look.kind = item.kind;
    look.app = takeApp(appName, appId);
    look.appId = appId;
    look.time = recordRowTime(atUtc.toLocalTime(), nowLocal);
    look.timeTip = recordRowTimeTip(atUtc.toLocalTime(), nowLocal);
    return look;
}

RecentRowLook finishedLook(const RecentItem &item, const QDateTime &nowLocal) {
    const RecentFinished &take = item.finished;
    RecentRowLook look = base(item, take.atUtc, nowLocal, take.appName, take.appId);
    look.captureId = take.captureId;
    look.mark = take.mode == RecentMode::Dictate ? RecentMark::None : RecentMark::Edit;
    const QString words = take.words();
    if (words.trimmed().isEmpty()) {
        look.muted = true;
        look.text = sentence(QT_TRANSLATE_NOOP("Kivi", "No words in this take."));
    } else {
        look.copyText = words;
        look.text = collapsed(words);
    }
    if (take.status == "retried"_L1) {
        look.badge = {QT_TRANSLATE_NOOP("Kivi", "Retried"), {}, {}};
        look.badgeTip = {QT_TRANSLATE_NOOP("Kivi",
                                           "Kivi couldn’t finish this take at first. It was retried and is done now."),
                         {},
                         {}};
    }
    return look;
}

RecentRowLook conversationLook(const RecentItem &item, const QDateTime &nowLocal) {
    const RecentConversation &talk = item.conversation;
    RecentRowLook look = base(item, talk.atUtc, nowLocal, talk.appName, talk.appId);
    look.mark = talk.kind == ConversationKind::Edit ? RecentMark::Edit : RecentMark::HeyKivi;
    look.copyText = talk.copyText;
    look.muted = talk.copyText.isNull();
    QString full = look.muted ? talk.statusText : talk.copyText;
    if (full.isNull())
        full = shown(unansweredLine());
    look.text = rowText(full);
    look.ask = quotedAsk(talk.ask, talk.title, full);
    return look;
}

QString savedText(const RecentUnfinished &take) {
    const QString &text = take.formattedText.trimmed().isEmpty() ? take.rawText : take.formattedText;
    return text.trimmed().isEmpty() ? QString() : text;
}

RecentRowLook unfinishedLook(const RecentItem &item, const QDateTime &nowLocal, const RetryFacts &facts,
                             RetryStage stage, bool retryingAll) {
    const RecentUnfinished &take = item.unfinished;
    RecentRowLook look = base(item, take.atUtc, nowLocal, take.appName, take.appId);
    look.captureId = take.captureId;
    look.mark = RecentMark::Failed;
    look.toRetry = item.toRetry;
    look.copyText = facts.savedText;
    const RetryRowText row = RetryCopy::recordRow(facts, stage);
    look.title = row.title;
    look.line = row.line;
    look.badge = RetryCopy::chip(stage);
    look.showsRetry = stage == RetryStage::None && take.canRetry && !retryingAll;
    look.showsClear = stage == RetryStage::None;
    return look;
}

QString kindName(RecentKind kind) {
    switch (kind) {
    case RecentKind::Finished:
        return u"finished"_s;
    case RecentKind::Conversation:
        return u"conversation"_s;
    case RecentKind::Unfinished:
        return u"unfinished"_s;
    }
    return {};
}

QString markName(RecentMark mark) {
    switch (mark) {
    case RecentMark::None:
        return {};
    case RecentMark::Edit:
        return u"edit"_s;
    case RecentMark::HeyKivi:
        return u"heyKivi"_s;
    case RecentMark::Failed:
        return u"failed"_s;
    }
    return {};
}

QString spokenName(const RecentRowLook &look) {
    if (look.kind == RecentKind::Unfinished)
        return shown(look.title) + u' ' + collapsed(shown(look.line)) + u", "_s + look.time;
    QStringList parts{look.app, look.time};
    if (look.kind == RecentKind::Finished && !look.badge.isEmpty())
        parts.append(sentence(QT_TRANSLATE_NOOP("Kivi", "retried")));
    if (look.kind == RecentKind::Conversation || !look.muted)
        parts.append(look.text);
    parts.removeAll(QString());
    return parts.join(u", "_s);
}

} // namespace

RecentRowLook RecentRows::look(const RecentItem &item, const QDateTime &nowLocal, RetryStage stage, bool stillFailed,
                               bool offline, bool retryingAll) {
    if (item.kind == RecentKind::Finished)
        return finishedLook(item, nowLocal);
    if (item.kind == RecentKind::Conversation)
        return conversationLook(item, nowLocal);
    const RecentUnfinished &take = item.unfinished;
    const RetryFacts facts{take.canRetry,         stillFailed,          offline,        take.partialRecording,
                           take.incompleteAudio, take.audioDescription, savedText(take)};
    return unfinishedLook(item, nowLocal, facts, stage, retryingAll);
}

QVariantMap recentRowMap(const RecentRowLook &look) {
    return {{u"id"_s, look.id},
            {u"captureId"_s, look.captureId},
            {u"kind"_s, kindName(look.kind)},
            {u"mark"_s, markName(look.mark)},
            {u"text"_s, look.text},
            {u"ask"_s, look.ask},
            {u"copyText"_s, look.copyText},
            {u"copyable"_s, !look.copyText.isNull()},
            {u"time"_s, look.time},
            {u"timeTip"_s, look.timeTip},
            {u"app"_s, look.app},
            {u"appId"_s, look.appId},
            {u"title"_s, shown(look.title)},
            {u"line"_s, collapsed(shown(look.line))},
            {u"badge"_s, shown(look.badge)},
            {u"badgeTip"_s, shown(look.badgeTip)},
            {u"muted"_s, look.muted},
            {u"toRetry"_s, look.toRetry},
            {u"showsRetry"_s, look.showsRetry},
            {u"showsClear"_s, look.showsClear},
            {u"accessibleName"_s, spokenName(look)}};
}

} // namespace kivi::ui
