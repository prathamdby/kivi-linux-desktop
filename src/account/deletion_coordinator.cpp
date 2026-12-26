#include "account/deletion_coordinator.h"

#include "store/clipboard.h"
#include "store/history.h"
#include "store/retainedaudio.h"
#include "store/text_ring.h"

#include <QHash>
#include <QSet>

namespace kivi::account {

DeletionCoordinator::DeletionCoordinator(DeletionLedger &ledger, HistoryStore &history,
                                         Kivi::RetainedAudioStore &recordings, Kivi::ClipboardHistory &clipboard,
                                         store::TextRing &textRing, TakePort &take)
    : m_ledger(ledger), m_history(history), m_recordings(recordings), m_clipboard(clipboard),
      m_textRing(textRing), m_take(take) {}

void DeletionCoordinator::setWarning(const Message &warning) {
    m_warning = warning;
    emit warningChanged();
}

void DeletionCoordinator::applyPrivacyReply(const AccountScope &scope, const QJsonObject &privacy) {
    const QJsonObject receipt = privacy.value(QStringLiteral("latestCompletedDeletion")).toObject();
    const QString id = receipt.value(QStringLiteral("id")).toString();
    if (id.isEmpty())
        return;
    // Anything that doesn't check out keeps the data.
    if (scope.userId.isEmpty()) {
        setWarning({QT_TRANSLATE_NOOP("Kivi", "A deletion receipt arrived without a signed-in account, so local data was kept.")});
        return;
    }
    const QString user = receipt.value(QStringLiteral("userId")).toString();
    if (!user.isEmpty() && user != scope.userId) {
        setWarning({QT_TRANSLATE_NOOP("Kivi", "A deletion receipt didn't match this account, so local data was kept.")});
        return;
    }
    QDateTime completed;
    if (!DeletionLedger::parseUtcStrict(receipt.value(QStringLiteral("completedAt")).toString(), &completed)) {
        setWarning({QT_TRANSLATE_NOOP("Kivi", "A deletion receipt had an invalid timestamp, so local data was kept.")});
        return;
    }
    DeletionPurge owed;
    if (!m_ledger.applyCompleted(scope.userId, id, completed, receipt.value(QStringLiteral("orgId")).toString(),
                                 receipt.value(QStringLiteral("workspaceId")).toString(), &owed)) {
        setWarning({QT_TRANSLATE_NOOP("Kivi", "Kivi couldn't verify the completed deletion on this PC, so history was kept.")});
        return;
    }
    if (!owed.id.isEmpty())
        purge(owed);
}

bool DeletionCoordinator::purge(const DeletionPurge &deletion) {
    if (deletion.owner.isEmpty() || deletion.id.isEmpty() || !deletion.beforeUtc.isValid())
        return false;
    bool ok = m_ledger.markWipeOwed(deletion.owner, deletion.id);
    ok = m_history.purgeOwnerBefore(deletion.owner, deletion.beforeUtc, deletion.orgId, deletion.workspaceId,
                                    deletion.accountWide)
         && ok;
    ok = m_recordings.purgeBefore(deletion.owner, deletion.beforeUtc,
                                  deletion.accountWide ? QString() : deletion.orgId,
                                  deletion.accountWide ? QString() : deletion.workspaceId)
             >= 0
         && ok;
    if (deletion.accountWide)
        ok = m_clipboard.purgeOwnerBefore(deletion.owner, deletion.beforeUtc) && ok;
    ok = m_textRing.purge(deletion) && ok;
    if (m_scope && m_scope->userId == deletion.owner) {
        if (deletion.accountWide)
            emit accountWidePurged();
        m_take.accountDataDeleted(deletion);
    }
    ok = ok && m_ledger.finishPurge(deletion.owner, deletion.id)
         && m_ledger.clearWipeOwed(deletion.owner, deletion.id);
    if (!ok)
        setWarning({QT_TRANSLATE_NOOP("Kivi", "Your dictation data was deleted, but Kivi couldn't remove all of it from this PC. Kivi will retry at the next start or sign-in.")});
    else if (m_ledger.owedPurges().isEmpty())
        setWarning({});
    emit historyChanged();
    return ok;
}

bool DeletionCoordinator::retryOwed() {
    bool all = true;
    const QList<DeletionPurge> owed = m_ledger.owedPurges();
    for (const DeletionPurge &deletion : owed)
        all = purge(deletion) && all;
    return all;
}

void DeletionCoordinator::reconcile() {
    QHash<QString, QSet<QString>> known;
    bool changed = false;
    const QVariantList recordings = m_recordings.list();
    for (const QVariant &value : recordings) {
        const QJsonObject kept = QJsonObject::fromVariantMap(value.toMap());
        const auto text = [&kept](const char *key) { return kept.value(QLatin1String(key)).toString(); };
        TakeRecord record;
        record.id = text("takeId");
        record.ownerId = text("ownerId");
        const QString status = text("status").toLower();
        if (record.ownerId.isEmpty() || record.id.isEmpty())
            continue;
        if (!known.contains(record.ownerId)) {
            QSet<QString> &ids = known[record.ownerId];
            for (const QVariant &row : m_history.listForOwner(record.ownerId, 500))
                ids.insert(row.toMap().value(QStringLiteral("id")).toString());
        }
        if (known[record.ownerId].contains(record.id) || status == QLatin1String("resolved"))
            continue;
        record.createdAt = QDateTime::fromString(text("createdAt"), Qt::ISODateWithMs);
        if (!record.createdAt.isValid())
            record.createdAt = QDateTime::fromString(text("createdAt"), Qt::ISODate);
        record.mode = kept.value(QStringLiteral("mode")).toString(QStringLiteral("dictate"));
        record.status = status == QLatin1String("rawonly") || status == QLatin1String("suspect")
                            ? QStringLiteral("rawOnly")
                            : QStringLiteral("failed");
        record.rawText = text("rawText");
        record.appName = text("appName");
        record.appClass = text("appClass");
        record.languageHint = text("languageHint");
        record.stylePreset = text("stylePreset");
        record.durationMs = static_cast<qint64>(kept.value(QStringLiteral("durationMs")).toDouble());
        record.error = text("error");
        // A recording that says no workspace belongs to the one in use.
        record.orgId = text("orgId");
        record.workspaceId = text("workspaceId");
        if (m_scope && record.orgId.isEmpty())
            record.orgId = m_scope->orgId;
        if (m_scope && record.workspaceId.isEmpty())
            record.workspaceId = m_scope->workspaceId;
        if (m_history.add(record)) {
            known[record.ownerId].insert(record.id);
            changed = true;
        }
    }
    if (changed)
        emit historyChanged();
}

void DeletionCoordinator::removeAccountData(const std::function<void(std::function<void(bool)>)> &signOut) {
    const QString departing = m_scope ? m_scope->userId : QString();
    // While the clipboard history still belongs to the departing account.
    m_clipboard.clear();
    if (!departing.isEmpty()) {
        DeletionPurge everything;
        everything.owner = departing;
        everything.accountWide = true;
        everything.beforeUtc = QDateTime::currentDateTimeUtc().addSecs(1);
        // Gone from memory at once; a file that cannot be read now keeps it, shown to no other account.
        m_textRing.purge(everything);
    }
    const bool recordingsGone = departing.isEmpty() || m_recordings.clearOwner(departing);
    signOut([this, recordingsGone](bool secretsGone) {
        // Someone who has signed in since has nothing to be told about this.
        if (m_scope)
            return;
        // Before the warnings below, which a finished purge would otherwise clear.
        retryOwed();
        if (!secretsGone)
            setWarning({QT_TRANSLATE_NOOP("Kivi", "Kivi couldn't verify that your sign-in was fully removed from this PC. Sign in and out again, or check your keyring.")});
        else if (!recordingsGone)
            setWarning({QT_TRANSLATE_NOOP("Kivi", "Your failed recordings couldn't all be removed from this PC. Kivi will retry at the next start.")});
    });
}

} // namespace kivi::account
