// What the Privacy pane's rows say and when their controls work.

#include "ui/models/privacyrows.h"

#include <QJsonValue>
#include <QLocale>
#include <QtTest>

using kivi::ui::privacyRows;
using namespace Qt::StringLiterals;

namespace {

const QString kRetentionUnverified =
    u"Server retention couldn't be verified. Reopen this page before relying on this setting."_s;
const QString kRoleUnverified = u"Organization permissions couldn't be verified. Try opening this page again."_s;
const QString kPolicyUnverified =
    u"Organization policy couldn't be verified. Reopen this page before relying on this setting."_s;
const QString kSaving = u"Saving organization policy. The change is not active until the server confirms it."_s;
const QString kMember = u"Set by your organization. Only an owner can change this."_s;

QJsonObject owner() {
    return {{u"retentionKnown"_s, true},  {u"dataRetentionEnabled"_s, true}, {u"orgRoleKnown"_s, true},
            {u"orgPolicyKnown"_s, true},  {u"orgCanEdit"_s, true},           {u"pendingDeletion"_s, QJsonValue::Null}};
}

QJsonObject with(QJsonObject state, const QString &key, const QJsonValue &value) {
    state.insert(key, value);
    return state;
}

} // namespace

class UiPrivacyRowsTests : public QObject {
    Q_OBJECT

private slots:
    void initTestCase() { QLocale::setDefault(QLocale(QLocale::English, QLocale::UnitedStates)); }

    void signedOutKeepsTheDeviceOnlySwitchAndStopsTheRest() {
        const auto rows = privacyRows({}, false);
        QVERIFY(rows.deviceOnly.enabled);
        QVERIFY(!rows.deviceOnly.checked);
        QVERIFY(!rows.training.enabled);
        QVERIFY(!rows.orgZdr.enabled);
        QVERIFY(!rows.deletion.enabled);
        QVERIFY(!rows.zdrBanner);
        QCOMPARE(rows.training.caption.english(), kRoleUnverified);
    }

    void deviceOnlyIsTheOppositeOfRetention() {
        const auto rows = privacyRows(with(owner(), u"dataRetentionEnabled"_s, false), true);
        QVERIFY(rows.deviceOnly.checked);
        QVERIFY(rows.deviceOnly.enabled);
        QCOMPARE(rows.deviceOnly.caption.english(),
                 u"New history and learned memory stay on this PC. Audio still goes to Kivi for transcription."_s);
    }

    void unknownRetentionIsNeitherCheckedNorChangeable() {
        const auto rows = privacyRows(
            with(with(owner(), u"retentionKnown"_s, false), u"dataRetentionEnabled"_s, false), true);
        QVERIFY(!rows.deviceOnly.checked);
        QVERIFY(!rows.deviceOnly.enabled);
        QCOMPARE(rows.deviceOnly.caption.english(), kRetentionUnverified);
    }

    void enforcedZdrHoldsBothSwitchesItDecides() {
        const auto rows = privacyRows(with(with(owner(), u"enforceZdr"_s, true), u"zdrActive"_s, true), true);
        QVERIFY(rows.zdrBanner);
        QVERIFY(!rows.deviceOnly.enabled);
        QVERIFY(rows.training.checked);
        QVERIFY(!rows.training.enabled);
        QVERIFY(rows.orgZdr.checked);
        QVERIFY(rows.orgZdr.enabled);
    }

    void organisationCaptions_data() {
        QTest::addColumn<QJsonObject>("state");
        QTest::addColumn<QString>("training");
        QTest::addColumn<QString>("zdr");

        QTest::newRow("owner") << owner() << u"Applies to everyone in this team."_s
                               << u"Keeps new history and learned memory on each team member\u2019s device."_s;
        QTest::newRow("member") << with(owner(), u"orgCanEdit"_s, false) << kMember << kMember;
        QTest::newRow("saving") << with(owner(), u"saving"_s, true) << kSaving << kSaving;
        QTest::newRow("policy unknown") << with(owner(), u"orgPolicyKnown"_s, false) << kPolicyUnverified
                                        << kPolicyUnverified;
        QTest::newRow("role unknown") << with(owner(), u"orgRoleKnown"_s, false) << kRoleUnverified << kRoleUnverified;
    }

    void organisationCaptions() {
        QFETCH(QJsonObject, state);
        QFETCH(QString, training);
        QFETCH(QString, zdr);
        const auto rows = privacyRows(state, true);
        QCOMPARE(rows.training.caption.english(), training);
        QCOMPARE(rows.orgZdr.caption.english(), zdr);
    }

    void aSaveStopsEveryServerControl() {
        const auto rows = privacyRows(with(owner(), u"saving"_s, true), true);
        QVERIFY(!rows.deviceOnly.enabled);
        QVERIFY(!rows.training.enabled);
        QVERIFY(!rows.orgZdr.enabled);
        QVERIFY(!rows.deletion.enabled);
        QVERIFY(rows.retryEnabled);
        QVERIFY(!privacyRows(with(owner(), u"deletionChanging"_s, true), true).retryEnabled);
    }

    void deletionOffersToSchedule() {
        const auto rows = privacyRows(owner(), true);
        QVERIFY(!rows.deletion.pending);
        QVERIFY(rows.deletion.enabled);
        QCOMPARE(rows.deletion.title.english(), u"Delete my dictation data\u2026"_s);
        QCOMPARE(rows.deletion.button.english(), u"Schedule deletion\u2026"_s);
        QCOMPARE(rows.deletion.caption.english(),
                 u"Wipes your dictation data from our servers in 7 days. History and memory on this PC are cleared too."_s);
        QCOMPARE(privacyRows(with(owner(), u"deletionChanging"_s, true), true).deletion.button.english(),
                 u"Scheduling\u2026"_s);
    }

    void aScheduledDeletionSaysWhenAndOffersToCancel() {
        const QString purgeAt = u"2026-12-31T10:00:00Z"_s;
        const QJsonObject pending{{u"id"_s, u"d1"_s}, {u"purgeAt"_s, purgeAt}};
        const auto rows = privacyRows(with(owner(), u"pendingDeletion"_s, pending), true);
        const QString when = QLocale().toString(QDateTime::fromString(purgeAt, Qt::ISODate).toLocalTime(),
                                                QLocale::ShortFormat);
        QVERIFY(rows.deletion.pending);
        QCOMPARE(rows.deletion.title.english(), u"Deletion scheduled"_s);
        QCOMPARE(rows.deletion.button.english(), u"Cancel deletion"_s);
        QCOMPARE(rows.deletion.caption.english(),
                 u"Your dictation data will be wiped on %1. You can cancel until then."_s.arg(when));
        QCOMPARE(privacyRows(with(with(owner(), u"pendingDeletion"_s, pending), u"deletionChanging"_s, true), true)
                     .deletion.button.english(),
                 u"Cancelling\u2026"_s);
    }
};

QTEST_GUILESS_MAIN(UiPrivacyRowsTests)
#include "ui_privacyrows_tests.moc"
