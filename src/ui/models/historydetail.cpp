#include "ui/models/historydetail.h"

#include <QLocale>
#include <QRegularExpression>

#include <utility>

using namespace Qt::StringLiterals;

namespace kivi::ui {

namespace {

Message sentence(const char *source) {
    return Message{source, {}, {}};
}

QString sourceText(const char *source) {
    return QString::fromUtf8(source);
}

bool heyKivi(const HistoryTake &take) {
    return take.kind == HistoryKind::HeyKivi;
}

bool textHasWords(const HistoryTake &take) {
    return !take.formattedText.trimmed().isEmpty() || !take.rawText.trimmed().isEmpty();
}

bool failedTake(const HistoryTake &take) {
    if (textHasWords(take))
        return take.capture == HistoryCapture::AudioPending;
    return true;
}

QString collapseWhitespace(const QString &text) {
    const QStringList parts = text.split(QRegularExpression(u"\\s+"_s), Qt::SkipEmptyParts);
    return parts.join(QLatin1Char(' '));
}

bool dayFirstLocale() {
    const QString pattern = QLocale().dateFormat(QLocale::ShortFormat).trimmed();
    return !pattern.startsWith(QLatin1Char('M'));
}

QString dayTitle(const QDate &day, const QDate &today) {
    if (day == today)
        return sourceText(QT_TRANSLATE_NOOP("Kivi", "Today"));
    if (day == today.addDays(-1))
        return sourceText(QT_TRANSLATE_NOOP("Kivi", "Yesterday"));
    if (day >= today.addDays(-6) && day < today)
        return QLocale().dayName(day.dayOfWeek(), QLocale::LongFormat);

    const bool thisYear = day.year() == today.year();
    const QString month = QLocale().monthName(day.month(), QLocale::LongFormat);
    if (dayFirstLocale()) {
        QString title = u"%1 %2"_s.arg(day.day()).arg(month);
        if (!thisYear)
            title += u" %1"_s.arg(day.year());
        return title;
    }
    QString title = u"%1 %2"_s.arg(month).arg(day.day());
    if (!thisYear)
        title += u", %1"_s.arg(day.year());
    return title;
}

QString timeLabel(const QDateTime &local) {
    int hour = local.time().hour() % 12;
    if (hour == 0)
        hour = 12;
    const QString minute = u"%1"_s.arg(local.time().minute(), 2, 10, QLatin1Char('0'));
    const char *meridiem = local.time().hour() < 12 ? QT_TRANSLATE_NOOP("Kivi", "AM")
                                                     : QT_TRANSLATE_NOOP("Kivi", "PM");
    return u"%1:%2\u202f%3"_s.arg(hour).arg(minute).arg(sourceText(meridiem));
}

QString metadataLine(const QDateTime &created, const QDate &today) {
    const QDateTime local = created.toLocalTime();
    return u"%1, %2"_s.arg(dayTitle(local.date(), today), timeLabel(local));
}

QString appLabel(const HistoryTake &take) {
    const QString name = take.appName.trimmed();
    if (!name.isEmpty())
        return name;
    return sourceText(QT_TRANSLATE_NOOP("Kivi", "Unknown app"));
}

QString quotedAsk(const HistoryTake &take, const QString &compared) {
    QString ask = take.conversationAsk.isEmpty() ? take.conversationTitle : take.conversationAsk;
    ask = ask.trimmed();
    if (ask.isEmpty() || collapseWhitespace(ask) == collapseWhitespace(compared))
        return {};
    ask.replace(QLatin1Char('\n'), QLatin1Char(' '));
    ask.replace(QLatin1Char('\r'), QLatin1Char(' '));
    return u"“%1”"_s.arg(ask);
}

const char *couldNotFinishThisOneSource() {
    return QT_TRANSLATE_NOOP("Kivi", "Kivi couldn’t finish this one.");
}

Message couldNotFinishThisOne() {
    return sentence(couldNotFinishThisOneSource());
}

QString mutedLine(const HistoryTake &take) {
    if (take.conversationStatusText.has_value())
        return *take.conversationStatusText;
    return sourceText(couldNotFinishThisOneSource());
}

Message stillCouldNotFinish() {
    return sentence(QT_TRANSLATE_NOOP("Kivi", "Still couldn’t finish"));
}

Message couldNotFinishThisTake() {
    return sentence(QT_TRANSLATE_NOOP("Kivi", "Kivi couldn’t finish this take"));
}

Message incompleteAudioSentence() {
    return sentence(QT_TRANSLATE_NOOP(
        "Kivi", "Your audio is on this PC but is incomplete, so it can only be downloaded."));
}

Message failureMessage(const HistoryTake &take, bool retryStillFailed) {
    if (take.canRetry) {
        if (retryStillFailed) {
            return sentence(QT_TRANSLATE_NOOP(
                "Kivi",
                "Kivi still can’t reach the server. Check your internet, then try again. "
                "Your audio is safe on this PC."));
        }
        return sentence(QT_TRANSLATE_NOOP(
            "Kivi",
            "The network dropped before Kivi finished. Your audio is saved on this PC, so you can try again."));
    }
    if (take.incompleteAudio)
        return incompleteAudioSentence();
    if (take.capture == HistoryCapture::Complete || take.capture == HistoryCapture::Retried
        || take.capture == HistoryCapture::Suspect) {
        return sentence(QT_TRANSLATE_NOOP(
            "Kivi", "No words came through in this take, and no audio was kept to try again."));
    }
    return sentence(QT_TRANSLATE_NOOP(
        "Kivi", "The connection dropped before any audio reached Kivi, so there is nothing to try again with."));
}

Message audioDescription(const HistoryTake &take) {
    if (take.partialRecording) {
        return sentence(QT_TRANSLATE_NOOP(
            "Kivi", "partial recording · kivi closed before it finished — retry sends what was saved"));
    }
    if (take.audioIncomplete) {
        return sentence(QT_TRANSLATE_NOOP(
            "Kivi", "incomplete recording · only the saved beginning is available"));
    }
    return sentence(QT_TRANSLATE_NOOP("Kivi", "incomplete recording · some audio is missing"));
}

struct TextMeasure {
    double size = 23.0;
    double line = 32.0;
};

TextMeasure measureText(const QString &text) {
    const int length = text.size();
    if (length <= 140)
        return {23.0, 32.0};
    if (length > 420)
        return {18.0, 28.0};
    return {20.0, 29.0};
}

Message originalNote(const HistoryTake &take, bool hasOriginal) {
    if (hasOriginal)
        return {};
    if (!take.rawText.trimmed().isEmpty())
        return sentence(QT_TRANSLATE_NOOP("Kivi", "No changes"));
    return sentence(QT_TRANSLATE_NOOP("Kivi", "Original not saved"));
}

void fillConversation(HistoryPane &view, const HistoryTake &take) {
    const QString copy = take.conversationCopyText.value_or(QString());
    if (view.muted) {
        if (take.conversationStatusText.has_value()) {
            view.outcomeText = Message::text(*take.conversationStatusText);
            view.displayText = *take.conversationStatusText;
        } else {
            view.outcomeText = couldNotFinishThisOne();
        }
        view.quotedAsk = quotedAsk(take, mutedLine(take));
    } else {
        view.replyText = copy;
        view.displayText = copy;
        view.copyText = copy;
        view.quotedAsk = quotedAsk(take, copy);
    }
    view.textSize = 20.0;
    view.textLineHeight = 29.0;
}

void fillBody(HistoryPane &view, const HistoryTake &take, bool showOriginal) {
    const QString raw = take.rawText.trimmed();
    view.hasOriginal = !raw.isEmpty() && raw != take.formattedText.trimmed();
    view.originalNote = originalNote(take, view.hasOriginal);
    view.displayText = showOriginal && view.hasOriginal ? take.rawText : take.formattedText;
    view.copyText = view.displayText;
    const TextMeasure measure = measureText(take.formattedText);
    view.textSize = measure.size;
    view.textLineHeight = measure.line;
}

void fillFailure(HistoryPane &view, const HistoryTake &take, bool retryStillFailed) {
    const bool failed = view.state == HistoryPaneState::Failed;
    const bool unfinishedStrip = view.state == HistoryPaneState::Unfinished && take.canRetry;
    if (!failed && !unfinishedStrip && !retryStillFailed)
        return;
    view.failureTitle = retryStillFailed ? stillCouldNotFinish() : couldNotFinishThisTake();
    if (failed)
        view.failureMessage = failureMessage(take, retryStillFailed);
}

void fillDownload(HistoryPane &view, const HistoryTake &take, bool hey) {
    view.downloadAvailable = !hey && take.hasRetainedAudio;
    view.downloadLabel = take.incompleteAudio
                             ? sentence(QT_TRANSLATE_NOOP("Kivi", "Download incomplete audio"))
                             : sentence(QT_TRANSLATE_NOOP("Kivi", "Download audio"));
    const bool incomplete = take.hasRetainedAudio && take.incompleteAudio;
    view.downloadDescription = incomplete
                                   ? audioDescription(take)
                                   : sentence(QT_TRANSLATE_NOOP("Kivi", "Save the kept recording as a WAV file"));
}

} // namespace

HistoryDetail::HistoryDetail(HistoryTake take, QDate today, bool showOriginal, bool retryStillFailed)
    : m_take(std::move(take)), m_today(today), m_showOriginal(showOriginal), m_retryStillFailed(retryStillFailed) {}

HistoryPane HistoryDetail::pane() const {
    HistoryPane view;
    const bool hey = heyKivi(m_take);
    view.appLabel = appLabel(m_take);
    view.letterText = view.appLabel.left(1).toUpper();
    view.metadataLine = metadataLine(m_take.createdAt, m_today);
    view.conversation = hey;
    view.retried = !hey && m_take.retried;
    view.muted = hey && !m_take.conversationCopyText.has_value();
    if (!hey && failedTake(m_take))
        view.state = HistoryPaneState::Failed;
    else if (!hey && m_take.status == HistoryStatus::Unfinished)
        view.state = HistoryPaneState::Unfinished;
    view.hasText = hey ? !view.muted : view.state != HistoryPaneState::Failed;
    if (hey)
        fillConversation(view, m_take);
    else
        fillBody(view, m_take, m_showOriginal);
    if (!hey)
        fillFailure(view, m_take, m_retryStillFailed);
    fillDownload(view, m_take, hey);
    return view;
}

} // namespace kivi::ui
