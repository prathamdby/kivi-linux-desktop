#include "ui/models/styleappsmodel.h"

#include "support/files.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

#include <cstring>
#include <memory>
#include <new>
#include <utility>

using namespace Qt::StringLiterals;
using namespace kivi::desktop;
using namespace kivi::ui;

namespace {

QJsonObject json(const char *text) {
    QJsonParseError error;
    const QJsonDocument document = QJsonDocument::fromJson(text, &error);
    if (error.error != QJsonParseError::NoError)
        qFatal("bad test JSON: %s", qPrintable(error.errorString()));
    return document.object();
}

const char *kSnapshot = R"({
  "romanize": true,
  "everywhere": {"rules_revision": 4, "rules": [
    {"id": "g1", "text": "Use British spelling."}]},
  "personas": [
    {"slug": "global", "display_name": "Other Apps", "is_global": true, "active_card": "standard",
     "rules": [], "rules_revision": 0},
    {"slug": "developer", "display_name": "Developer", "active_card": "standard", "rules_revision": 2,
     "rules": [{"id": "d1", "text": "Keep file names exact."}]},
    {"slug": "work", "display_name": "Work Messaging", "active_card": "formal",
     "rules": [], "rules_revision": 0},
    {"slug": "email", "display_name": "Email", "active_card": "standard", "rules": []}
  ],
  "apps": [
    {"bundle_id": "code", "name": "Code", "persona_slug": "developer", "use_count": 9,
     "override": {"card": "formal"}},
    {"bundle_id": "Slack", "name": "Slack", "persona_slug": "work", "use_count": 3},
    {"bundle_id": "com.example.mail", "name": "Mailer", "persona_slug": "email",
     "placement": "suggested"},
    {"bundle_id": "firefox", "name": "Firefox", "persona_slug": "global", "use_count": 5}
  ]
})";

QList<StyleInstalledApp> fixtureApps() {
    return {{u"claude-desktop"_s, u"Claude"_s, {}, u"claude"_s},
            {u"code"_s, u"Code"_s, u"vscode"_s, u"code"_s},
            {u"gimp"_s, u"GIMP"_s, {}, u"gimp"_s},
            {u"slack"_s, u"Slack"_s, {}, u"slack"_s}};
}

Kivi::Timings soon() {
    Kivi::Timings timings;
    timings.ui.styleResetUndo = 40;
    return timings;
}

std::unique_ptr<StyleAppsModel> panel(const QString &voice, const QJsonObject &snapshot,
                                      const QString &pins = {}, const Kivi::Timings &timings = Kivi::kTimings) {
    auto model = std::make_unique<StyleAppsModel>(pins, timings);
    model->setVoice(voice);
    model->setInstalled(fixtureApps());
    model->setSnapshot(snapshot);
    return model;
}

QStringList column(const QVariantList &rows, const char *key) {
    QStringList values;
    for (const QVariant &row : rows)
        values.append(row.toMap().value(QLatin1String(key)).toString());
    return values;
}

QVariantMap rowNamed(const QVariantList &rows, const QString &name) {
    for (const QVariant &row : rows) {
        if (row.toMap().value(u"name"_s).toString() == name)
            return row.toMap();
    }
    return {};
}

QString text(const QVariantMap &map, const char *key) {
    return map.value(QLatin1String(key)).toString();
}

QJsonObject releasedGimp() {
    return json(R"({
      "personas": [{"slug": "global", "is_global": true, "display_name": "Other Apps"}],
      "apps": [{"bundle_id": "gimp", "name": "GIMP", "persona_slug": "global",
                "placement": "assigned", "use_count": 0}]
    })");
}

QJsonObject voicesOnly() {
    return json(R"({"personas": [
      {"slug": "global", "display_name": "Other Apps", "is_global": true},
      {"slug": "developer", "display_name": "Developer"}]})");
}

bool offers(const StyleAppsModel &model, const QString &name) {
    return !rowNamed(model.added(), name).isEmpty() || !rowNamed(model.other(), name).isEmpty();
}

// Whether Other apps lists it as its own, not merely as installed.
bool underOtherApps(const QString &pins) {
    return !rowNamed(panel(u"global"_s, releasedGimp(), pins)->added(), u"GIMP"_s).isEmpty();
}

// GIMP put under Other apps by hand, as a later read reports it.
void putUnderOtherApps(const QString &pins) {
    auto model = panel(u"global"_s, voicesOnly(), pins);
    model->assign(u"gimp"_s);
    model->assigned(u"gimp"_s, u"global"_s);
}

} // namespace

class UiStyleAppsTests : public QObject {
    Q_OBJECT

private slots:
    void theAddedAndOtherAppsCarryCaptionsAndActions() {
        auto model = panel(u"developer"_s, json(kSnapshot));
        QCOMPARE(text(model->panel(), "voiceTitle"), u"Developer"_s);
        QCOMPARE(column(model->added(), "name"), QStringList{u"Code"_s});
        QCOMPARE(column(model->added(), "action"), QStringList{u"Remove"_s});
        QCOMPARE(column(model->added(), "caption"), QStringList{u"Has its own tone"_s});
        QCOMPARE(column(model->added(), "icon"), QStringList{u"vscode"_s});
        QCOMPARE(column(model->other(), "name"),
                 QStringList({u"Claude"_s, u"Firefox"_s, u"GIMP"_s, u"Mailer"_s, u"Slack"_s}));
        const QVariantMap slack = rowNamed(model->other(), u"Slack"_s);
        QCOMPARE(text(slack, "action"), u"Move here"_s);
        QCOMPARE(text(slack, "caption"), u"In Work messaging"_s);
        QCOMPARE(text(slack, "accessibleName"), u"Slack, In Work messaging"_s);
        QCOMPARE(text(slack, "actionName"), u"Move here Slack"_s);
        // A suggested placement and an app on Other apps are plain additions.
        for (const QString &name : {u"Mailer"_s, u"Firefox"_s, u"GIMP"_s}) {
            QCOMPARE(text(rowNamed(model->other(), name), "action"), u"Add"_s);
            QCOMPARE(text(rowNamed(model->other(), name), "caption"), QString());
        }
        const QVariantMap code = rowNamed(model->added(), u"Code"_s);
        QCOMPARE(text(code, "help"), u"Press Delete to remove Code"_s);
        QCOMPARE(text(code, "tip"), u"Open Code · has its own tone"_s);
        QVERIFY(!slack.contains(u"help"_s));
    }

    void appsUnderOtherAppsCannotBeRemoved() {
        auto model = panel(u"global"_s, json(kSnapshot));
        QCOMPARE(column(model->added(), "name"), QStringList{u"Firefox"_s});
        QCOMPARE(column(model->added(), "action"), QStringList{QString()});
        QCOMPARE(text(rowNamed(model->added(), u"Firefox"_s), "tip"), u"Open Firefox"_s);
        QSignalSpy requests(model.get(), &StyleAppsModel::assignRequested);
        model->remove(u"firefox"_s);
        QCOMPARE(requests.size(), 0);
    }

    void eachRowShowsTheToneInUse() {
        auto model = panel(u"developer"_s, json(kSnapshot));
        QCOMPARE(text(rowNamed(model->added(), u"Code"_s), "tone"), u"formal"_s);
        QCOMPARE(text(rowNamed(model->added(), u"Code"_s), "toneName"), u"Formal"_s);
        QCOMPARE(text(rowNamed(model->other(), u"Slack"_s), "tone"), u"formal"_s);
        QCOMPARE(text(rowNamed(model->other(), u"Slack"_s), "voice"), u"work"_s);
        QCOMPARE(text(rowNamed(model->other(), u"Firefox"_s), "tone"), u"balanced"_s);
        QCOMPARE(text(rowNamed(model->other(), u"GIMP"_s), "toneName"), u"Balanced"_s);
    }

    void aCaptionSaysWhatAnAppDoesDifferently_data() {
        QTest::addColumn<QByteArray>("own");
        QTest::addColumn<QString>("caption");
        const auto row = [](const char *name, const char *own, const char *caption) {
            QTest::newRow(name) << QByteArray(own) << QString::fromUtf8(caption);
        };
        row("nothing", R"({})", "");
        row("tone", R"({"override": {"card": "formal"}})", "Has its own tone");
        row("same tone", R"({"override": {"card": "standard"}})", "Has its own settings");
        row("rules", R"({"rules": [{"id": "r"}]})", "Has its own custom rules");
        row("unapplied rules", R"({"rules": [{"id": "r", "not_applied": true}]})", "Has its own settings");
        row("old rules", R"({"override": {"card": "standard", "rules_raw": "Terse."}})",
            "Has its own custom rules");
        row("tone and rules", R"({"override": {"card": "formal"}, "rules": [{"id": "r"}]})",
            "Has its own tone and custom rules");
        row("only switched off", R"({"excluded_rule_ids": ["d1"]})", "Has inherited rules switched off");
        row("tone and switched off", R"({"override": {"card": "formal"}, "excluded_rule_ids": ["d1"]})",
            "Has its own tone; some inherited rules are switched off");
    }

    void aCaptionSaysWhatAnAppDoesDifferently() {
        QFETCH(QByteArray, own);
        QFETCH(QString, caption);
        QJsonObject app = json(own.constData());
        app.insert(u"bundle_id"_s, u"code"_s);
        app.insert(u"persona_slug"_s, u"developer"_s);
        QJsonObject snapshot = voicesOnly();
        snapshot.insert(u"apps"_s, QJsonArray{app});
        QCOMPARE(column(panel(u"developer"_s, snapshot)->added(), "caption"), QStringList{caption});
    }

    void addedAppsAreMostUsedFirst() {
        auto model = panel(u"developer"_s, json(R"({
          "personas": [{"slug": "global", "is_global": true}, {"slug": "developer"}],
          "apps": [{"bundle_id": "low", "name": "Alpha", "persona_slug": "developer", "use_count": 1},
                   {"bundle_id": "high", "name": "Zulu", "persona_slug": "developer", "use_count": 8}]})"));
        QCOMPARE(column(model->added(), "name"), QStringList({u"Zulu"_s, u"Alpha"_s}));
    }

    void theLaterSightingSpeaksForAnAppAcrossTimeZones() {
        auto model = panel(u"developer"_s, json(R"({
          "personas": [{"slug": "global", "is_global": true}, {"slug": "developer"}],
          "apps": [{"bundle_id": "notion.exe", "name": "Old", "persona_slug": "developer",
                    "last_seen_at": "2026-01-02T10:00:00+05:30"},
                   {"bundle_id": "notion", "name": "New", "persona_slug": "developer",
                    "last_seen_at": "2026-01-02T05:00:00Z"}]})"));
        QCOMPARE(column(model->added(), "name"), QStringList{u"New"_s});
    }

    void searchFiltersBothSectionsAndCountsThem() {
        auto model = panel(u"developer"_s, json(kSnapshot));
        QVariantMap state = model->panel();
        QCOMPARE(text(state, "addedTitle"), u"In Developer"_s);
        QCOMPARE(text(state, "backName"), u"Back to Developer"_s);
        QCOMPARE(text(state, "othersTitle"), u"On this PC"_s);
        QCOMPARE(text(state, "chooseTitle"), u"Add to Developer"_s);
        QCOMPARE(state.value(u"addedCount"_s).toInt(), 1);
        QCOMPARE(state.value(u"othersCount"_s).toInt(), 5);
        QCOMPARE(text(state, "noMatch"), QString());

        QSignalSpy changes(model.get(), &StyleAppsModel::changed);
        model->setQuery(u"  GIM "_s);
        QCOMPARE(changes.size(), 1);
        QCOMPARE(model->query(), u"  GIM "_s);
        state = model->panel();
        QCOMPARE(text(state, "othersTitle"), u"Add from this PC"_s);
        QCOMPARE(state.value(u"addedCount"_s).toInt(), 0);
        QCOMPARE(column(model->other(), "name"), QStringList{u"GIMP"_s});

        model->setQuery(u"zzz"_s);
        QCOMPARE(text(model->panel(), "noMatch"), u"No apps match “zzz”."_s);
    }

    void theChipAfterAStylesAppsCountsTheOnesThatDidNotFit() {
        auto model = panel(u"work"_s, json(kSnapshot));
        QCOMPARE(text(model->addChip(0), "label"), u"Add App"_s);
        QCOMPARE(text(model->addChip(0), "tip"), u"Add an app"_s);
        QCOMPARE(text(model->addChip(0), "name"), u"Add an app to work messaging"_s);
        QCOMPARE(text(model->addChip(3), "label"), u"+3"_s);
        QCOMPARE(text(model->addChip(3), "tip"), u"All work messaging apps, and add more"_s);
        QCOMPARE(text(model->addChip(3), "name"), u"3 more apps. Show all and add apps"_s);
    }

    void addingAndMovingSayWhereTheAppWas() {
        auto model = panel(u"developer"_s, json(kSnapshot));
        QSignalSpy requests(model.get(), &StyleAppsModel::assignRequested);
        model->assign(u"Slack"_s);
        QCOMPARE(requests.takeFirst(), QList<QVariant>({u"Slack"_s, u"developer"_s, u"work"_s}));
        QVERIFY(rowNamed(model->other(), u"Slack"_s).value(u"assigning"_s).toBool());
        model->assign(u"Slack"_s);
        QCOMPARE(requests.size(), 0);
        model->assign(u"gimp"_s);
        QCOMPARE(requests.takeFirst(), QList<QVariant>({u"gimp"_s, u"developer"_s, u"global"_s}));
        model->assign(u"com.example.mail"_s);
        QCOMPARE(requests.takeFirst(), QList<QVariant>({u"com.example.mail"_s, u"developer"_s, u"global"_s}));
        model->assign(u"code"_s);
        QCOMPARE(requests.size(), 0);
    }

    void anAppTheServerKnowsUnderAnotherIdIsAddedUnderTheInstalledOne() {
        auto model = panel(u"developer"_s, json(R"({
          "everywhere": {"rules": []},
          "personas": [{"slug": "global", "is_global": true},
                       {"slug": "developer", "display_name": "Developer"},
                       {"slug": "work", "display_name": "Work Messaging"}],
          "apps": [{"bundle_id": "slack.exe", "persona_slug": "work"}]})"));
        QCOMPARE(text(rowNamed(model->other(), u"Slack"_s), "action"), u"Move here"_s);
        QSignalSpy requests(model.get(), &StyleAppsModel::assignRequested);
        QSignalSpy refreshes(model.get(), &StyleAppsModel::refreshNeeded);
        model->assign(u"slack"_s);
        QCOMPARE(requests.takeFirst(), QList<QVariant>({u"slack"_s, u"developer"_s, u"global"_s}));
        model->assigned(u"slack"_s, u"developer"_s);
        QCOMPARE(refreshes.size(), 1);
        QCOMPARE(column(model->added(), "name"), QStringList{u"Slack"_s});
    }

    void anAssignmentShowsAtOnce() {
        auto model = panel(u"developer"_s, json(kSnapshot));
        model->assign(u"gimp"_s);
        model->assigned(u"gimp"_s, u"developer"_s);
        QCOMPARE(column(model->added(), "name"), QStringList({u"Code"_s, u"GIMP"_s}));
        QSignalSpy requests(model.get(), &StyleAppsModel::assignRequested);
        model->remove(u"code"_s);
        QCOMPARE(requests.takeFirst(), QList<QVariant>({u"code"_s, u"global"_s, u"developer"_s}));
        model->assigned(u"code"_s, u"global"_s);
        QCOMPARE(column(model->added(), "name"), QStringList{u"GIMP"_s});
    }

    void removingTakesEveryRecordOfTheAppOutOfTheStyle() {
        auto model = panel(u"developer"_s, json(R"({
          "personas": [{"slug": "global", "is_global": true},
                       {"slug": "developer", "display_name": "Developer"}],
          "apps": [{"bundle_id": "slack", "persona_slug": "developer"},
                   {"bundle_id": "com.slack", "persona_slug": "developer"},
                   {"bundle_id": "slack.exe", "persona_slug": "developer", "placement": "suggested"}]})"));
        QSignalSpy requests(model.get(), &StyleAppsModel::assignRequested);
        model->remove(u"slack"_s);
        QCOMPARE(requests.size(), 2);
        QCOMPARE(requests.at(0).at(0).toString(), u"slack"_s);
        QCOMPARE(requests.at(1).at(0).toString(), u"com.slack"_s);
    }

    void aFailedMoveSaysWhereTheAppWent() {
        auto model = panel(u"developer"_s, json(kSnapshot));
        QSignalSpy refreshes(model.get(), &StyleAppsModel::refreshNeeded);
        model->assign(u"Slack"_s);
        model->assignFailed(u"Slack"_s, 409, uR"({"error":"app_assignment_changed","owner_slug":"email"})"_s);
        const QString moved = u"We couldn't move Slack because it was moved to \"email\" on another device. "
                              "We refreshed your styles, so try again."_s;
        QCOMPARE(text(rowNamed(model->other(), u"Slack"_s), "error"), moved);
        QCOMPARE(text(model->panel(), "error"), moved);
        QCOMPARE(refreshes.size(), 1);

        model->assign(u"Slack"_s);
        model->assignFailed(u"Slack"_s, 409, uR"({"error":"app_assignment_changed"})"_s);
        QCOMPARE(text(model->panel(), "error"),
                 u"We couldn't move Slack because it changed on another device. "
                 "We refreshed your styles, so try again."_s);
    }

    void aFailedAssignmentSaysWhy_data() {
        QTest::addColumn<int>("status");
        QTest::addColumn<QString>("body");
        QTest::addColumn<QString>("sentence");
        QTest::addColumn<bool>("refresh");
        QTest::newRow("server") << 500 << QString()
                                << u"We couldn't add GIMP. We had a problem on our side. Try again in a moment."_s
                                << false;
        QTest::newRow("busy") << 429 << QString()
                              << u"We couldn't add GIMP. We had a problem on our side. Try again in a moment."_s
                              << false;
        QTest::newRow("no reply") << 0 << QString()
                                  << u"We couldn't add GIMP. We couldn't connect. Check your internet and try again."_s
                                  << false;
        QTest::newRow("refused") << 422 << QString()
                                 << u"We couldn't add GIMP. We refreshed your styles, so try again."_s << true;
        QTest::newRow("signed out") << 401 << QString()
                                    << u"You were signed out, so this didn't save. Sign in and try again."_s << false;
        QTest::newRow("no route") << 404 << uR"({"error":"Not Found"})"_s
                                  << u"Styles aren't available yet. Try again later."_s << false;
        QTest::newRow("style gone")
            << 404 << uR"({"error":"persona_not_found"})"_s
            << u"That style was removed, so we refreshed your styles. Pick another one."_s << true;
    }

    void aFailedAssignmentSaysWhy() {
        QFETCH(int, status);
        QFETCH(QString, body);
        QFETCH(QString, sentence);
        QFETCH(bool, refresh);
        auto model = panel(u"developer"_s, json(kSnapshot));
        QSignalSpy refreshes(model.get(), &StyleAppsModel::refreshNeeded);
        model->assign(u"gimp"_s);
        model->assignFailed(u"gimp"_s, status, body);
        const QVariantMap gimp = rowNamed(model->other(), u"GIMP"_s);
        QCOMPARE(text(gimp, "error"), sentence);
        QVERIFY(!gimp.value(u"assigning"_s).toBool());
        QCOMPARE(refreshes.size(), refresh ? 1 : 0);
    }

    void aFailureWhileOfflineSaysSo() {
        const QString offline = u" You're offline. Connect to the internet and try again."_s;
        auto model = panel(u"developer"_s, json(kSnapshot));
        model->assign(u"gimp"_s);
        model->assignFailed(u"gimp"_s, 0, {}, true);
        QCOMPARE(text(model->panel(), "error"), u"We couldn't add GIMP."_s + offline);
        model->setOpenApp(u"code"_s);
        model->setTone(u"code"_s, u"casual"_s);
        model->toneFailed(u"code"_s, 0, {}, true);
        QCOMPARE(text(model->card(), "toneError"),
                 u"We couldn't change the style, so your previous one is still on."_s + offline);
        model->reset(u"code"_s);
        model->resetFailed(u"code"_s, 0, {}, true);
        QCOMPARE(text(model->card(), "error"), u"We couldn't switch back, so Code keeps its own style."_s + offline);
        model->reset(u"code"_s);
        model->resetDone(u"code"_s, true);
        model->undoReset();
        model->undoFailed(u"code"_s, 0, {}, true);
        QCOMPARE(text(model->card(), "error"), u"We couldn't undo this reset. Try again."_s + offline);
    }

    void aRowErrorGoesWithTheNextTryOrTheClosedPanel() {
        auto model = panel(u"developer"_s, json(kSnapshot));
        model->assign(u"Slack"_s);
        model->assignFailed(u"Slack"_s, 500, {});
        model->assign(u"gimp"_s);
        QCOMPARE(text(rowNamed(model->other(), u"Slack"_s), "error"), QString());
        model->assignFailed(u"gimp"_s, 500, {});
        model->clearError();
        QCOMPARE(text(rowNamed(model->other(), u"GIMP"_s), "error"), QString());
        QCOMPARE(text(model->panel(), "error"), QString());
    }

    void aSavedSnapshotCannotBeWrittenOver() {
        StyleAppsModel model(QString(), Kivi::kTimings);
        model.setVoice(u"developer"_s);
        model.setInstalled(fixtureApps());
        model.setSnapshot(json(kSnapshot), false);
        QSignalSpy assigns(&model, &StyleAppsModel::assignRequested);
        QSignalSpy tones(&model, &StyleAppsModel::toneRequested);
        QSignalSpy resets(&model, &StyleAppsModel::resetRequested);
        model.assign(u"gimp"_s);
        model.remove(u"code"_s);
        model.setTone(u"code"_s, u"casual"_s);
        model.reset(u"code"_s);
        QCOMPARE(assigns.size() + tones.size() + resets.size(), 0);
        model.setOpenApp(u"code"_s);
        QCOMPARE(model.card().value(u"canWrite"_s).toBool(), false);
    }

    void theGlobalStyleIsOtherAppsWhateverItsName() {
        auto model = panel(u"global"_s, json(R"({"personas": [
            {"slug": "global", "display_name": "Developer", "is_global": true}]})"));
        QCOMPARE(text(model->panel(), "voiceTitle"), u"Other apps"_s);
    }

    void theGlobalSlugIsGlobalWithoutTheFlag() {
        auto model = panel(u"developer"_s, json(R"({
          "personas": [{"slug": "global", "display_name": "Developer"},
                       {"slug": "developer", "display_name": "Developer"}],
          "apps": [{"bundle_id": "slack", "persona_slug": "developer"}]})"));
        QCOMPARE(column(model->added(), "action"), QStringList{u"Remove"_s});
        QSignalSpy requests(model.get(), &StyleAppsModel::assignRequested);
        model->remove(u"slack"_s);
        QCOMPARE(requests.takeFirst(), QList<QVariant>({u"slack"_s, u"global"_s, u"developer"_s}));
        model->setVoice(u"global"_s);
        QCOMPARE(text(model->panel(), "voiceTitle"), u"Other apps"_s);
    }

    void aRemovedAppLeavesThePickerUnlessItIsStillUsed() {
        const QJsonObject snapshot = json(R"({
          "personas": [
            {"slug": "global", "display_name": "Other Apps", "is_global": true},
            {"slug": "developer", "display_name": "Developer"}],
          "apps": [
            {"bundle_id": "idle", "name": "Idle", "persona_slug": "global", "use_count": 0},
            {"bundle_id": "kept", "name": "Kept", "persona_slug": "global",
             "override": {"card": "formal"}},
            {"bundle_id": "used", "name": "Used", "persona_slug": "global", "use_count": 1},
            {"bundle_id": "hint", "name": "Hint", "persona_slug": "global", "placement": "suggested"},
            {"bundle_id": "fresh", "name": "Fresh", "persona_slug": "developer"}]})");
        auto model = panel(u"developer"_s, snapshot);
        QVERIFY(!offers(*model, u"Idle"_s));
        for (const QString &name : {u"Kept"_s, u"Used"_s, u"Hint"_s, u"Fresh"_s})
            QVERIFY2(offers(*model, name), qPrintable(name));
        model->remove(u"fresh"_s);
        model->assigned(u"fresh"_s, u"global"_s);
        QVERIFY(!offers(*model, u"Fresh"_s));
    }

    void anAppAddedToOtherAppsStaysThere() {
        auto model = panel(u"global"_s, voicesOnly());
        model->assign(u"gimp"_s);
        model->assigned(u"gimp"_s, u"global"_s);
        model->setSnapshot(releasedGimp());
        QCOMPARE(column(model->added(), "name"), QStringList{u"GIMP"_s});
    }

    void aPinIsForgottenWhenTheAppMovesOn() {
        QTemporaryDir dir;
        const QString pins = dir.filePath(u"pins"_s);
        putUnderOtherApps(pins);
        auto model = panel(u"developer"_s, releasedGimp(), pins);
        model->assign(u"gimp"_s);
        model->assigned(u"gimp"_s, u"developer"_s);
        QVERIFY(!underOtherApps(pins));
    }

    void pinsAreKeptInTheFile() {
        QTemporaryDir dir;
        const QString pins = dir.filePath(u"made/pins"_s);
        putUnderOtherApps(pins);
        QFile written(pins);
        QVERIFY(written.open(QIODevice::ReadOnly));
        QCOMPARE(written.readAll(), QByteArray(R"(["gimp"])"));
        QCOMPARE(QDir(dir.filePath(u"made"_s)).entryList(QDir::Files), QStringList{u"pins"_s});
        QVERIFY(underOtherApps(pins));
    }

    void onlyAPinFileUnder65536BytesIsRead_data() {
        QTest::addColumn<int>("size");
        QTest::addColumn<bool>("read");
        QTest::newRow("under") << 65535 << true;
        QTest::newRow("at the limit") << 65536 << false;
    }

    void onlyAPinFileUnder65536BytesIsRead() {
        QFETCH(int, size);
        QFETCH(bool, read);
        QTemporaryDir dir;
        const QByteArray body = R"(["gimp"])";
        QVERIFY(support::write(dir.filePath(u"pins"_s), body + QByteArray(size - body.size(), ' ')));
        QCOMPARE(underOtherApps(dir.filePath(u"pins"_s)), read);
    }

    void anUnreadablePinFileHoldsNoPins() {
        QTemporaryDir dir;
        QVERIFY(support::write(dir.filePath(u"pins"_s), "not-json"));
        QVERIFY(!underOtherApps(dir.filePath(u"pins"_s)));
    }

    void aPinThatCannotBeWrittenStillHolds() {
        QTemporaryDir dir;
        QVERIFY(QDir().mkpath(dir.filePath(u"pins"_s)));
        auto model = panel(u"global"_s, voicesOnly(), dir.filePath(u"pins"_s));
        model->assign(u"gimp"_s);
        model->assigned(u"gimp"_s, u"global"_s);
        model->setSnapshot(releasedGimp());
        QCOMPARE(column(model->added(), "name"), QStringList{u"GIMP"_s});
    }

    void withNoPinPathNothingIsWritten() {
        QTemporaryDir dir;
        const QString before = QDir::currentPath();
        QVERIFY(QDir::setCurrent(dir.path()));
        auto model = panel(u"global"_s, voicesOnly());
        model->assign(u"gimp"_s);
        model->assigned(u"gimp"_s, u"global"_s);
        const QStringList written = QDir(dir.path()).entryList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden);
        QDir::setCurrent(before);
        QCOMPARE(written, QStringList());
        model->setSnapshot(releasedGimp());
        QCOMPARE(column(model->added(), "name"), QStringList{u"GIMP"_s});
    }

    void choosingAFileAddsItOrSaysWhyNot() {
        QTemporaryDir dir;
        QVERIFY(support::writeExecutable(dir.filePath(u"slack"_s), "#!/bin/sh\n"));
        QVERIFY(support::writeExecutable(dir.filePath(u"my-tool.sh"_s), "#!/bin/sh\n"));
        QVERIFY(support::write(dir.filePath(u"notes.txt"_s), "text"));
        auto model = panel(u"developer"_s, json(kSnapshot));
        QSignalSpy notices(model.get(), &StyleAppsModel::notice);
        QSignalSpy requests(model.get(), &StyleAppsModel::assignRequested);
        model->chooseFile(dir.filePath(u"notes.txt"_s));
        QCOMPARE(notices.takeFirst().first().toString(), u"We couldn't add Notes."_s);
        model->chooseFile(dir.filePath(u"slack"_s));
        QCOMPARE(requests.takeFirst(), QList<QVariant>({u"Slack"_s, u"developer"_s, u"work"_s}));
        model->assignFailed(u"Slack"_s, 500, {});
        QCOMPARE(text(model->panel(), "error"),
                 u"We couldn't move Slack. We had a problem on our side. Try again in a moment."_s);
        model->chooseFile(dir.filePath(u"my-tool.sh"_s));
        QCOMPARE(requests.takeFirst(), QList<QVariant>({u"my-tool.sh"_s, u"developer"_s, u"global"_s}));
        model->assignFailed(u"my-tool.sh"_s, 500, {});
        QCOMPARE(text(model->panel(), "error"),
                 u"We couldn't add My tool. We had a problem on our side. Try again in a moment."_s);
    }

    void theCardOfAnAppSaysWhatItDoes() {
        auto model = panel(u"developer"_s, json(kSnapshot));
        QVERIFY(model->card().isEmpty());
        model->setOpenApp(u"code"_s);
        QVariantMap card = model->card();
        QCOMPARE(text(card, "title"), u"Code"_s);
        QCOMPARE(text(card, "icon"), u"vscode"_s);
        QCOMPARE(text(card, "voice"), u"developer"_s);
        QCOMPARE(text(card, "personaSlug"), u"developer"_s);
        QCOMPARE(text(card, "backName"), u"Back to Developer"_s);
        QCOMPARE(text(card, "tone"), u"formal"_s);
        QCOMPARE(text(card, "voiceTone"), u"balanced"_s);
        QCOMPARE(text(card, "note"), u"Code has its own settings."_s);
        QCOMPARE(text(card, "resetLabel"), u"Reset to developer settings"_s);

        model->setOpenApp(u"Slack"_s);
        card = model->card();
        QCOMPARE(text(card, "note"), QString());
        QCOMPARE(text(card, "resetLabel"), QString());

        model->setOpenApp(u"org.example.gone"_s);
        card = model->card();
        QCOMPARE(text(card, "title"), u"Gone"_s);
        QCOMPARE(text(card, "message"),
                 u"This app isn’t in your styles any more. Close this and pick it again."_s);
    }

    void theNewestToneShowsUntilItIsAnswered() {
        auto model = panel(u"developer"_s, json(kSnapshot));
        model->setOpenApp(u"code"_s);
        QSignalSpy tones(model.get(), &StyleAppsModel::toneRequested);
        model->setTone(u"code"_s, u"formal"_s);
        model->setTone(u"code"_s, u"nonsense"_s);
        QCOMPARE(tones.size(), 0);
        model->setTone(u"code"_s, u"casual"_s);
        QCOMPARE(tones.takeFirst(), QList<QVariant>({u"code"_s, u"developer"_s, u"custom"_s}));
        QCOMPARE(text(model->card(), "tone"), u"casual"_s);
        model->setTone(u"code"_s, u"standard"_s);
        QCOMPARE(tones.takeFirst().at(2).toString(), u"standard"_s);

        model->toneSaved(u"code"_s);
        QCOMPARE(text(model->card(), "tone"), u"balanced"_s);
        model->toneSaved(u"code"_s);
        QCOMPARE(text(model->card(), "tone"), u"balanced"_s);
        QCOMPARE(text(rowNamed(model->added(), u"Code"_s), "tone"), u"balanced"_s);
    }

    void onlyTheNewestToneCanFail() {
        auto model = panel(u"developer"_s, json(kSnapshot));
        model->setOpenApp(u"code"_s);
        QSignalSpy refreshes(model.get(), &StyleAppsModel::refreshNeeded);
        model->setTone(u"code"_s, u"casual"_s);
        model->setTone(u"code"_s, u"balanced"_s);
        model->toneFailed(u"code"_s, 500, {});
        QCOMPARE(text(model->card(), "toneError"), QString());
        model->toneFailed(u"code"_s, 422, {});
        QCOMPARE(text(model->card(), "tone"), u"formal"_s);
        QCOMPARE(text(model->card(), "toneError"),
                 u"We couldn't change the style, so your previous one is still on. "
                 "We refreshed your styles, so try again."_s);
        QCOMPARE(refreshes.size(), 1);

        // The same snapshot again keeps the line; a different one has nothing left to say.
        model->setSnapshot(json(kSnapshot));
        QVERIFY(!text(model->card(), "toneError").isEmpty());
        model->setSnapshot(releasedGimp());
        model->setSnapshot(json(kSnapshot));
        QCOMPARE(text(model->card(), "toneError"), QString());
    }

    void anAppWithNoStyleOfItsOwnIsNotReset() {
        auto model = panel(u"developer"_s, json(kSnapshot));
        QSignalSpy resets(model.get(), &StyleAppsModel::resetRequested);
        model->reset(u"Slack"_s);
        model->reset(u"missing"_s);
        QCOMPARE(resets.size(), 0);
    }

    void aResetCanBeUndoneForThirtySeconds() {
        QCOMPARE(Kivi::kTimings.ui.styleResetUndo, 30000);
        auto model = panel(u"developer"_s, json(kSnapshot), {}, soon());
        model->setOpenApp(u"code"_s);
        QSignalSpy resets(model.get(), &StyleAppsModel::resetRequested);
        QSignalSpy undos(model.get(), &StyleAppsModel::undoResetRequested);
        model->undoReset();
        model->reset(u"code"_s);
        model->reset(u"code"_s);
        QCOMPARE(resets.size(), 1);
        QVERIFY(model->card().value(u"busy"_s).toBool());
        QVERIFY(!model->undoAvailable());

        model->resetDone(u"code"_s, true);
        QVERIFY(model->undoAvailable());
        QVariantMap card = model->card();
        QCOMPARE(text(card, "note"), u"Code now uses developer settings."_s);
        QCOMPARE(text(card, "resetLabel"), QString());
        QCOMPARE(text(card, "tone"), u"balanced"_s);
        QCOMPARE(column(model->added(), "caption"), QStringList{QString()});

        QSignalSpy changes(model.get(), &StyleAppsModel::changed);
        QTRY_VERIFY(!model->undoAvailable());
        QCOMPARE(changes.size(), 1);
        QCOMPARE(text(model->card(), "note"), u"Code now uses developer settings."_s);
        model->undoReset();
        QCOMPARE(undos.size(), 0);
    }

    void aResetTheServerCannotUndoOffersNoUndo() {
        auto model = panel(u"developer"_s, json(kSnapshot));
        model->setOpenApp(u"code"_s);
        model->reset(u"code"_s);
        model->resetDone(u"code"_s, false);
        QVERIFY(!model->undoAvailable());
        QCOMPARE(text(model->card(), "note"), u"Code now uses developer settings."_s);
    }

    void lookingAwayDropsTheResetNotice() {
        auto model = panel(u"developer"_s, json(kSnapshot));
        model->setOpenApp(u"code"_s);
        model->reset(u"code"_s);
        model->setOpenApp(QString());
        model->resetDone(u"code"_s, true);
        model->setOpenApp(u"code"_s);
        QVERIFY(!model->undoAvailable());
        QCOMPARE(text(model->card(), "note"), QString());

        model->setSnapshot(json(kSnapshot));
        model->reset(u"code"_s);
        model->resetDone(u"code"_s, true);
        model->setVoice(u"work"_s);
        QVERIFY(!model->undoAvailable());
    }

    void aNewToneDropsTheResetNotice() {
        auto model = panel(u"developer"_s, json(kSnapshot));
        model->setOpenApp(u"code"_s);
        model->reset(u"code"_s);
        model->resetDone(u"code"_s, true);
        model->setTone(u"code"_s, u"formal"_s);
        model->toneSaved(u"code"_s);
        QVERIFY(!model->undoAvailable());
        QCOMPARE(text(model->card(), "note"), u"Code has its own settings."_s);
    }

    void aFailedResetKeepsTheStyleAndNamesTheApp() {
        auto model = panel(u"developer"_s, json(kSnapshot));
        model->setOpenApp(u"code"_s);
        model->reset(u"code"_s);
        model->resetFailed(u"code"_s, 500, {});
        QCOMPARE(text(model->card(), "error"),
                 u"We couldn't switch back, so Code keeps its own style. "
                 "We had a problem on our side. Try again in a moment."_s);
        QCOMPARE(text(model->card(), "note"), u"Code has its own settings."_s);

        QJsonObject unnamed = voicesOnly();
        unnamed.insert(u"apps"_s, QJsonArray{json(R"({"bundle_id": "x.y", "persona_slug": "developer",
                                                      "override": {"card": "formal"}})")});
        model->setSnapshot(unnamed);
        model->setOpenApp(u"x.y"_s);
        model->reset(u"x.y"_s);
        model->resetFailed(u"x.y"_s, 0, {});
        QCOMPARE(text(model->card(), "error"),
                 u"We couldn't switch back, so this app keeps its own style. "
                 "We couldn't connect. Check your internet and try again."_s);
    }

    void anUndoIsAskedOnceAndEndsTheNotice() {
        auto model = panel(u"developer"_s, json(kSnapshot));
        model->setOpenApp(u"code"_s);
        model->reset(u"code"_s);
        model->resetDone(u"code"_s, true);
        QSignalSpy undos(model.get(), &StyleAppsModel::undoResetRequested);
        QSignalSpy refreshes(model.get(), &StyleAppsModel::refreshNeeded);
        model->undoReset();
        model->undoReset();
        QCOMPARE(undos.size(), 1);
        QCOMPARE(undos.first().first().toString(), u"code"_s);
        model->undoDone(u"code"_s);
        QVERIFY(!model->undoAvailable());
        QCOMPARE(text(model->card(), "note"), QString());
        QCOMPARE(refreshes.size(), 1);
    }

    void anUndoThatCameTooLateSaysSo_data() {
        QTest::addColumn<int>("status");
        QTest::addColumn<QString>("body");
        QTest::addColumn<QString>("sentence");
        QTest::addColumn<bool>("again");
        QTest::newRow("expired") << 409 << uR"({"error":"undo_expired"})"_s << u"This can't be undone any more."_s
                                 << false;
        QTest::newRow("gone") << 410 << QString() << u"This can't be undone any more."_s << false;
        QTest::newRow("server") << 500 << QString()
                                << u"We couldn't undo this reset. Try again. "
                                   "We had a problem on our side. Try again in a moment."_s
                                << true;
    }

    void anUndoThatCameTooLateSaysSo() {
        QFETCH(int, status);
        QFETCH(QString, body);
        QFETCH(QString, sentence);
        QFETCH(bool, again);
        auto model = panel(u"developer"_s, json(kSnapshot));
        model->setOpenApp(u"code"_s);
        model->reset(u"code"_s);
        model->resetDone(u"code"_s, true);
        model->undoReset();
        model->undoFailed(u"code"_s, status, body);
        QCOMPARE(text(model->card(), "error"), sentence);
        QCOMPARE(model->undoAvailable(), again);
    }

    void repliesNobodyAskedForChangeNothing() {
        auto model = panel(u"developer"_s, json(kSnapshot));
        QSignalSpy changes(model.get(), &StyleAppsModel::changed);
        model->assigned(u"gimp"_s, u"developer"_s);
        model->assignFailed(u"gimp"_s, 500, {});
        model->toneSaved(u"code"_s);
        model->toneFailed(u"code"_s, 500, {});
        model->resetDone(u"code"_s, true);
        model->resetFailed(u"code"_s, 500, {});
        model->undoDone(u"code"_s);
        model->undoFailed(u"code"_s, 500, {});
        QCOMPARE(changes.size(), 0);
    }

    void aListenerMayDestroyTheModel_data() {
        QTest::addColumn<int>("action");
        const char *names[] = {"add", "remove two", "tone", "reset", "undo", "read again", "undo closed"};
        for (int i = 0; i < 7; ++i)
            QTest::newRow(names[i]) << i;
    }

    void aListenerMayDestroyTheModel() {
        QFETCH(int, action);
        // Built in place and overwritten when destroyed, so that any later use of it crashes.
        alignas(StyleAppsModel) unsigned char room[sizeof(StyleAppsModel)];
        StyleAppsModel *model = new (room) StyleAppsModel(QString(), soon());
        model->setVoice(u"developer"_s);
        model->setInstalled(fixtureApps());
        model->setSnapshot(json(R"({
          "everywhere": {"rules": []},
          "personas": [{"slug": "global", "is_global": true},
                       {"slug": "developer", "display_name": "Developer"}],
          "apps": [{"bundle_id": "slack", "persona_slug": "developer", "override": {"card": "formal"}},
                   {"bundle_id": "com.slack", "persona_slug": "developer"}]})"));
        if (action >= 4) {
            model->reset(u"slack"_s);
            model->resetDone(u"slack"_s, true);
        }
        if (action == 5)
            model->undoReset();
        int heard = 0;
        const auto destroy = [&] {
            ++heard;
            std::exchange(model, nullptr)->~StyleAppsModel();
            std::memset(room, 0xff, sizeof(room));
        };
        StyleAppsModel *raw = model;
        connect(raw, &StyleAppsModel::assignRequested, this, destroy);
        connect(raw, &StyleAppsModel::toneRequested, this, destroy);
        connect(raw, &StyleAppsModel::resetRequested, this, destroy);
        connect(raw, &StyleAppsModel::undoResetRequested, this, destroy);
        if (action >= 5)
            connect(raw, &StyleAppsModel::changed, this, destroy);
        if (action == 0)
            raw->assign(u"gimp"_s);
        else if (action == 1)
            raw->remove(u"slack"_s);
        else if (action == 2)
            raw->setTone(u"slack"_s, u"casual"_s);
        else if (action == 3)
            raw->reset(u"slack"_s);
        else if (action == 4)
            raw->undoReset();
        else if (action == 5)
            raw->undoDone(u"slack"_s);
        QTRY_COMPARE(heard, 1);
        QVERIFY(!model);
    }
};

QTEST_GUILESS_MAIN(UiStyleAppsTests)
#include "ui_style_apps_tests.moc"
