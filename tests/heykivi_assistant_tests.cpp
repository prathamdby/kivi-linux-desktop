// Hey Kivi as the service drives it: its key, its microphone, its commands and the account under it.

#include <QFile>
#include <QJsonObject>
#include <QtTest>

#include "store/settings_store.h"
#include "take/heykivi/assistant.h"

#include "support/files.h"
#include "support/heykivi_ports.h"

using namespace Qt::StringLiterals;
using kivi::take::SessionConfig;
using kivi::take::heykivi::Assistant;
using kivi::take::heykivi::AssistantServices;
using namespace support;

namespace {

class Take : public TakePort {
public:
    void command(TakeCommand, const QString &, Reply) override {}
    QSet<QString> retryableTakes() const override { return {}; }
    void takeDeleted(const QString &) override {}
    void historyCleared() override {}
    void accountDataDeleted(const DeletionPurge &) override {}
    void recordingsDiscarded() override {}
    void scopeChanged() override {}
    void signedOut() override {}
    TakeSnapshot snapshot() const override { return now; }

    void report(const QString &phase, bool retrying = false, const QString &status = {}, const QString &text = {}) {
        now.phase = phase;
        now.retrying = retrying;
        now.lastTakeStatus = status;
        now.lastText = text;
        now.lastRaw = text.toLower();
        emit changed();
    }
    void dictate(const QString &text) {
        report("listening");
        report("finishing");
        report("idle", false, "complete", text);
    }

    TakeSnapshot now;
};

class Heard : public Notices {
public:
    void error(const Message &message) override { shown = message.english(); }
    void clearError() override { shown.clear(); }
    QString shown;
};

// The microphone and the dictation service, played by hand.
class Session : public kivi::take::Session {
public:
    explicit Session(SessionConfig config) : config(std::move(config)) {}

    void start() override {}
    void stopCapture() override {
        stopped = true;
        if (!failureOnStop.isEmpty())
            fail(failureOnStop);
    }
    void finish(const Kivi::ScreenContext &) override { finished = true; }
    void cancel(const QString &) override { cancelled = true; }
    QByteArray pcm() const override { return {}; }
    qint64 elapsedMs() const override { return 0; }

    void say(const QString &words) { emit completed({words, words, {}, false, false}); }
    void fail(const QString &why) { emit failed({"ERROR", Message::text(why)}); }

    const SessionConfig config;
    bool stopped = false, finished = false, cancelled = false;
    QString failureOnStop;
};

// What the service's command table would hold.
class Bus : public Commands {
public:
    void command(const QString &name, Handler handler) override { commands.insert(name, std::move(handler)); }
    void topic(const QString &, std::function<QJsonObject()> payload) override { topicPayload = std::move(payload); }
    void publish(const QString &) override { published = topicPayload(); }
    QJsonObject status() const override { return {}; }

    void send(const QString &name, const QJsonObject &request = {}) {
        commands.value(name)(request, [](bool, const QJsonObject &, const Message &) {});
    }

    QHash<QString, Handler> commands;
    std::function<QJsonObject()> topicPayload;
    QJsonObject published;
};

Kivi::Timings shortTimings() {
    Kivi::Timings timings;
    timings.heyKivi = {40, 20, 1, 1000, 2000, 2000, {1, 1, 1, 1}, {1, 1, 1, 1, 1}};
    return timings;
}

struct Rig {
    QTemporaryDir dir;
    ScopedEnv config{"KIVI_CONFIG_DIR", (dir.path() + "/config").toUtf8()};
    ScopedEnv data{"KIVI_DATA_DIR", (dir.path() + "/data").toUtf8()};
    ScopedEnv secrets{"KIVI_DISABLE_SECRET_SERVICE", "1"};
    const QString file = dir.path() + "/data/hey-kivi/conversation";
    const Kivi::Timings timings = shortTimings();
    FakePort desktop;
    FakeAccountPort account;
    SettingsStore settings;
    Take take;
    Heard notices;
    Bus bus;
    QList<CuePlayer::Cue> cues;
    QList<bool> lowered;
    QPointer<Session> session;
    std::unique_ptr<Assistant> kivi;

    Rig() {
        desktop.focus("org.gnome.TextEditor");
        kivi = std::make_unique<Assistant>(
            AssistantServices{desktop, account, take, settings, notices, timings,
                              [this](const SessionConfig &wanted) {
                                  auto made = std::make_unique<Session>(wanted);
                                  session = made.get();
                                  return made;
                              },
                              [this](CuePlayer::Cue cue) { cues << cue; },
                              [this](bool on) { lowered << on; }},
            file);
        kivi->registerCommands(bus);
        kivi->accountChanged();
    }

    QJsonObject box() const { return bus.topicPayload(); }
    bool listening() const { return box().value("listening").toBool(); }
    bool open() const { return box().value("open").toBool(); }
    QStringList roles() const {
        QStringList roles;
        for (const QJsonValue &section : box().value("sections").toArray())
            roles << section.toObject().value("role").toString();
        return roles;
    }
    bool press() {
        session = nullptr;
        kivi->press(true);
        return QTest::qWaitFor([this] { return session != nullptr; }, 2000);
    }
    void release() {
        QTest::qWait(60);
        kivi->press(false);
    }
    bool say(const QString &words) {
        if (!press())
            return false;
        release();
        session->say(words);
        return true;
    }
    // Kivi asks a question and the box stays open with it.
    bool ask() {
        account.envelope = clarifyEnvelope("new", "Who is it to?");
        return say("write an email") && QTest::qWaitFor([this] { return roles().contains("input"); }, 2000);
    }
};

} // namespace

class HeyKiviAssistantTests : public QObject {
    Q_OBJECT

private slots:
    void theKeyRecordsRawWordsForTheFocusedApp() {
        Rig rig;
        QVERIFY(rig.press());
        QVERIFY(!rig.session->config.formatting);
        QVERIFY(!rig.session->config.incognito);
        QCOMPARE(rig.session->config.bearer, "org-jwt");
        QCOMPARE(rig.session->config.appClass, "org.gnome.TextEditor");
        QVERIFY(rig.listening());
        QCOMPARE(rig.bus.published.value("listening").toBool(), true);
    }

    void anAnswerIsHeardAndSounded() {
        Rig rig;
        rig.desktop.field.set("Hello big world");
        rig.desktop.field.select("big");
        rig.account.envelope = authorEnvelope("new", "small", "replace_target", "edit");
        QVERIFY(rig.press());
        rig.release();
        QVERIFY(rig.session->stopped);
        QVERIFY(rig.session->finished);
        QCOMPARE(rig.lowered, (QList<bool>{true, false}));
        rig.session->say("make it small");
        QTRY_COMPARE(rig.desktop.field.value, "Hello small world");
        using Cue = CuePlayer::Cue;
        QCOMPARE(rig.cues, (QList<Cue>{Cue::Start, Cue::Stop, Cue::Complete}));
    }

    void aMicrophoneThatFailsSaysWhy() {
        Rig rig;
        QVERIFY(rig.press());
        rig.session->fail("Kivi did not receive any audio.");
        QCOMPARE(rig.notices.shown, "Kivi did not receive any audio.");
        QVERIFY(!rig.listening());
        QCOMPARE(rig.lowered.constLast(), false);
    }

    void aMicrophoneThatFailsAsItStopsSaysWhy() {
        Rig rig;
        QVERIFY(rig.press());
        rig.session->failureOnStop = "Microphone capture stopped unexpectedly.";
        rig.release();
        QCOMPARE(rig.notices.shown, "Microphone capture stopped unexpectedly.");
        QVERIFY(!rig.listening());
    }

    void aSignInThatCannotBeUsedSaysWhy() {
        Rig rig;
        rig.account.bearerError = "Not signed in.";
        rig.kivi->press(true);
        QTRY_COMPARE(rig.notices.shown, "Not signed in.");
        QVERIFY(!rig.listening());
        QVERIFY(!rig.session);
    }

    void lettingGoBeforeTheMicrophoneOpensDropsIt() {
        Rig rig;
        rig.account.silentBearer = true;
        rig.kivi->press(true);
        rig.release();
        QTRY_VERIFY(!rig.listening());
        QTest::qWait(20);
        QVERIFY(!rig.session);
        QVERIFY(rig.account.bodies.isEmpty());
    }

    void goingAwayClosesTheMicrophone() {
        Rig rig;
        QVERIFY(rig.press());
        const QPointer<Session> session = rig.session;
        rig.kivi.reset();
        QVERIFY(!session || session->cancelled);
    }

    void theKeyIsRefusedDuringADictation_data() {
        QTest::addColumn<QString>("phase");
        QTest::addColumn<bool>("retrying");
        QTest::newRow("connecting") << "connecting" << false;
        QTest::newRow("listening") << "listening" << false;
        QTest::newRow("finishing") << "finishing" << false;
        QTest::newRow("retry") << "idle" << true;
    }
    void theKeyIsRefusedDuringADictation() {
        QFETCH(QString, phase);
        QFETCH(bool, retrying);
        Rig rig;
        rig.take.report(phase, retrying);
        rig.kivi->press(true);
        QCOMPARE(rig.notices.shown, "finish dictating first");
        QVERIFY(!rig.listening());
        QTest::qWait(20);
        QVERIFY(!rig.session);
    }

    void aHoldIsMeasuredByTheKeysOwnTimes() {
        Rig rig;
        rig.kivi->press(true, 1000);
        rig.kivi->press(false, 1500);
        QVERIFY(!rig.listening());

        Rig tapped;
        tapped.kivi->press(true, 1000);
        QTest::qWait(60);
        tapped.kivi->press(false, 1010);
        QVERIFY(tapped.listening());
    }

    void theDictationKeySubmitsWhatKiviIsHearing() {
        Rig rig;
        rig.account.silent = true;
        QVERIFY(rig.press());
        QVERIFY(rig.kivi->takesOver(TakeCommand::Toggle));
        QVERIFY(rig.session->finished);
        rig.session->say("what time is it");
        QTRY_COMPARE(rig.account.bodies.size(), 1);
        QVERIFY(rig.kivi->takesOver(TakeCommand::Start));
        QVERIFY(!rig.kivi->takesOver(TakeCommand::Stop));
        rig.kivi->takesOver(TakeCommand::Cancel);
        QVERIFY(!rig.kivi->takesOver(TakeCommand::Start));
    }

    void cancelDiscardsAListen() {
        Rig rig;
        QVERIFY(rig.press());
        QVERIFY(!rig.kivi->takesOver(TakeCommand::Cancel));
        QVERIFY(!rig.listening());
        QCOMPARE(rig.lowered.constLast(), false);
        QTest::qWait(20);
        QVERIFY(rig.account.bodies.isEmpty());
    }

    void boxCommandsWaitForTheDictationToEnd() {
        Rig rig;
        QVERIFY(rig.ask());
        const int sent = rig.account.bodies.size();
        rig.take.now.phase = "listening";
        for (const QString &command : {u"hey_kivi_answer"_s, u"hey_kivi_follow_up"_s, u"hey_kivi_edit"_s}) {
            rig.notices.shown.clear();
            rig.bus.send(command, {{"text", "Priya"}, {"instruction", "shorter"}});
            QCOMPARE(rig.notices.shown, "finish dictating first");
            QVERIFY(!rig.listening());
        }
        QTest::qWait(20);
        QCOMPARE(rig.account.bodies.size(), sent);
    }

    void aTypedAnswerGoesBackToKivi() {
        Rig rig;
        QVERIFY(rig.ask());
        rig.account.envelope = authorEnvelope("continue", "Dear Priya,", "insert_at_caret");
        rig.bus.send("hey_kivi_answer", {{"text", "Priya"}});
        QTRY_COMPARE(rig.desktop.field.value, "Dear Priya,");
        QVERIFY(QJsonDocument(rig.account.bodies.constLast()).toJson().contains("Priya"));
    }

    void aDictationEndsTheConversationButARetryDoesNot() {
        Rig rig;
        QVERIFY(rig.ask());
        rig.take.report("connecting", true);
        rig.take.report("finishing", true);
        rig.take.report("idle", false, "complete", "Saved again.");
        QVERIFY(rig.open());
        QVERIFY(QFile::exists(rig.file));
        rig.take.dictate("Something else.");
        QVERIFY(!rig.open());
        QVERIFY(!QFile::exists(rig.file));
    }

    void theNextAskCanBeAboutWhatWasJustDictated() {
        Rig rig;
        rig.account.envelope = authorEnvelope("new", "Hello there!", "replace_target", "edit");
        rig.take.dictate("Hello there.");
        rig.desktop.field.set("Hello there.");
        QTest::qWait(20);
        QVERIFY(rig.say("end it with a bang"));
        QTRY_COMPARE(rig.account.bodies.size(), 1);
        QCOMPARE(rig.account.bodies.constFirst().value("target_kind").toString(), "last_kivi_paste");
        QTRY_COMPARE(rig.desktop.field.value, "Hello there!");
    }

    void signingOutDeletesWhatWasKept() {
        Rig rig;
        QVERIFY(rig.ask());
        QVERIFY(QFile::exists(rig.file));
        rig.account.current.reset();
        rig.kivi->accountChanged();
        QVERIFY(!QFile::exists(rig.file));
        QVERIFY(!rig.open());
        QVERIFY(rig.box().value("sections").toArray().isEmpty());
    }

    void anotherWorkspaceLeavesWhatWasKept() {
        Rig rig;
        QVERIFY(rig.ask());
        rig.account.current = AccountScope{"user-1", "org-1", "workspace-2"};
        rig.kivi->accountChanged();
        QVERIFY(!rig.open());
        QVERIFY(rig.box().value("sections").toArray().isEmpty());
        QVERIFY(QFile::exists(rig.file));
        rig.account.current = AccountScope{"user-1", "org-1", "workspace-1"};
        rig.kivi->accountChanged();
        QVERIFY(rig.roles().contains("input"));
    }

    void incognitoKeepsNothing() {
        Rig rig;
        rig.settings.apply({{"incognito", true}});
        QVERIFY(rig.press());
        QVERIFY(rig.session->config.incognito);
        rig.account.envelope = clarifyEnvelope("new", "Who is it to?");
        rig.release();
        rig.session->say("write an email");
        QTRY_VERIFY(rig.roles().contains("input"));
        QVERIFY(!QFile::exists(rig.file));
    }
};

QTEST_GUILESS_MAIN(HeyKiviAssistantTests)
#include "heykivi_assistant_tests.moc"
