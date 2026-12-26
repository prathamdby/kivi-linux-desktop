// Completed-deletion receipts, owed retries, and what a sign-out removes.

#include <QtTest>

#include "store/clipboard.h"
#include "store/deletion.h"
#include "store/history.h"
#include "store/retainedaudio.h"
#include "take/wire.h"

#include "support/fake_account.h"

#include <QFile>

using namespace support;

namespace {

const QString kOrg = QStringLiteral("11111111-1111-1111-1111-111111111111");
const QString kWorkspace = QStringLiteral("22222222-2222-2222-2222-222222222222");
const QString kElsewhere = QStringLiteral("33333333-3333-3333-3333-333333333333");
const QString kUser = QStringLiteral("user-1");

const char kReceiptMismatch[] = "A deletion receipt didn't match this account, so local data was kept.";
const char kReceiptTimestamp[] = "A deletion receipt had an invalid timestamp, so local data was kept.";
const char kReceiptUnverified[] = "Kivi couldn't verify the completed deletion on this PC, so history was kept.";
const char kPurgeIncomplete[] =
    "Your dictation data was deleted, but Kivi couldn't remove all of it from this PC. Kivi will retry at the next start or sign-in.";
const char kRecordingsStay[] =
    "Your failed recordings couldn't all be removed from this PC. Kivi will retry at the next start.";

bool listed(HistoryStore &history, const QString &owner, const QString &id) {
    for (const QVariant &row : history.listForOwner(owner)) {
        if (row.toMap().value(QStringLiteral("id")).toString() == id)
            return true;
    }
    return false;
}

bool addTake(HistoryStore &history, Kivi::RetainedAudioStore &audio, const QString &id, const QString &owner,
             const QString &org, const QString &workspace, const QDateTime &created, const QString &text) {
    TakeRecord record;
    record.id = id;
    record.ownerId = owner;
    record.orgId = org;
    record.workspaceId = workspace;
    record.createdAt = created;
    record.status = QStringLiteral("failed");
    record.formattedText = text;
    if (!history.add(record))
        return false;
    return audio.save(id, owner, QByteArray(kivi::take::kFrameBytes, 'a'), kivi::take::kSampleRate, 1,
                      {{QStringLiteral("createdAt"), created.toUTC().toString(Qt::ISODateWithMs)},
                       {QStringLiteral("status"), QStringLiteral("failed")},
                       {QStringLiteral("orgId"), org},
                       {QStringLiteral("workspaceId"), workspace},
                       {QStringLiteral("rawText"), text}});
}

QByteArray receipt(const QString &id, const QString &user, const QString &completedAt, const QString &org = {},
                   const QString &workspace = {}) {
    QJsonObject deletion{{QStringLiteral("id"), id},
                         {QStringLiteral("user_id"), user},
                         {QStringLiteral("completed_at"), completedAt},
                         {QStringLiteral("status"), QStringLiteral("completed")}};
    if (!org.isEmpty())
        deletion.insert(QStringLiteral("org_id"), org);
    if (!workspace.isEmpty())
        deletion.insert(QStringLiteral("workspace_id"), workspace);
    return compactJson({{QStringLiteral("latest_completed_deletion"), deletion}});
}

class RecordingDirectory {
public:
    explicit RecordingDirectory(const QString &path)
        : m_path(path), m_permissions(QFile::permissions(path)) {
        QFile::setPermissions(m_path, QFileDevice::ReadOwner | QFileDevice::ExeOwner);
    }
    ~RecordingDirectory() { restore(); }
    void restore() { QFile::setPermissions(m_path, m_permissions); }

private:
    QString m_path;
    QFile::Permissions m_permissions;
};

struct PrivacyHold {
    QByteArray body = "{}";
    explicit PrivacyHold(AccountRig &rig) {
        rig.sarvam.respond = [this](const FakeSarvam::Request &request) {
            if (request.path == "/v1/privacy-settings")
                return FakeSarvam::Response{200, body};
            return fakeKivi(request);
        };
    }
};

bool owed(const AccountRig &rig, const QString &id) {
    DeletionLedger ledger(rig.ledgerFile(), rig.wipeOwedFile());
    for (const DeletionPurge &purge : ledger.owedPurges()) {
        if (purge.id == id)
            return true;
    }
    return false;
}

} // namespace

class AccountDeletionTests : public QObject {
    Q_OBJECT

private slots:
    void workspaceDeletionStaysDeletedAfterRestart() {
        AccountRig rig;
        QVERIFY(rig.seedSession(kOrg, kWorkspace));
        const QString takeId = QStringLiteral("workspace-secret");
        const QDateTime created = QDateTime::currentDateTimeUtc();
        {
            HistoryStore history(rig.dataDir() + QStringLiteral("/history.sqlite"));
            Kivi::RetainedAudioStore audio(rig.dataDir() + QStringLiteral("/retained-audio"));
            QVERIFY(addTake(history, audio, takeId, kUser, kOrg, kWorkspace, created,
                            QStringLiteral("Workspace secret")));
        }
        PrivacyHold privacy(rig);
        QVERIFY(rig.start());
        QTRY_VERIFY(rig.topic(QStringLiteral("privacy")).value(QStringLiteral("loaded")).toBool());
        QCOMPARE(rig.history->countForOwner(kUser), 1);
        rig.clipboard->recordText(QStringLiteral("kept clip"));
        QCOMPARE(rig.clipboard->count(), 1);

        privacy.body = receipt(QStringLiteral("receipt-2"), kUser,
                               QDateTime::currentDateTimeUtc().addSecs(120).toString(Qt::ISODateWithMs), kOrg,
                               kWorkspace);
        const auto answer = rig.call(QStringLiteral("privacy_get"));
        QTRY_COMPARE(answer->count, 1);
        QVERIFY(answer->ok);
        QVERIFY(rig.history->listForOwner(kUser).isEmpty());
        QVERIFY(!rig.recordings->contains(takeId));
        QCOMPARE(rig.clipboard->count(), 1);
        QCOMPARE(rig.take.purges.size(), 1);
        QVERIFY(!rig.take.purges.first().accountWide);
        QCOMPARE(rig.take.purges.first().orgId, kOrg);
        QCOMPARE(rig.take.purges.first().workspaceId, kWorkspace);

        rig.restart();
        QVERIFY2(rig.history->listForOwner(kUser).isEmpty(),
                 "a restart rebuilt the deleted take from its retained recording");
        QVERIFY(!rig.recordings->contains(takeId));
        QCOMPARE(rig.clipboard->count(), 1);
    }

    void workspaceDeletionKeepsOtherTakes() {
        AccountRig rig;
        QVERIFY(rig.seedSession(kOrg, kWorkspace));
        const QDateTime cutoff = QDateTime::currentDateTimeUtc().addSecs(-3600);
        struct Take {
            QString id, owner, org, workspace;
            int secondsFromCutoff;
            bool covered;
        };
        const QList<Take> takes{{QStringLiteral("covered"), kUser, kOrg, kWorkspace, -60, true},
                                {QStringLiteral("after-cutoff"), kUser, kOrg, kWorkspace, 60, false},
                                {QStringLiteral("other-workspace"), kUser, kOrg, kElsewhere, -60, false},
                                {QStringLiteral("other-org"), kUser, kElsewhere, kWorkspace, -60, false},
                                {QStringLiteral("other-user"), QStringLiteral("user-2"), kOrg, kWorkspace, -60, false}};
        {
            HistoryStore history(rig.dataDir() + QStringLiteral("/history.sqlite"));
            Kivi::RetainedAudioStore audio(rig.dataDir() + QStringLiteral("/retained-audio"));
            for (const Take &take : takes) {
                QVERIFY(addTake(history, audio, take.id, take.owner, take.org, take.workspace,
                                cutoff.addSecs(take.secondsFromCutoff), take.id));
            }
        }
        PrivacyHold privacy(rig);
        QVERIFY(rig.start());
        QTRY_VERIFY(rig.topic(QStringLiteral("privacy")).value(QStringLiteral("loaded")).toBool());
        rig.clipboard->recordText(QStringLiteral("other clip"));

        privacy.body = receipt(QStringLiteral("receipt-3"), kUser, cutoff.toUTC().toString(Qt::ISODateWithMs), kOrg,
                               kWorkspace);
        const auto answer = rig.call(QStringLiteral("privacy_get"));
        QTRY_COMPARE(answer->count, 1);
        QVERIFY(answer->ok);
        QCOMPARE(rig.take.purges.size(), 1);
        QCOMPARE(rig.take.purges.first().id, QStringLiteral("receipt-3"));
        QVERIFY(!rig.take.purges.first().accountWide);
        QCOMPARE(rig.take.purges.first().beforeUtc.toUTC().toString(Qt::ISODateWithMs),
                 cutoff.toUTC().toString(Qt::ISODateWithMs));
        rig.restart();

        for (const Take &take : takes) {
            QVERIFY2(listed(*rig.history, take.owner, take.id) != take.covered, qPrintable("history: " + take.id));
            QVERIFY2(rig.recordings->contains(take.id) != take.covered, qPrintable("recording: " + take.id));
        }
        QCOMPARE(rig.clipboard->count(), 1);
    }

    void accountWideDeletionPurgesClipboardAndResetsLoadedData() {
        AccountRig rig;
        QVERIFY(rig.seedSession());
        PrivacyHold privacy(rig);
        QVERIFY(rig.start());
        QTRY_VERIFY(rig.topic(QStringLiteral("privacy")).value(QStringLiteral("loaded")).toBool());
        const QDateTime created = QDateTime::currentDateTimeUtc();
        QVERIFY(addTake(*rig.history, *rig.recordings, QStringLiteral("account-take"), kUser,
                        QStringLiteral("org-1"), QStringLiteral("workspace-1"), created, QStringLiteral("gone")));
        rig.clipboard->recordText(QStringLiteral("account clip"));
        QCOMPARE(rig.clipboard->count(), 1);
        const auto memory = rig.call(QStringLiteral("memory_get"));
        QTRY_VERIFY(rig.topic(QStringLiteral("memory")).value(QStringLiteral("loaded")).toBool());
        QTRY_COMPARE(memory->count, 1);

        privacy.body = receipt(QStringLiteral("receipt-wide"), kUser,
                               QDateTime::currentDateTimeUtc().addSecs(120).toString(Qt::ISODateWithMs));
        const auto answer = rig.call(QStringLiteral("privacy_get"));
        QTRY_COMPARE(answer->count, 1);
        QVERIFY(answer->ok);
        QVERIFY(!listed(*rig.history, kUser, QStringLiteral("account-take")));
        QVERIFY(!rig.recordings->contains(QStringLiteral("account-take")));
        QCOMPARE(rig.clipboard->count(), 0);
        QVERIFY(!rig.topic(QStringLiteral("memory")).value(QStringLiteral("loaded")).toBool());
        QVERIFY(!rig.topic(QStringLiteral("usage")).value(QStringLiteral("loaded")).toBool());
        QCOMPARE(rig.take.purges.size(), 1);
        QVERIFY(rig.take.purges.first().accountWide);
        QCOMPARE(rig.take.purges.first().owner, kUser);
        QVERIFY(!owed(rig, QStringLiteral("receipt-wide")));
    }

    void deletionDropsThePasteTextItCovers() {
        AccountRig rig;
        QVERIFY(rig.seedSession(kOrg, kWorkspace));
        PrivacyHold privacy(rig);
        QVERIFY(rig.start());
        QTRY_VERIFY(rig.topic(QStringLiteral("privacy")).value(QStringLiteral("loaded")).toBool());
        const AccountScope here{kUser, kOrg, kWorkspace};
        const AccountScope elsewhere{kUser, kOrg, kElsewhere};
        rig.textRing->setScope(elsewhere);
        rig.textRing->remember(QStringLiteral("other workspace"));
        rig.textRing->setScope(here);
        rig.textRing->remember(QStringLiteral("deleted words"));

        privacy.body = receipt(QStringLiteral("receipt-paste"), kUser,
                               QDateTime::currentDateTimeUtc().addSecs(120).toString(Qt::ISODateWithMs), kOrg,
                               kWorkspace);
        const auto answer = rig.call(QStringLiteral("privacy_get"));
        QTRY_COMPARE(answer->count, 1);
        QCOMPARE(rig.textRing->latest(), QString());
        rig.textRing->setScope(elsewhere);
        QCOMPARE(rig.textRing->latest(), QStringLiteral("other workspace"));
    }

    void signOutDropsThePasteTextAndKeepsOtherAccounts() {
        AccountRig rig;
        QVERIFY(rig.seedSession(kOrg, kWorkspace));
        QVERIFY(rig.start());
        const AccountScope mine{kUser, kOrg, kWorkspace};
        const AccountScope theirs{QStringLiteral("user-2"), kOrg, kWorkspace};
        rig.textRing->setScope(theirs);
        rig.textRing->remember(QStringLiteral("their words"));
        rig.textRing->setScope(mine);
        rig.textRing->remember(QStringLiteral("my words"));

        const auto answer = rig.call(QStringLiteral("sign_out"));
        QCOMPARE(answer->count, 1);
        rig.textRing->setScope(mine);
        QCOMPARE(rig.textRing->latest(), QString());
        rig.textRing->setScope(theirs);
        QCOMPARE(rig.textRing->latest(), QStringLiteral("their words"));
    }

    void anotherUsersReceiptPurgesNothing() {
        AccountRig rig;
        QVERIFY(rig.seedSession(kOrg, kWorkspace));
        PrivacyHold privacy(rig);
        QVERIFY(rig.start());
        QTRY_VERIFY(rig.topic(QStringLiteral("privacy")).value(QStringLiteral("loaded")).toBool());
        const QDateTime created = QDateTime::currentDateTimeUtc();
        QVERIFY(addTake(*rig.history, *rig.recordings, QStringLiteral("kept"), kUser, kOrg, kWorkspace, created,
                        QStringLiteral("kept")));
        rig.clipboard->recordText(QStringLiteral("kept clip"));

        privacy.body = receipt(QStringLiteral("receipt-other"), QStringLiteral("user-2"),
                               QDateTime::currentDateTimeUtc().addSecs(120).toString(Qt::ISODateWithMs), kOrg,
                               kWorkspace);
        const auto answer = rig.call(QStringLiteral("privacy_get"));
        QTRY_COMPARE(answer->count, 1);
        QVERIFY(answer->ok);
        QVERIFY(listed(*rig.history, kUser, QStringLiteral("kept")));
        QVERIFY(rig.recordings->contains(QStringLiteral("kept")));
        QCOMPARE(rig.clipboard->count(), 1);
        QVERIFY(rig.take.purges.isEmpty());
        QCOMPARE(rig.topic(QStringLiteral("privacy")).value(QStringLiteral("localWarning")).toString(),
                 QString::fromLatin1(kReceiptMismatch));
        QVERIFY(!owed(rig, QStringLiteral("receipt-other")));
    }

    void aBadTimestampPurgesNothing() {
        AccountRig rig;
        QVERIFY(rig.seedSession(kOrg, kWorkspace));
        PrivacyHold privacy(rig);
        QVERIFY(rig.start());
        QTRY_VERIFY(rig.topic(QStringLiteral("privacy")).value(QStringLiteral("loaded")).toBool());
        QVERIFY(addTake(*rig.history, *rig.recordings, QStringLiteral("kept"), kUser, kOrg, kWorkspace,
                        QDateTime::currentDateTimeUtc(), QStringLiteral("kept")));

        privacy.body = receipt(QStringLiteral("receipt-bad-time"), kUser, QStringLiteral("tomorrow"), kOrg, kWorkspace);
        const auto answer = rig.call(QStringLiteral("privacy_get"));
        QTRY_COMPARE(answer->count, 1);
        QVERIFY(answer->ok);
        QVERIFY(listed(*rig.history, kUser, QStringLiteral("kept")));
        QVERIFY(rig.recordings->contains(QStringLiteral("kept")));
        QVERIFY(rig.take.purges.isEmpty());
        QCOMPARE(rig.topic(QStringLiteral("privacy")).value(QStringLiteral("localWarning")).toString(),
                 QString::fromLatin1(kReceiptTimestamp));
    }

    void aBadScopeIsNotApplied() {
        AccountRig rig;
        QVERIFY(rig.seedSession(kOrg, kWorkspace));
        PrivacyHold privacy(rig);
        QVERIFY(rig.start());
        QTRY_VERIFY(rig.topic(QStringLiteral("privacy")).value(QStringLiteral("loaded")).toBool());
        QVERIFY(addTake(*rig.history, *rig.recordings, QStringLiteral("kept"), kUser, kOrg, kWorkspace,
                        QDateTime::currentDateTimeUtc(), QStringLiteral("kept")));

        privacy.body = receipt(QStringLiteral("receipt-bad-org"), kUser,
                               QDateTime::currentDateTimeUtc().addSecs(120).toString(Qt::ISODateWithMs),
                               QStringLiteral("not-a-guid"), kWorkspace);
        const auto answer = rig.call(QStringLiteral("privacy_get"));
        QTRY_COMPARE(answer->count, 1);
        QVERIFY(answer->ok);
        QVERIFY(listed(*rig.history, kUser, QStringLiteral("kept")));
        QVERIFY(rig.recordings->contains(QStringLiteral("kept")));
        QVERIFY(rig.take.purges.isEmpty());
        QCOMPARE(rig.topic(QStringLiteral("privacy")).value(QStringLiteral("localWarning")).toString(),
                 QString::fromLatin1(kReceiptUnverified));
    }

    void theSameReceiptDoesNotPurgeAgain() {
        AccountRig rig;
        QVERIFY(rig.seedSession(kOrg, kWorkspace));
        PrivacyHold privacy(rig);
        QVERIFY(rig.start());
        QTRY_VERIFY(rig.topic(QStringLiteral("privacy")).value(QStringLiteral("loaded")).toBool());
        const QString completed = QDateTime::currentDateTimeUtc().addSecs(120).toString(Qt::ISODateWithMs);
        QVERIFY(addTake(*rig.history, *rig.recordings, QStringLiteral("first"), kUser, kOrg, kWorkspace,
                        QDateTime::currentDateTimeUtc(), QStringLiteral("first")));
        privacy.body = receipt(QStringLiteral("receipt-once"), kUser, completed, kOrg, kWorkspace);
        const auto first = rig.call(QStringLiteral("privacy_get"));
        QTRY_COMPARE(first->count, 1);
        QVERIFY(!listed(*rig.history, kUser, QStringLiteral("first")));

        QVERIFY(addTake(*rig.history, *rig.recordings, QStringLiteral("later"), kUser, kOrg, kWorkspace,
                        QDateTime::currentDateTimeUtc(), QStringLiteral("later")));
        const auto again = rig.call(QStringLiteral("privacy_get"));
        QTRY_COMPARE(again->count, 1);
        QVERIFY(listed(*rig.history, kUser, QStringLiteral("later")));
        QVERIFY(rig.recordings->contains(QStringLiteral("later")));
        QCOMPARE(rig.take.purges.size(), 1);
    }

    void aFailedPurgeStaysOwedAndRunsAtTheNextStart() {
        AccountRig rig;
        QVERIFY(rig.seedSession(kOrg, kWorkspace));
        const QDateTime created = QDateTime::currentDateTimeUtc();
        {
            HistoryStore history(rig.dataDir() + QStringLiteral("/history.sqlite"));
            Kivi::RetainedAudioStore audio(rig.dataDir() + QStringLiteral("/retained-audio"));
            QVERIFY(addTake(history, audio, QStringLiteral("owed-take"), kUser, kOrg, kWorkspace, created,
                            QStringLiteral("owed")));
        }
        PrivacyHold privacy(rig);
        QVERIFY(rig.start());
        QTRY_VERIFY(rig.topic(QStringLiteral("privacy")).value(QStringLiteral("loaded")).toBool());
        QVERIFY(rig.recordings->contains(QStringLiteral("owed-take")));
        RecordingDirectory locked(rig.recordings->directory());

        privacy.body = receipt(QStringLiteral("receipt-owed"), kUser,
                               QDateTime::currentDateTimeUtc().addSecs(120).toString(Qt::ISODateWithMs), kOrg,
                               kWorkspace);
        const auto answer = rig.call(QStringLiteral("privacy_get"));
        QTRY_COMPARE(answer->count, 1);
        QVERIFY(answer->ok);
        QVERIFY(!listed(*rig.history, kUser, QStringLiteral("owed-take")));
        QVERIFY(rig.recordings->contains(QStringLiteral("owed-take")));
        QCOMPARE(rig.topic(QStringLiteral("privacy")).value(QStringLiteral("localWarning")).toString(),
                 QString::fromLatin1(kPurgeIncomplete));
        QVERIFY(owed(rig, QStringLiteral("receipt-owed")));
        QVERIFY(QFile::exists(rig.wipeOwedFile()));

        locked.restore();
        rig.restart();
        QVERIFY(!rig.recordings->contains(QStringLiteral("owed-take")));
        QVERIFY2(rig.history->listForOwner(kUser).isEmpty(),
                 "a restart rebuilt the deleted take from its retained recording");
        QCOMPARE(rig.topic(QStringLiteral("privacy")).value(QStringLiteral("localWarning")).toString(), QString());
        QVERIFY(!owed(rig, QStringLiteral("receipt-owed")));
        QVERIFY(!QFile::exists(rig.wipeOwedFile()));
    }

    void signOutRemovesResidueAndKeepsHistory() {
        AccountRig rig;
        QVERIFY(rig.seedSession());
        QVERIFY(rig.start());
        QTRY_VERIFY(rig.topic(QStringLiteral("privacy")).value(QStringLiteral("loaded")).toBool());
        TakeRecord record;
        record.id = QStringLiteral("kept-history");
        record.ownerId = kUser;
        record.orgId = QStringLiteral("org-1");
        record.workspaceId = QStringLiteral("workspace-1");
        record.createdAt = QDateTime::currentDateTimeUtc();
        record.formattedText = QStringLiteral("still here");
        QVERIFY(rig.history->add(record));
        QVERIFY(rig.recordings->save(QStringLiteral("kept-audio"), kUser, QByteArray(kivi::take::kFrameBytes, 'b'),
                                     kivi::take::kSampleRate, 1, {{QStringLiteral("status"), QStringLiteral("failed")}}));
        rig.clipboard->recordText(QStringLiteral("copied"));
        QCOMPARE(rig.clipboard->count(), 1);

        const auto answer = rig.call(QStringLiteral("sign_out"));
        QCOMPARE(answer->count, 1);
        QVERIFY(answer->ok);
        QVERIFY(listed(*rig.history, kUser, QStringLiteral("kept-history")));
        QVERIFY(!rig.recordings->contains(QStringLiteral("kept-audio")));
        QCOMPARE(rig.clipboard->count(), 0);
        QVERIFY(!QFile::exists(rig.dataDir() + QStringLiteral("/clipboard-history.json")));
        QCOMPARE(rig.take.signOuts, 1);
        QCOMPARE(rig.topic(QStringLiteral("privacy")).value(QStringLiteral("localWarning")).toString(), QString());
    }

    void signOutWarnsWhenRecordingsStayAndDoesNotRetryThatClear() {
        AccountRig rig;
        QVERIFY(rig.seedSession());
        QVERIFY(rig.start());
        QTRY_VERIFY(rig.topic(QStringLiteral("privacy")).value(QStringLiteral("loaded")).toBool());
        QVERIFY(rig.recordings->save(QStringLiteral("stuck-audio"), kUser, QByteArray(kivi::take::kFrameBytes, 'c'),
                                     kivi::take::kSampleRate, 1, {{QStringLiteral("status"), QStringLiteral("failed")}}));
        RecordingDirectory locked(rig.recordings->directory());

        const auto answer = rig.call(QStringLiteral("sign_out"));
        QCOMPARE(answer->count, 1);
        QVERIFY(rig.recordings->contains(QStringLiteral("stuck-audio")));
        QCOMPARE(rig.topic(QStringLiteral("privacy")).value(QStringLiteral("localWarning")).toString(),
                 QString::fromLatin1(kRecordingsStay));

        locked.restore();
        rig.restart();
        QVERIFY(rig.recordings->contains(QStringLiteral("stuck-audio")));
    }

    void signOutFinishesAnOwedPurge() {
        AccountRig rig;
        QVERIFY(rig.seedSession(kOrg, kWorkspace));
        PrivacyHold privacy(rig);
        QVERIFY(rig.start());
        QTRY_VERIFY(rig.topic(QStringLiteral("privacy")).value(QStringLiteral("loaded")).toBool());
        QVERIFY(addTake(*rig.history, *rig.recordings, QStringLiteral("owed-audio"), kUser, kOrg, kWorkspace,
                        QDateTime::currentDateTimeUtc(), QStringLiteral("owed")));
        RecordingDirectory locked(rig.recordings->directory());
        privacy.body = receipt(QStringLiteral("receipt-signout"), kUser,
                               QDateTime::currentDateTimeUtc().addSecs(120).toString(Qt::ISODateWithMs), kOrg,
                               kWorkspace);
        const auto first = rig.call(QStringLiteral("privacy_get"));
        QTRY_COMPARE(first->count, 1);
        QVERIFY(rig.recordings->contains(QStringLiteral("owed-audio")));
        QVERIFY(owed(rig, QStringLiteral("receipt-signout")));

        locked.restore();
        const auto answer = rig.call(QStringLiteral("sign_out"));
        QCOMPARE(answer->count, 1);
        QVERIFY(!rig.recordings->contains(QStringLiteral("owed-audio")));
        QVERIFY(!owed(rig, QStringLiteral("receipt-signout")));
        QCOMPARE(rig.topic(QStringLiteral("privacy")).value(QStringLiteral("localWarning")).toString(), QString());
    }
};

QTEST_MAIN(AccountDeletionTests)
#include "account_deletion_tests.moc"
