#include "core/record_recent.h"

#include <QHash>
#include <QLocale>
#include <QRegularExpression>
#include <QUuid>

#include <algorithm>
#include <cmath>

namespace Kivi {

namespace {

QDateTime utcOf(const QDateTime &value) {
    return value.isValid() ? value.toUTC() : value;
}

QString canonicalUuid(const QString &raw) {
    const QString trimmed = raw.trimmed();
    if (trimmed.isEmpty())
        return {};
    const QUuid uuid(trimmed);
    if (uuid.isNull())
        return trimmed;
    return uuid.toString(QUuid::WithoutBraces);
}

QString collapseText(const QString &text) {
    static const QRegularExpression whitespace(QStringLiteral("\\s+"));
    return text.split(whitespace, Qt::SkipEmptyParts).join(QLatin1Char(' '));
}

QString makeRowText(const QString &input) {
    if (input.isEmpty())
        return {};
    QString text = input;
    if (text.size() > 5760)
        text = text.left(1440);
    text.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    text.replace(QLatin1Char('\r'), QLatin1Char('\n'));
    text = text.trimmed();
    if (text.size() > 720) {
        QString head = text.left(720);
        const qsizetype cut = head.lastIndexOf(QRegularExpression(QStringLiteral("[ \\n]")));
        if (cut > 0)
            head = head.left(cut);
        text = head + QStringLiteral("…");
    }
    while (text.contains(QStringLiteral("\n\n\n")))
        text.replace(QStringLiteral("\n\n\n"), QStringLiteral("\n\n"));
    return text;
}

const QHash<QString, QString> &knownAppNames() {
    static const QHash<QString, QString> names{
        {QStringLiteral("com.anthropic.claudefordesktop"), QStringLiteral("Claude")},
        {QStringLiteral("claude.exe"), QStringLiteral("Claude")},
        {QStringLiteral("com.todesktop.230313mzl4w4u92"), QStringLiteral("Cursor")},
        {QStringLiteral("cursor.exe"), QStringLiteral("Cursor")},
        {QStringLiteral("com.microsoft.vscode"), QStringLiteral("Visual Studio Code")},
        {QStringLiteral("code.exe"), QStringLiteral("Visual Studio Code")},
        {QStringLiteral("com.apple.mobilesms"), QStringLiteral("Messages")},
        {QStringLiteral("com.tinyspeck.slackmacgap"), QStringLiteral("Slack")},
        {QStringLiteral("slack.exe"), QStringLiteral("Slack")},
        {QStringLiteral("net.whatsapp.whatsapp"), QStringLiteral("WhatsApp")},
        {QStringLiteral("whatsapp.exe"), QStringLiteral("WhatsApp")},
        {QStringLiteral("org.whispersystems.signal-desktop"), QStringLiteral("Signal")},
        {QStringLiteral("signal.exe"), QStringLiteral("Signal")},
        {QStringLiteral("com.microsoft.teams2"), QStringLiteral("Microsoft Teams")},
        {QStringLiteral("ms-teams.exe"), QStringLiteral("Microsoft Teams")},
        {QStringLiteral("com.microsoft.outlook"), QStringLiteral("Microsoft Outlook")},
        {QStringLiteral("outlook.exe"), QStringLiteral("Microsoft Outlook")},
        {QStringLiteral("chrome.exe"), QStringLiteral("Google Chrome")},
        {QStringLiteral("brave.exe"), QStringLiteral("Brave Browser")},
        {QStringLiteral("kivi.exe"), QStringLiteral("Kivi")},
        {QStringLiteral("chatgpt.exe"), QStringLiteral("ChatGPT")},
        {QStringLiteral("excel.exe"), QStringLiteral("Microsoft Excel")},
        {QStringLiteral("winword.exe"), QStringLiteral("Microsoft Word")},
        {QStringLiteral("powerpnt.exe"), QStringLiteral("Microsoft PowerPoint")},
        {QStringLiteral("copilot.exe"), QStringLiteral("Microsoft Copilot")},
        {QStringLiteral("copilotapp.exe"), QStringLiteral("Microsoft Copilot")},
        {QStringLiteral("windowsterminal.exe"), QStringLiteral("Windows Terminal")},
        {QStringLiteral("powershell.exe"), QStringLiteral("Windows PowerShell")},
        {QStringLiteral("pwsh.exe"), QStringLiteral("PowerShell")},
        {QStringLiteral("explorer.exe"), QStringLiteral("File Explorer")},
        {QStringLiteral("notepad.exe"), QStringLiteral("Notepad")},
        {QStringLiteral("msedge.exe"), QStringLiteral("Microsoft Edge")},
        {QStringLiteral("figma.exe"), QStringLiteral("Figma")},
        {QStringLiteral("discord.exe"), QStringLiteral("Discord")},
        {QStringLiteral("firefox.exe"), QStringLiteral("Firefox")},
        {QStringLiteral("notion.exe"), QStringLiteral("Notion")},
        {QStringLiteral("openconsole.exe"), QStringLiteral("Windows Terminal")},
        {QStringLiteral("wt.exe"), QStringLiteral("Windows Terminal")},
        {QStringLiteral("cmd.exe"), QStringLiteral("Command Prompt")},
        {QStringLiteral("conhost.exe"), QStringLiteral("Console Window Host")},
        {QStringLiteral("powershell_ise.exe"), QStringLiteral("Windows PowerShell ISE")},
    };
    return names;
}

// AppExecutablePathResolver.cs PresentationKey.
const QHash<QString, QString> &presentationAliases() {
    static const QHash<QString, QString> aliases{
        {QStringLiteral("chatgpt"), QStringLiteral("chatgpt.exe")},
        {QStringLiteral("com.openai.chat"), QStringLiteral("chatgpt.exe")},
        {QStringLiteral("slack"), QStringLiteral("slack.exe")},
        {QStringLiteral("com.tinyspeck.slackmacgap"), QStringLiteral("slack.exe")},
        {QStringLiteral("discord"), QStringLiteral("discord.exe")},
        {QStringLiteral("com.hnc.discord"), QStringLiteral("discord.exe")},
        {QStringLiteral("com.discord.discord"), QStringLiteral("discord.exe")},
        {QStringLiteral("com.discordapp.discord"), QStringLiteral("discord.exe")},
        {QStringLiteral("claude"), QStringLiteral("claude.exe")},
        {QStringLiteral("com.anthropic.claudefordesktop"), QStringLiteral("claude.exe")},
        {QStringLiteral("vscode"), QStringLiteral("code.exe")},
        {QStringLiteral("code"), QStringLiteral("code.exe")},
        {QStringLiteral("visual studio code"), QStringLiteral("code.exe")},
        {QStringLiteral("com.microsoft.vscode"), QStringLiteral("code.exe")},
        {QStringLiteral("brave"), QStringLiteral("brave.exe")},
        {QStringLiteral("brave-browser"), QStringLiteral("brave.exe")},
        {QStringLiteral("brave browser"), QStringLiteral("brave.exe")},
        {QStringLiteral("com.brave.browser"), QStringLiteral("brave.exe")},
        {QStringLiteral("brave web browser"), QStringLiteral("brave.exe")},
        {QStringLiteral("chrome"), QStringLiteral("chrome.exe")},
        {QStringLiteral("google chrome"), QStringLiteral("chrome.exe")},
        {QStringLiteral("google-chrome"), QStringLiteral("chrome.exe")},
        {QStringLiteral("com.google.chrome"), QStringLiteral("chrome.exe")},
        {QStringLiteral("com.sarvam.kivi"), QStringLiteral("kivi.exe")},
        {QStringLiteral("kivi"), QStringLiteral("kivi.exe")},
        {QStringLiteral("kivi.app"), QStringLiteral("kivi.exe")},
        {QStringLiteral("ai.sarvam.kivi"), QStringLiteral("kivi.exe")},
        {QStringLiteral("kivi.app.exe"), QStringLiteral("kivi.exe")},
        {QStringLiteral("microsoft excel"), QStringLiteral("excel.exe")},
        {QStringLiteral("excel"), QStringLiteral("excel.exe")},
        {QStringLiteral("com.microsoft.excel"), QStringLiteral("excel.exe")},
        {QStringLiteral("word"), QStringLiteral("winword.exe")},
        {QStringLiteral("com.microsoft.word"), QStringLiteral("winword.exe")},
        {QStringLiteral("microsoft word"), QStringLiteral("winword.exe")},
        {QStringLiteral("microsoft powerpoint"), QStringLiteral("powerpnt.exe")},
        {QStringLiteral("powerpoint"), QStringLiteral("powerpnt.exe")},
        {QStringLiteral("com.microsoft.powerpoint"), QStringLiteral("powerpnt.exe")},
        {QStringLiteral("copilot"), QStringLiteral("copilot.exe")},
        {QStringLiteral("microsoft copilot"), QStringLiteral("copilot.exe")},
        {QStringLiteral("windowsterminal"), QStringLiteral("windowsterminal.exe")},
        {QStringLiteral("wt.exe"), QStringLiteral("windowsterminal.exe")},
        {QStringLiteral("windows terminal"), QStringLiteral("windowsterminal.exe")},
        {QStringLiteral("windows powershell"), QStringLiteral("powershell.exe")},
        {QStringLiteral("powershell"), QStringLiteral("powershell.exe")},
        {QStringLiteral("pwsh"), QStringLiteral("pwsh.exe")},
        {QStringLiteral("file explorer"), QStringLiteral("explorer.exe")},
        {QStringLiteral("explorer"), QStringLiteral("explorer.exe")},
        {QStringLiteral("windows explorer"), QStringLiteral("explorer.exe")},
        {QStringLiteral("whatsapp"), QStringLiteral("whatsapp.exe")},
        {QStringLiteral("net.whatsapp.whatsapp"), QStringLiteral("whatsapp.exe")},
        {QStringLiteral("microsoft teams"), QStringLiteral("ms-teams.exe")},
        {QStringLiteral("teams"), QStringLiteral("ms-teams.exe")},
        {QStringLiteral("com.microsoft.teams"), QStringLiteral("ms-teams.exe")},
        {QStringLiteral("com.microsoft.teams2"), QStringLiteral("ms-teams.exe")},
        {QStringLiteral("ms-teams"), QStringLiteral("ms-teams.exe")},
        {QStringLiteral("outlook"), QStringLiteral("outlook.exe")},
        {QStringLiteral("microsoft outlook"), QStringLiteral("outlook.exe")},
        {QStringLiteral("com.microsoft.outlook"), QStringLiteral("outlook.exe")},
        {QStringLiteral("signal"), QStringLiteral("signal.exe")},
        {QStringLiteral("org.whispersystems.signal-desktop"), QStringLiteral("signal.exe")},
        {QStringLiteral("msedge"), QStringLiteral("msedge.exe")},
        {QStringLiteral("microsoft edge"), QStringLiteral("msedge.exe")},
        {QStringLiteral("com.microsoft.edgemac"), QStringLiteral("msedge.exe")},
        {QStringLiteral("notepad"), QStringLiteral("notepad.exe")},
    };
    return aliases;
}

QString presentationKey(QString identity) {
    identity = identity.trimmed();
    if (identity.endsWith(QStringLiteral(".exe"), Qt::CaseInsensitive) && !identity.contains(QLatin1Char('\\'))
        && !identity.contains(QLatin1Char('/')))
        identity = identity.toLower();
    const QString aliased = presentationAliases().value(identity.toLower());
    return aliased.isEmpty() ? identity.trimmed() : aliased;
}

QString knownName(const QString &identity) {
    QString text = identity;
    text.replace(QLatin1Char('\\'), QLatin1Char('/'));
    const qsizetype slash = text.lastIndexOf(QLatin1Char('/'));
    if (slash >= 0)
        text = text.mid(slash + 1);
    // AppDisplayNames.cs:176 looks up PresentationKey before the known name.
    return knownAppNames().value(presentationKey(text).toLower());
}

bool isSuiteName(const QString &label) {
    if (!label.contains(QStringLiteral("Operating System"), Qt::CaseInsensitive))
        return label.startsWith(QStringLiteral("Microsoft Office"), Qt::CaseInsensitive);
    return true;
}

QString conversationAppLabel(const RecordConversation &conversation) {
    const QString identity = !conversation.exePath.isEmpty()
                                 ? conversation.exePath
                                 : (!conversation.appBundleId.isEmpty() ? conversation.appBundleId : QString());
    const QString label = RecordCopy::appDisplayName(identity, RecordCopy::appFallbackName(identity));
    return label.trimmed().isEmpty() ? QStringLiteral("Unknown app") : label;
}

QString conversationRowText(const RecordConversation &conversation) {
    // HistoryRowViewModel.cs:517 mutes only a null copy string.
    const bool muted = conversation.conversationCopyText.isNull();
    QString full = muted
                       ? (conversation.conversationStatusText.isEmpty()
                              ? QStringLiteral("Kivi couldn’t finish this one.")
                              : conversation.conversationStatusText)
                       : conversation.conversationCopyText;
    return makeRowText(full);
}

QString conversationAsk(const RecordConversation &conversation) {
    const bool muted = conversation.conversationCopyText.isNull();
    const QString full = muted
                             ? (conversation.conversationStatusText.isEmpty()
                                    ? QStringLiteral("Kivi couldn’t finish this one.")
                                    : conversation.conversationStatusText)
                             : conversation.conversationCopyText;
    QString ask = !conversation.conversationAsk.trimmed().isEmpty()
                      ? conversation.conversationAsk
                      : conversation.conversationTitle;
    ask = ask.trimmed();
    if (ask.isEmpty() || collapseText(ask) == collapseText(full))
        return {};
    ask.replace(QLatin1Char('\n'), QLatin1Char(' '));
    ask.replace(QLatin1Char('\r'), QLatin1Char(' '));
    return ask;
}

QString badgeForConversation(const RecordConversation &conversation) {
    const QString kind = conversation.conversationKind.trimmed();
    if (kind.isEmpty() || kind == QLatin1String("HeyKivi"))
        return QStringLiteral("heyKivi");
    if (kind == QLatin1String("Edit"))
        return QStringLiteral("edit");
    return {};
}

QString joinedParts(const QStringList &parts) {
    QStringList nonEmpty;
    for (const QString &part : parts) {
        if (!part.isEmpty())
            nonEmpty.append(part);
    }
    return nonEmpty.join(QStringLiteral(", "));
}

} // namespace

QString RecordHistoryTake::displayText() const {
    if (!text.trimmed().isEmpty())
        return text;
    return rawText;
}

QString RecordFailedTake::effectiveKey() const {
    if (!key.isEmpty())
        return key;
    if (!captureId.isEmpty())
        return canonicalUuid(captureId);
    return QStringLiteral("audio:") + takeId;
}

RecordHomeConversations RecordHomeConversations::none() {
    return {};
}

QString RecordCopy::offlineHint() {
    return QStringLiteral("Takes stay on this PC. Retry them when you’re back online.");
}

QString RecordCopy::limitText(const RecordShellUsage &usage) {
    static const QString week = QStringLiteral("You’ve used this week’s words. They reset on Monday.");
    static const QString month = QStringLiteral("You’ve used this month’s words. They renew next month.");
    static const QString monthAudio = QStringLiteral("You’ve used this month’s talking time. It renews next month.");
    static const QString orgDisabled = QStringLiteral("Your workspace is turned off. Ask its admin to turn it back on.");
    static const QString fallback = QStringLiteral("Kivi can’t take new words right now. Settings ▸ Plan says why.");
    if (!usage.loaded)
        return {};
    if (usage.allowed) {
        const bool weeklyExhausted = usage.hasWeeklyRemaining && usage.weeklyRemaining <= 0;
        if (!weeklyExhausted && !(usage.hasWordsRemaining && usage.wordsRemaining <= 0))
            return {};
    }
    if (usage.reason == QLatin1String("weekly_word_limit_exceeded"))
        return week;
    if (usage.reason == QLatin1String("monthly_word_limit_exceeded"))
        return month;
    if (usage.reason == QLatin1String("monthly_audio_limit_exceeded"))
        return monthAudio;
    if (usage.reason == QLatin1String("org_disabled"))
        return orgDisabled;
    if (usage.hasWeeklyRemaining && usage.weeklyRemaining <= 0)
        return week;
    if (usage.hasWordsRemaining && usage.wordsRemaining <= 0)
        return month;
    return fallback;
}

QString RecordCopy::number(qint64 n) {
    return QLocale(QLocale::English, QLocale::India).toString(n);
}

QString RecordCopy::plural(qint64 n, const QString &one, const QString &many) {
    return number(n) + QLatin1Char(' ') + (n == 1 ? one : many);
}

QString RecordCopy::preview(const QString &text) {
    QString collapsed;
    collapsed.reserve(text.size());
    bool space = false;
    for (const QChar ch : text) {
        const bool isSpace = ch == QLatin1Char(' ') || ch == QLatin1Char('\t') || ch == QLatin1Char('\r')
                             || ch == QLatin1Char('\n') || ch == QChar(0x2028) || ch == QChar(0x2029);
        if (isSpace) {
            space = !collapsed.isEmpty();
        } else {
            if (space) {
                collapsed.append(QLatin1Char(' '));
                space = false;
            }
            collapsed.append(ch);
        }
    }
    return collapsed;
}

QString RecordCopy::time(const QDateTime &local) {
    const QTime t = local.time();
    const int hour = t.hour() % 12 == 0 ? 12 : t.hour() % 12;
    const QString period = t.hour() < 12 ? QStringLiteral("AM") : QStringLiteral("PM");
    return QStringLiteral("%1:%2\u202F%3")
        .arg(hour)
        .arg(t.minute(), 2, 10, QLatin1Char('0'))
        .arg(period);
}

QString RecordCopy::dayTitle(const QDateTime &dayValue, const QDateTime &nowValue) {
    const QDate day = dayValue.date();
    const QDate today = nowValue.date();
    if (day == today)
        return QStringLiteral("Today");
    if (day == today.addDays(-1))
        return QStringLiteral("Yesterday");
    if (day >= today.addDays(-6) && day < today)
        return QLocale(QLocale::English, QLocale::India).toString(day, QStringLiteral("dddd"));
    if (day.year() != today.year())
        return QLocale(QLocale::English, QLocale::India).toString(day, QStringLiteral("d MMMM yyyy"));
    return QLocale(QLocale::English, QLocale::India).toString(day, QStringLiteral("d MMMM"));
}

QString RecordCopy::rowTime(const QDateTime &local, const QDateTime &now) {
    if (local.date() == now.date())
        return time(local);
    if (local.date() > now.date())
        return QLocale(QLocale::English, QLocale::India).toString(local.date(), QStringLiteral("d MMM"));
    return dayTitle(local, now);
}

QString RecordCopy::rowTimeTip(const QDateTime &local, const QDateTime &now) {
    if (local.date() != now.date())
        return rowTime(local, now) + QStringLiteral(", ") + time(local);
    return {};
}

QString RecordCopy::appFallbackName(const QString &identity) {
    if (identity.trimmed().isEmpty())
        return QStringLiteral("kivi");
    QString text = identity.trimmed();
    if (const QString known = knownName(text); !known.isEmpty())
        return known;
    if (const QString known = knownAppNames().value(text.toLower()); !known.isEmpty())
        return known;
    QString leaf = text;
    leaf.replace(QLatin1Char('\\'), QLatin1Char('/'));
    const qsizetype slash = leaf.lastIndexOf(QLatin1Char('/'));
    if (slash >= 0)
        leaf = leaf.mid(slash + 1);
    if (const QString known = knownAppNames().value(leaf.toLower()); !known.isEmpty())
        return known;
    if (leaf.endsWith(QStringLiteral(".exe"), Qt::CaseInsensitive)) {
        leaf.chop(4);
    } else if (leaf.contains(QLatin1Char('.'))) {
        const QStringList parts = leaf.split(QLatin1Char('.'), Qt::SkipEmptyParts);
        if (!parts.isEmpty()) {
            const QString last = parts.constLast();
            leaf = (parts.size() > 1
                    && (last.compare(QStringLiteral("app"), Qt::CaseInsensitive) == 0
                        || last.compare(QStringLiteral("id"), Qt::CaseInsensitive) == 0))
                       ? parts.at(parts.size() - 2)
                       : last;
        }
    }
    leaf.replace(QRegularExpression(QStringLiteral("([a-z])([A-Z])|([A-Za-z])([0-9])|([0-9])([A-Za-z])")),
                 QStringLiteral("\\1\\3\\5 \\2\\4\\6"));
    leaf.replace(QLatin1Char('-'), QLatin1Char(' '));
    leaf.replace(QLatin1Char('_'), QLatin1Char(' '));
    leaf = leaf.trimmed();
    return leaf.isEmpty() ? QStringLiteral("kivi") : leaf;
}

QString RecordCopy::appDisplayName(const QString &identity, const QString &suppliedName) {
    if (const QString known = knownName(identity); !known.isEmpty())
        return known;
    if (suppliedName.trimmed().isEmpty())
        return appFallbackName(identity);
    const QString name = suppliedName.trimmed();
    if (const QString known = knownName(name); !known.isEmpty())
        return known;
    if (name.compare(identity, Qt::CaseInsensitive) != 0 && !isSuiteName(name)
        && !name.endsWith(QStringLiteral(".exe"), Qt::CaseInsensitive) && !name.contains(QLatin1Char('\\'))
        && !name.contains(QLatin1Char('/')) && !name.startsWith(QStringLiteral("com."), Qt::CaseInsensitive)
        && !name.startsWith(QStringLiteral("org."), Qt::CaseInsensitive))
        return name;
    return appFallbackName(identity);
}

QString RecordCopy::appLabel(const QString &exePath, const QString &appName) {
    const QString text = !exePath.trimmed().isEmpty() ? exePath : appName;
    if (text.trimmed().isEmpty())
        return {};
    const QString label = appDisplayName(text.trimmed(), appName);
    if (!label.trimmed().isEmpty())
        return label;
    return {};
}

QString RecordCopy::savedText(const RecordFailedTake &take) {
    QString text = take.formattedText.trimmed().isEmpty() ? take.rawText : take.formattedText;
    if (!text.trimmed().isEmpty())
        return text;
    return {};
}

QString RecordCopy::copyText(const RecordHistoryTake &take) {
    const QString text = take.displayText();
    return text.trimmed().isEmpty() ? QString() : text;
}

QString RecordCopy::copyText(const RecordConversation &conversation) {
    return conversation.conversationCopyText;
}

QString RecordCopy::collapseWhitespace(const QString &text) {
    return collapseText(text);
}

QString RecordCopy::firstTextElementUpper(const QString &text) {
    if (text.isEmpty())
        return QStringLiteral("·");
    const QList<uint> ucs = text.toUcs4();
    if (ucs.isEmpty())
        return QStringLiteral("·");
    QString first = QString::fromUcs4(&ucs.constFirst(), 1);
    return first.toUpper();
}

TakeRetryCopy::RowText TakeRetryCopy::recordRow(const RecordFailedTake &take, TakeRetryStage stage, bool stillFailed,
                                                bool offline) {
    switch (stage) {
    case TakeRetryStage::RetryingAutomatically:
        return {QStringLiteral("Kivi is trying this take again"),
                QStringLiteral("Retrying once on its own. Sending your recording…")};
    case TakeRetryStage::Waiting:
        return {QStringLiteral("Waiting to retry this take"),
                QStringLiteral("It starts when the take being retried now finishes.")};
    case TakeRetryStage::Retrying:
        return {QStringLiteral("Retrying this take"), QStringLiteral("Sending your recording…")};
    case TakeRetryStage::None:
        break;
    }
    if (stillFailed) {
        if (!offline)
            return {QStringLiteral("Still couldn’t finish this take."), QStringLiteral("Try again in a moment.")};
        return {QStringLiteral("Still couldn’t finish. You’re offline."),
                QStringLiteral("Retry when you’re back online.")};
    }
    QString saved = !take.formattedText.trimmed().isEmpty() ? take.formattedText : take.rawText;
    if (!saved.trimmed().isEmpty()) {
        saved.replace(QLatin1Char('\n'), QLatin1Char(' '));
        saved.replace(QLatin1Char('\r'), QLatin1Char(' '));
        saved = saved.trimmed();
    } else {
        saved.clear();
    }
    const bool hasSaved = !saved.isEmpty();
    const QString title = (take.canRetry || hasSaved) ? QStringLiteral("We couldn’t finish this take.")
                                                      : QStringLiteral("Nothing was recorded in this take.");
    QString line;
    if (hasSaved)
        line = saved;
    else if (take.isPartialRecording || take.hasIncompleteAudio)
        line = take.audioDescription;
    else if (take.canRetry)
        line = QStringLiteral("Your recording is safe on this PC. Retry to get the words.");
    else
        line = QStringLiteral("There’s nothing to try again with.");
    return {title, line};
}

QString TakeRetryCopy::chip(TakeRetryStage stage) {
    switch (stage) {
    case TakeRetryStage::None:
        return {};
    case TakeRetryStage::Waiting:
        return QStringLiteral("Waiting");
    default:
        return QStringLiteral("Retrying");
    }
}

QString TakeRetryCopy::retryAllProgress(int completed, int total) {
    return QStringLiteral("Retrying %1 of %2").arg(qMin(completed + 1, total)).arg(total);
}

QString TakeRetryCopy::retryAllTooltip(int count) {
    if (count != 1)
        return QStringLiteral("%1 takes to retry").arg(count);
    return QStringLiteral("1 take to retry");
}

QString TakeRetryCopy::retryAllSummary(int sent, int still) {
    if (still != 0) {
        const QString sentText = sent == 1 ? QStringLiteral("1 take is") : QStringLiteral("%1 takes are").arg(sent);
        return sentText + QStringLiteral(" back in Recent. %1 still couldn’t finish.").arg(still);
    }
    if (sent != 1)
        return QStringLiteral("All %1 are back in Recent.").arg(sent);
    return QStringLiteral("It’s back in Recent.");
}

QString TakeRetryCopy::offlineBadge() {
    return QStringLiteral("Offline");
}

QString TakeRetryCopy::offlineBadgeTooltip() {
    return RecordCopy::offlineHint();
}

QString RecordRetrySummary::title(int count) {
    return RecordCopy::plural(count, QStringLiteral("take to retry"), QStringLiteral("takes to retry"));
}

QString RecordRetrySummary::line(bool offline) {
    return offline ? QStringLiteral("Retry when you’re back online.") : QStringLiteral("Kivi kept what you said.");
}

QString RecordRetrySummary::moreTitle(int count) {
    return RecordCopy::number(count) + QStringLiteral(" more in History");
}

QString RecordRetrySummary::toggleTitle(bool open, int count) {
    if (!open)
        return count == 1 ? QStringLiteral("View") : QStringLiteral("View all");
    return QStringLiteral("Hide");
}

QString RecordRecentRow::captureId() const {
    if (kind == RecordRecentKind::Finished)
        return canonicalUuid(take.localCaptureId);
    if (kind == RecordRecentKind::Unfinished)
        return canonicalUuid(failed.captureId);
    return {};
}

bool RecordRecent::isUnfinishedStatus(const QString &status) {
    return status == QLatin1String("rawOnly") || status == QLatin1String("recovered")
           || status == QLatin1String("audioPending");
}

bool RecordRecent::isAhead(const QDateTime &utc, const QDateTime &nowUtc) {
    return utcOf(utc) > utcOf(nowUtc).addSecs(ClockSlackMinutes * 60);
}

bool RecordRecent::newer(const QDateTime &a, const QDateTime &b, const QDateTime &nowUtc) {
    const bool aAhead = isAhead(a, nowUtc);
    const bool bAhead = isAhead(b, nowUtc);
    if (aAhead == bAhead)
        return utcOf(a) > utcOf(b);
    return !aAhead;
}

QHash<QString, QDateTime> RecordRecent::pinsOf(const QVector<RecordRecoveredActivity> &activity) {
    QHash<QString, QDateTime> pins;
    for (const RecordRecoveredActivity &item : activity) {
        if (!item.takeId.isEmpty())
            pins.insert(item.takeId, utcOf(item.retriedAt));
        if (!item.captureId.isEmpty())
            pins.insert(canonicalUuid(item.captureId), utcOf(item.retriedAt));
    }
    return pins;
}

RecordRecentLayout RecordRecent::layout(const QVector<RecordHistoryTake> &recent,
                                        const QVector<RecordFailedTake> &failed,
                                        const QHash<QString, QDateTime> &pins,
                                        int limit,
                                        const QDateTime &nowUtc,
                                        const QDateTime &retryableSince,
                                        const QVector<RecordConversation> &conversations) {
    const QDateTime now = utcOf(nowUtc);
    QSet<QString> failedTakeIds;
    QSet<QString> failedCaptures;
    for (const RecordFailedTake &f : failed) {
        if (!f.takeId.isEmpty())
            failedTakeIds.insert(f.takeId);
        const QString capture = canonicalUuid(f.captureId);
        if (!capture.isEmpty())
            failedCaptures.insert(capture);
    }

    auto pinOf = [&](const RecordHistoryTake &take) -> std::optional<QDateTime> {
        if (!take.clientTakeId.isEmpty() && pins.contains(take.clientTakeId))
            return utcOf(pins.value(take.clientTakeId));
        const QString capture = canonicalUuid(take.localCaptureId);
        if (!capture.isEmpty() && pins.contains(capture))
            return utcOf(pins.value(capture));
        return std::nullopt;
    };

    QVector<RecordRecentRow> entries;
    for (const RecordHistoryTake &take : recent) {
        if (isUnfinishedStatus(take.status))
            continue;
        if (!take.clientTakeId.isEmpty() && failedTakeIds.contains(take.clientTakeId))
            continue;
        const QString capture = canonicalUuid(take.localCaptureId);
        if (!capture.isEmpty() && failedCaptures.contains(capture))
            continue;
        RecordRecentRow row;
        row.kind = RecordRecentKind::Finished;
        row.take = take;
        row.id = QStringLiteral("take:")
                 + (!take.clientTakeId.isEmpty()
                        ? take.clientTakeId
                        : (!capture.isEmpty()
                               ? capture
                               : QString::number((take.timestampUtc.toMSecsSinceEpoch() + 62135596800000LL) * 10000LL)));
        const std::optional<QDateTime> pin = pinOf(take);
        row.whenUtc = pin.has_value() ? *pin : utcOf(take.timestampUtc);
        entries.append(row);
    }

    auto sortByTime = [&](QVector<RecordRecentRow> source) {
        // Newer first. Windows List.Sort returns -1 when Newer(a, b) (RecordRecentEntry.cs).
        std::stable_sort(source.begin(), source.end(), [&](const RecordRecentRow &a, const RecordRecentRow &b) {
            return newer(a.whenUtc, b.whenUtc, now);
        });
        return source;
    };

    QVector<RecordFailedTake> retryAll;
    QVector<RecordRecentRow> toRetry;
    for (const RecordFailedTake &f : failed) {
        if (!f.canRetry)
            continue;
        retryAll.append(f);
        if (retryableSince.isValid() && utcOf(f.createdAt) < utcOf(retryableSince))
            continue;
        RecordRecentRow row;
        row.kind = RecordRecentKind::Unfinished;
        row.failed = f;
        row.id = QStringLiteral("failed:") + f.effectiveKey();
        row.whenUtc = utcOf(f.createdAt);
        row.isToRetry = true;
        toRetry.append(row);
    }
    toRetry = sortByTime(toRetry);

    for (const RecordConversation &conversation : conversations) {
        RecordRecentRow row;
        row.kind = RecordRecentKind::Conversation;
        row.conversation = conversation;
        row.id = QStringLiteral("conversation:") + conversation.conversationId;
        row.whenUtc = utcOf(conversation.createdAt);
        entries.append(row);
    }
    for (const RecordFailedTake &f : failed) {
        if (f.canRetry)
            continue;
        RecordRecentRow row;
        row.kind = RecordRecentKind::Unfinished;
        row.failed = f;
        row.id = QStringLiteral("failed:") + f.effectiveKey();
        row.whenUtc = utcOf(f.createdAt);
        entries.append(row);
    }
    entries = sortByTime(entries);
    RecordRecentLayout result;
    result.toRetry = toRetry;
    result.retryAll = retryAll;
    if (limit > 0)
        result.rows = entries.mid(0, limit);
    return result;
}

QVector<RecordHistoryTake> RecordRecent::withoutOpenings(const QVector<RecordHistoryTake> &takes,
                                                        const QSet<QString> &openings) {
    QVector<RecordHistoryTake> result;
    result.reserve(takes.size());
    QSet<QString> canonicalOpenings;
    for (const QString &opening : openings)
        canonicalOpenings.insert(canonicalUuid(opening));
    for (const RecordHistoryTake &take : takes) {
        const QString capture = canonicalUuid(take.localCaptureId);
        if (!capture.isEmpty() && canonicalOpenings.contains(capture))
            continue;
        result.append(take);
    }
    return result;
}

int RecordRecent::retryAllCount(const QVector<RecordFailedTake> &failed,
                                const QHash<QString, TakeRetryStage> &stages) {
    int count = 0;
    for (const RecordFailedTake &f : failed) {
        if (f.canRetry && stages.value(f.effectiveKey(), TakeRetryStage::None) == TakeRetryStage::None)
            ++count;
    }
    return count;
}

namespace {

QVariantMap finishedRowView(const RecordRecentRow &row, const QDateTime &nowLocal) {
    const RecordHistoryTake &take = row.take;
    const QDateTime local = utcOf(take.timestampUtc).toLocalTime();
    const QString copyText = RecordCopy::copyText(take);
    const bool emptyText = copyText.isEmpty();
    const QString appLabel = RecordCopy::appLabel(take.exePath, take.appName);
    const QString preview = emptyText ? QStringLiteral("No words in this take.") : RecordCopy::preview(take.displayText());
    const QString timeText = RecordCopy::rowTime(local, nowLocal);
    const QString timeTip = RecordCopy::rowTimeTip(local, nowLocal);
    const bool retried = take.status == QLatin1String("retried");
    const QString badge = (take.captureMode == QLatin1String("edit") || take.captureMode == QLatin1String("dictateEdit"))
                              ? QStringLiteral("edit")
                              : QString();
    const QString label = joinedParts({appLabel, timeText, retried ? QStringLiteral("retried") : QString(),
                                       RecordCopy::preview(take.displayText())});
    return QVariantMap{
        {QStringLiteral("id"), row.id},
        {QStringLiteral("kind"), QStringLiteral("finished")},
        {QStringLiteral("rowObjectName"), QStringLiteral("Record.Row.") + row.id},
        {QStringLiteral("label"), label},
        {QStringLiteral("appLabel"), appLabel},
        {QStringLiteral("iconLetter"), RecordCopy::firstTextElementUpper(appLabel)},
        {QStringLiteral("iconTooltip"), appLabel.isEmpty() ? QStringLiteral("Unknown app") : appLabel},
        {QStringLiteral("appIcon"), QString()},
        {QStringLiteral("badge"), badge},
        {QStringLiteral("preview"), preview},
        {QStringLiteral("askText"), QString()},
        {QStringLiteral("muted"), emptyText},
        {QStringLiteral("emptyText"), emptyText},
        {QStringLiteral("timeText"), timeText},
        {QStringLiteral("timeTip"), timeTip},
        {QStringLiteral("retried"), retried},
        {QStringLiteral("retriedTooltip"),
         QStringLiteral("Kivi couldn’t finish this take at first. It was retried and is done now.")},
        {QStringLiteral("copyable"), !copyText.isEmpty()},
        {QStringLiteral("copyText"), copyText},
        {QStringLiteral("copyObjectName"), QStringLiteral("Record.Copy.") + row.id},
        {QStringLiteral("copyLabel"), QStringLiteral("Copy")},
        {QStringLiteral("copyAccessibleName"), QStringLiteral("Copy take")},
        {QStringLiteral("menuCopyLabel"), QStringLiteral("Copy")},
        {QStringLiteral("menuOpenLabel"), QStringLiteral("Open in History")},
        {QStringLiteral("captureId"), canonicalUuid(take.localCaptureId)},
        {QStringLiteral("isToRetry"), false},
    };
}

QVariantMap conversationRowView(const RecordRecentRow &row, const QDateTime &nowLocal) {
    const RecordConversation &conversation = row.conversation;
    const QDateTime local = utcOf(conversation.createdAt).toLocalTime();
    const QString appLabel = conversationAppLabel(conversation);
    const bool muted = conversation.conversationCopyText.isNull();
    const QString rowText = conversationRowText(conversation);
    const QString preview = RecordCopy::preview(rowText);
    const QString ask = RecordCopy::preview(conversationAsk(conversation));
    const QString copyText = RecordCopy::copyText(conversation);
    const QString timeText = RecordCopy::rowTime(local, nowLocal);
    const QString timeTip = RecordCopy::rowTimeTip(local, nowLocal);
    const QString label = joinedParts({appLabel, timeText, preview});
    return QVariantMap{
        {QStringLiteral("id"), row.id},
        {QStringLiteral("kind"), QStringLiteral("conversation")},
        {QStringLiteral("rowObjectName"), QStringLiteral("Record.Row.") + row.id},
        {QStringLiteral("label"), label},
        {QStringLiteral("appLabel"), appLabel},
        {QStringLiteral("iconLetter"), RecordCopy::firstTextElementUpper(appLabel)},
        {QStringLiteral("iconTooltip"), appLabel},
        {QStringLiteral("appIcon"), QString()},
        {QStringLiteral("badge"), badgeForConversation(conversation)},
        {QStringLiteral("preview"), preview},
        {QStringLiteral("askText"), ask},
        {QStringLiteral("muted"), muted},
        {QStringLiteral("emptyText"), false},
        {QStringLiteral("timeText"), timeText},
        {QStringLiteral("timeTip"), timeTip},
        {QStringLiteral("retried"), false},
        {QStringLiteral("retriedTooltip"), QString()},
        {QStringLiteral("copyable"), !copyText.isNull()},
        {QStringLiteral("copyText"), copyText},
        {QStringLiteral("copyObjectName"), QStringLiteral("Record.Copy.") + row.id},
        {QStringLiteral("copyLabel"), QStringLiteral("Copy")},
        {QStringLiteral("copyAccessibleName"), QStringLiteral("Copy take")},
        {QStringLiteral("menuCopyLabel"), QStringLiteral("Copy")},
        {QStringLiteral("menuOpenLabel"), QStringLiteral("Open in History")},
        {QStringLiteral("captureId"), QString()},
        {QStringLiteral("isToRetry"), false},
    };
}

QVariantMap unfinishedRowView(const RecordRecentRow &row, const QDateTime &nowLocal, bool offline,
                              const QHash<QString, TakeRetryStage> &stages,
                              const QSet<QString> &stillFailed) {
    const RecordFailedTake &take = row.failed;
    const QString key = take.effectiveKey();
    const TakeRetryStage stage = stages.value(key, TakeRetryStage::None);
    const bool busy = stage != TakeRetryStage::None;
    const QString timeText = RecordCopy::rowTime(utcOf(take.createdAt).toLocalTime(), nowLocal);
    const TakeRetryCopy::RowText text = TakeRetryCopy::recordRow(take, stage, stillFailed.contains(key), offline);
    const QString appLabel = RecordCopy::appLabel(take.exePath, take.appName);
    const QString copyText = RecordCopy::savedText(take);
    const QString label = text.title + QStringLiteral(" ") + text.line + QStringLiteral(", ") + timeText;
    return QVariantMap{
        {QStringLiteral("id"), row.id},
        {QStringLiteral("kind"), QStringLiteral("unfinished")},
        {QStringLiteral("takeKey"), key},
        {QStringLiteral("rowObjectName"), QStringLiteral("Record.Row.") + row.id},
        {QStringLiteral("label"), label},
        {QStringLiteral("appLabel"), appLabel},
        {QStringLiteral("iconLetter"), RecordCopy::firstTextElementUpper(appLabel)},
        {QStringLiteral("iconTooltip"), appLabel.isEmpty() ? QStringLiteral("Unknown app") : appLabel},
        {QStringLiteral("appIcon"), QString()},
        {QStringLiteral("badge"), QStringLiteral("failed")},
        {QStringLiteral("preview"), QString()},
        {QStringLiteral("askText"), QString()},
        {QStringLiteral("muted"), false},
        {QStringLiteral("emptyText"), false},
        {QStringLiteral("title"), text.title},
        {QStringLiteral("line"), RecordCopy::preview(text.line)},
        {QStringLiteral("timeText"), timeText},
        {QStringLiteral("timeTip"), QString()},
        {QStringLiteral("retried"), false},
        {QStringLiteral("retriedTooltip"), QString()},
        {QStringLiteral("copyable"), !copyText.isEmpty()},
        {QStringLiteral("copyText"), copyText},
        {QStringLiteral("copyObjectName"), QString()},
        {QStringLiteral("copyLabel"), QString()},
        {QStringLiteral("copyAccessibleName"), QString()},
        {QStringLiteral("menuCopyLabel"), QStringLiteral("Copy what was saved")},
        {QStringLiteral("menuOpenLabel"), QStringLiteral("Open in History")},
        {QStringLiteral("busy"), busy},
        {QStringLiteral("busyText"), busy ? (TakeRetryCopy::chip(stage).isEmpty() ? QStringLiteral("Retrying")
                                                                                 : TakeRetryCopy::chip(stage))
                                          : QString()},
        {QStringLiteral("canRetry"), take.canRetry},
        {QStringLiteral("retryObjectName"), QStringLiteral("Record.Retry.") + row.id},
        {QStringLiteral("clearObjectName"), QStringLiteral("Record.Clear.") + row.id},
        {QStringLiteral("retryTip"), QStringLiteral("Retry this take")},
        {QStringLiteral("retryAccessibleName"), QStringLiteral("Retry this take")},
        {QStringLiteral("clearTip"), QStringLiteral("Clear")},
        {QStringLiteral("clearAccessibleName"), QStringLiteral("Clear this take")},
        {QStringLiteral("captureId"), canonicalUuid(take.captureId)},
        {QStringLiteral("isToRetry"), row.isToRetry},
    };
}

} // namespace

QVariantList RecordRecent::rowViews(const QVector<RecordRecentRow> &rows,
                                    const QDateTime &nowLocal,
                                    bool offline,
                                    const QHash<QString, TakeRetryStage> &stages,
                                    const QSet<QString> &stillFailed) {
    const QDateTime now = nowLocal.toLocalTime();
    QVariantList result;
    result.reserve(rows.size());
    for (const RecordRecentRow &row : rows) {
        if (row.kind == RecordRecentKind::Finished)
            result.append(finishedRowView(row, now));
        else if (row.kind == RecordRecentKind::Conversation)
            result.append(conversationRowView(row, now));
        else
            result.append(unfinishedRowView(row, now, offline, stages, stillFailed));
    }
    return result;
}

QVariantMap RecordRecent::view(const RecordRecentLayout &layout,
                               const QDateTime &nowLocal,
                               bool offline,
                               const QHash<QString, TakeRetryStage> &stages,
                               const QSet<QString> &stillFailed,
                               int retryAllCountValue) {
    // RecordPage.xaml.cs:1233 counts every CanRetry take that is not already retrying.
    const int count = retryAllCountValue < 0 ? retryAllCount(layout.retryAll, stages) : retryAllCountValue;
    // RecordPage.xaml.cs:1125 caps expanded retry rows. :1161 is ToRetry.Count minus shown.
    const qsizetype shown = qMin(layout.toRetry.size(), qsizetype{RetryRowsShown});
    return QVariantMap{
        {QStringLiteral("rows"), rowViews(layout.rows, nowLocal, offline, stages, stillFailed)},
        {QStringLiteral("retryRows"),
         rowViews(layout.toRetry.mid(0, shown), nowLocal, offline, stages, stillFailed)},
        {QStringLiteral("summaryCount"), layout.toRetry.size()},
        {QStringLiteral("retryOverflow"), static_cast<int>(layout.toRetry.size() - shown)},
        {QStringLiteral("retryAllCount"), count},
    };
}

RecordRecent::KeyDecision RecordRecent::handleKey(int key,
                                                  Qt::KeyboardModifiers modifiers,
                                                  const QStringList &shownIds,
                                                  const QString &selectedId,
                                                  bool selectedHasCopyText) {
    // RecordPage.xaml.cs HandleKey (Down/Up/Return/Space/Escape/Tab/Ctrl+C).
    KeyDecision decision;
    decision.selectedId = selectedId;
    const int index = selectedId.isEmpty() ? -1 : shownIds.indexOf(selectedId);
    const bool control = modifiers.testFlag(Qt::ControlModifier);
    switch (key) {
    case Qt::Key_Down:
        if (shownIds.isEmpty() || control)
            return decision;
        decision.selectedId = shownIds.at(qMin(shownIds.size() - 1, index + 1));
        decision.selectionChanged = true;
        decision.handled = true;
        return decision;
    case Qt::Key_Up:
        if (shownIds.isEmpty() || control)
            return decision;
        decision.selectedId = shownIds.at(qMax(0, (index >= 0 ? index : 0) - 1));
        decision.selectionChanged = true;
        decision.handled = true;
        return decision;
    case Qt::Key_Return:
        if (modifiers != Qt::NoModifier)
            return decision;
        if (index >= 0 && selectedHasCopyText) {
            decision.copy = true;
            decision.handled = true;
        }
        return decision;
    case Qt::Key_Space:
        if (modifiers != Qt::NoModifier)
            return decision;
        if (index >= 0) {
            decision.open = true;
            decision.handled = true;
        }
        return decision;
    case Qt::Key_Escape:
        if (selectedId.isEmpty())
            return decision;
        decision.selectedId.clear();
        decision.selectionChanged = true;
        decision.handled = true;
        return decision;
    case Qt::Key_Tab:
        if (!selectedId.isEmpty()) {
            decision.selectedId.clear();
            decision.selectionChanged = true;
        }
        return decision;
    case Qt::Key_C:
        if (modifiers == Qt::ControlModifier && index >= 0 && selectedHasCopyText) {
            decision.copy = true;
            decision.handled = true;
        }
        return decision;
    default:
        return decision;
    }
}

} // namespace Kivi
