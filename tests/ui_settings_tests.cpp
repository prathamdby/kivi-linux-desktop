// The Settings rail, its Reset button, and search.

#include "ui/models/settingspanes.h"
#include "ui/models/settingssearch.h"
#include "ui/models/text.h"
#include "ui/translator.h"

#include <QTemporaryDir>
#include <QtTest>

#include "support/files.h"

using namespace Qt::StringLiterals;

namespace {

QStringList paneIds() {
    QStringList ids;
    for (const kivi::ui::SettingsGroup &group : kivi::ui::SettingsPanes::groups()) {
        for (const kivi::ui::SettingsPaneInfo &pane : group.panes)
            ids.append(pane.id);
    }
    return ids;
}

} // namespace

class UiSettingsTests : public QObject {
    Q_OBJECT

private slots:
    void panesFollowTheWindowsRail() {
        QCOMPARE(paneIds(),
                 (QStringList{u"general"_s, u"shortcuts"_s, u"orb"_s, u"microphone"_s, u"permissions"_s, u"privacy"_s,
                              u"plan"_s, u"account"_s, u"about"_s}));
        const QVector<kivi::ui::SettingsGroup> groups = kivi::ui::SettingsPanes::groups();
        QCOMPARE(groups.size(), 3);
        QCOMPARE(kivi::ui::shown(groups.at(0).title), u"Kivi"_s);
        QVERIFY(groups.at(0).titled);
        QCOMPARE(kivi::ui::shown(groups.at(1).title), u"You"_s);
        QVERIFY(!groups.at(2).titled);
        QVERIFY(groups.at(2).title.isEmpty());
        QCOMPARE(kivi::ui::shown(kivi::ui::SettingsPanes::title(u"dataPrivacy"_s)), u"Privacy & data"_s);
        QCOMPARE(kivi::ui::SettingsPanes::normalize(u"system"_s), u"microphone"_s);
        QCOMPARE(kivi::ui::SettingsPanes::normalize(u"advanced"_s), u"about"_s);
        QCOMPARE(kivi::ui::SettingsPanes::normalize(u"org"_s), u"plan"_s);
        QCOMPARE(kivi::ui::SettingsPanes::normalize(u"general"_s), u"general"_s);
        QCOMPARE(kivi::ui::SettingsPanes::normalize(u"DataPrivacy"_s), u"DataPrivacy"_s);
        QVERIFY(kivi::ui::SettingsPanes::title(u"missing"_s).isEmpty());
        QCOMPARE(kivi::ui::settingsPaneMap(groups.at(0).panes.at(2)).value(u"title"_s).toString(), u"The orb"_s);
    }

    void narrowLayoutStartsBelow760() {
        QVERIFY(kivi::ui::SettingsPanes::narrow(759));
        QVERIFY(kivi::ui::SettingsPanes::narrow(0));
        QVERIFY(!kivi::ui::SettingsPanes::narrow(kivi::ui::SettingsPanes::narrowWidth));
        QVERIFY(!kivi::ui::SettingsPanes::narrow(761));
    }

    void resetHasAConfirmStep() {
        const kivi::ui::SettingsConfirm idle = kivi::ui::SettingsPanes::reset(false);
        QVERIFY(!idle.confirming);
        QCOMPARE(kivi::ui::shown(idle.action), u"Reset"_s);
        QCOMPARE(kivi::ui::shown(idle.confirm), u"Confirm reset"_s);
        const kivi::ui::SettingsConfirm armed = kivi::ui::SettingsPanes::reset(true);
        QVERIFY(armed.confirming);
        QCOMPARE(kivi::ui::shown(armed.action), kivi::ui::shown(idle.action));
        QCOMPARE(kivi::ui::shown(armed.confirm), kivi::ui::shown(idle.confirm));
    }

    void searchFindsRowsAndAnEmptyQueryFindsNothing() {
        QVERIFY(kivi::ui::SettingsSearch::find({}).isEmpty());
        QVERIFY(kivi::ui::SettingsSearch::find(u"   "_s).isEmpty());
        QVERIFY(kivi::ui::SettingsSearch::find(u"no-such-setting"_s).isEmpty());

        const QVector<kivi::ui::SettingsHit> inactivity = kivi::ui::SettingsSearch::find(u"inactivity"_s);
        QCOMPARE(inactivity.size(), 1);
        QCOMPARE(inactivity.at(0).paneId, u"general"_s);
        QCOMPARE(inactivity.at(0).rowId, u"inactivity_timeout"_s);
        QCOMPARE(kivi::ui::shown(inactivity.at(0).title), u"Inactivity timeout"_s);
        const QVariantMap map = kivi::ui::settingsHitMap(inactivity.at(0));
        QCOMPARE(map.value(u"detail"_s).toString(), u"General · Behavior"_s);

        QCOMPARE(kivi::ui::SettingsSearch::find(u"VIM"_s).at(0).rowId, u"use_esc_to_cancel"_s);
        QCOMPARE(kivi::ui::SettingsSearch::find(u"colour scheme"_s).at(0).rowId, u"appearance"_s);
        const QVariantMap about = kivi::ui::settingsHitMap(kivi::ui::SettingsSearch::find(u"privacy policy"_s).at(0));
        QCOMPARE(about.value(u"paneId"_s).toString(), u"about"_s);
        QCOMPARE(about.value(u"detail"_s).toString(), u"About"_s);

        const QVector<kivi::ui::SettingsHit> broad = kivi::ui::SettingsSearch::find(u"a"_s);
        QCOMPARE(broad.size(), 9);
        QCOMPARE(broad.first().rowId, u"appearance"_s);
        QCOMPARE(broad.last().rowId, u"use_esc_to_cancel"_s);
    }

    void onlyTheKiviGroupOffersReset() {
        QStringList resettable;
        for (const kivi::ui::SettingsGroup &group : kivi::ui::SettingsPanes::groups()) {
            for (const kivi::ui::SettingsPaneInfo &pane : group.panes) {
                if (kivi::ui::settingsPaneMap(pane).value(u"resettable"_s).toBool())
                    resettable << pane.id;
            }
        }
        QCOMPARE(resettable,
                 (QStringList{u"general"_s, u"shortcuts"_s, u"orb"_s, u"microphone"_s, u"permissions"_s}));
        QCOMPARE(kivi::ui::shown(kivi::ui::SettingsPanes::reset(false).tooltip), u"Reset this page to defaults"_s);
    }

    void anArmedResetDisarmsAfterFiveSeconds() {
        QCOMPARE(kivi::ui::SettingsPanes::reset(true).disarmMs, 5000);
    }

    void thePillOrbHasNoSizeRow() {
        QCOMPARE(kivi::ui::SettingsSearch::find(u"mini"_s).size(), 1);
        QVERIFY(kivi::ui::SettingsSearch::find(u"mini"_s, true).isEmpty());
    }

    void aQueryWithNoHitsSaysSo() {
        QCOMPARE(kivi::ui::shown(kivi::ui::SettingsSearch::noMatch(u"  xyz  "_s)),
                 u"No settings match \u201cxyz\u201d"_s);
    }

    void aQueryMayRunFromTheTitleIntoTheSection() {
        QCOMPARE(kivi::ui::SettingsSearch::find(u"timeout behavior"_s).value(0).rowId, u"inactivity_timeout"_s);
    }

    void searchMatchesTheShownLanguageAndEnglish() {
        QTemporaryDir dir;
        QVERIFY(support::write(dir.path() + u"/language"_s, "da\n"));
        Translator translator(dir.path() + u"/language"_s, QStringLiteral(KIVI_TEST_DATA_DIR "/../src/ui/i18n"));
        QCoreApplication::installTranslator(&translator);
        const auto first = [](const QString &query) { return kivi::ui::SettingsSearch::find(query).value(0).rowId; };
        const QString danish = first(u"inaktivitetstimeout adf\u00e6rd"_s);
        const QString english = first(u"timeout behavior"_s);
        QCoreApplication::removeTranslator(&translator);
        QCOMPARE(danish, u"inactivity_timeout"_s);
        QCOMPARE(english, u"inactivity_timeout"_s);
    }

    void aHitNamesItselfForScreenReaders() {
        const kivi::ui::SettingsHit hit = kivi::ui::SettingsSearch::find(u"inactivity"_s).value(0);
        QCOMPARE(kivi::ui::settingsHitMap(hit).value(u"name"_s).toString(),
                 u"Inactivity timeout, General \u00b7 Behavior"_s);
    }
};

QTEST_GUILESS_MAIN(UiSettingsTests)
#include "ui_settings_tests.moc"
