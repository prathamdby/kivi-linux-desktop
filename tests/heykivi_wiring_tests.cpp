// Hey Kivi in the running service: a real account and take between a fake desktop, microphone, dictation
// service and Kivi.

#include <QJsonDocument>
#include <QtTest>

#include "core/paths.h"

#include "support/fake_kivi.h"
#include "support/harness.h"
#include "support/heykivi_ports.h"

using namespace Qt::StringLiterals;
using namespace support;

namespace {

class Desktop : public FakePort {
public:
    void watchHotkeys(QObject *, std::function<void(HotkeyEvent)> pressed) override { key = std::move(pressed); }
    std::function<void(HotkeyEvent)> key;
};

struct Rig {
    QTemporaryDir dir;
    ScopedEnv config{"KIVI_CONFIG_DIR", (dir.path() + "/config").toUtf8()};
    ScopedEnv data{"KIVI_DATA_DIR", (dir.path() + "/data").toUtf8()};
    ScopedEnv runtime{"KIVI_RUNTIME_DIR", (dir.path() + "/run").toUtf8()};
    ScopedEnv socket{"KIVI_SOCKET_PATH", (dir.path() + "/run/control.sock").toUtf8()};
    ScopedEnv secrets{"KIVI_DISABLE_SECRET_SERVICE", "1"};
    FakeSarvam sarvam;
    FakeDictationServer speech{u"kivi-hey"_s};
    FakeMicrophone microphone;
    QString said;
    QJsonObject envelope;
    Desktop *desktop = nullptr;
    std::unique_ptr<kivi::service::Service> service;
    std::unique_ptr<kivi::ipc::Client> window;
    QJsonObject box, state;

    bool start() {
        if (!writeDemoSession(dir.path() + "/data") || !sarvam.start(dir.path() + "/tls"))
            return false;
        sarvam.respond = [this](const FakeSarvam::Request &request) {
            if (request.path == "/ready")
                return FakeSarvam::Response{
                    200, R"({"contracts":{"hey_kivi_edit":1,"hey_kivi_edit_enabled":true}})"};
            if (request.path != "/v1/edit")
                return fakeKivi(request);
            const QJsonObject body = QJsonDocument::fromJson(request.body).object();
            return FakeSarvam::Response{
                200, compactJson(replyJson(body.value("request_id").toString(), envelope))};
        };
        speech.finalFor = [this](const QJsonObject &) { return finalMessage(said); };

        kivi::service::Config made;
        made.endpoints.dictation = speech.wsUrl();
        made.timings.heyKivi.holdToSubmit = 30;
        made.makeDesktop = [this] {
            auto owned = std::make_unique<Desktop>();
            desktop = owned.get();
            desktop->focus("org.gnome.TextEditor");
            return owned;
        };
        made.makeAccount = [](const kivi::service::AccountParts &parts) {
            return std::make_unique<kivi::account::Account>(parts.endpoints, parts.timings, parts.history,
                                                            parts.recordings, parts.clipboard, parts.notices);
        };
        made.makeSessions = [this](const Kivi::Endpoints &endpoints, const Kivi::Timings &timings) {
            return [this, &endpoints, &timings](const kivi::take::SessionConfig &session) {
                return std::make_unique<kivi::take::DictationSession>(
                    session, endpoints, timings, std::make_unique<FakeAudioCapture>(microphone));
            };
        };
        made.makeTake = [sessions = made.makeSessions](const kivi::service::TakeParts &parts) {
            return std::make_unique<kivi::take::Controller>(kivi::take::Services{
                parts.settings, parts.history, parts.recordings, parts.clipboard, parts.account, parts.desktop,
                parts.notices, parts.timings, sessions(parts.endpoints, parts.timings), parts.playCue,
                parts.setDictating});
        };
        service = std::make_unique<kivi::service::Service>(made);
        if (!service->listen())
            return false;
        window = std::make_unique<kivi::ipc::Client>();
        QObject::connect(window.get(), &kivi::ipc::Client::event, window.get(),
                         [this](const QString &topic, const QJsonObject &payload) {
                             if (topic == "hey_kivi"_L1)
                                 box = payload;
                             else if (topic == "state"_L1)
                                 state = payload.value("state").toObject();
                         });
        window->connectToService();
        if (!QTest::qWaitFor([this] { return window->connected() && !box.isEmpty(); }, 4000))
            return false;
        return send(u"settings_set"_s,
                    {{"settings", QJsonObject{{"sounds", false}, {"audioWhenDictating", "keepPlaying"}}}});
    }

    bool send(const QString &command, const QJsonObject &request = {}) {
        bool answered = false, accepted = false;
        QObject context;
        window->request(command, request, &context, [&](bool ok, const QJsonObject &, const Message &) {
            answered = true;
            accepted = ok;
        });
        return QTest::qWaitFor([&] { return answered; }, 4000) && accepted;
    }

    void key(HotkeyEvent::Action action, bool pressed) { desktop->key(HotkeyEvent{action, pressed}); }

    bool listening() const { return box.value("listening").toBool(); }
    QJsonObject section(const QString &role) const {
        for (const QJsonValue &value : box.value("sections").toArray()) {
            if (value.toObject().value("role").toString() == role)
                return value.toObject();
        }
        return {};
    }

    // Selects "big" and holds the Hey Kivi key until the microphone is heard.
    bool beginRewrite() {
        desktop->field.set("Hello big world");
        desktop->field.select("big");
        said = u"make it small"_s;
        envelope = authorEnvelope("new", "small", "replace_target", "edit");
        speech.sawContext = false;
        microphone.capture = nullptr;
        key(HotkeyEvent::Edit, true);
        if (!QTest::qWaitFor([this] { return speech.sawContext && microphone.capture; }, 4000))
            return false;
        microphone.feed(QByteArray(kivi::take::kFrameBytes, 'a'));
        return QTest::qWaitFor([this] { return listening(); }, 4000);
    }

    bool rewritten() {
        return QTest::qWaitFor([this] { return desktop->field.value == "Hello small world"; }, 4000);
    }

    qsizetype history() {
        return HistoryStore(KiviPaths::historyFile()).count();
    }
};

} // namespace

class HeyKiviWiringTests : public QObject {
    Q_OBJECT

private slots:
    void theKeyRewritesTheSelectionAndTheBoxUndoesAndCopies() {
        Rig rig;
        QVERIFY(rig.start());
        QVERIFY(rig.beginRewrite());
        QTest::qWait(60);
        rig.key(HotkeyEvent::Edit, false);
        QVERIFY(rig.rewritten());
        QCOMPARE(rig.sarvam.count("/ready"), 1);
        QCOMPARE(rig.sarvam.count("/v1/edit"), 1);
        QCOMPARE(rig.history(), 0);

        QVERIFY(rig.send(u"hey_kivi_open"_s));
        QTRY_COMPARE(rig.section("button").value("action").toString(), "undo");
        QVERIFY(rig.box.value("open").toBool());
        QVERIFY(rig.send(u"hey_kivi_copy"_s, {{"text", rig.box.value("copyText")}}));
        QCOMPARE(rig.desktop->copied, QStringList{"small"});
        QVERIFY(rig.send(u"hey_kivi_undo"_s));
        QTRY_COMPARE(rig.desktop->field.value, "Hello big world");
        QTRY_VERIFY(rig.section("receipt").value("text").toString().contains("Put back"));
    }

    void whatSubmitsAListen_data() {
        QTest::addColumn<QString>("how");
        QTest::newRow("the dictation key") << "hotkey";
        QTest::newRow("kivi --toggle") << "toggle";
        QTest::newRow("kivi --start") << "start";
    }
    void whatSubmitsAListen() {
        QFETCH(QString, how);
        Rig rig;
        QVERIFY(rig.start());
        QVERIFY(rig.beginRewrite());
        rig.key(HotkeyEvent::Edit, false);
        if (how == "hotkey"_L1) {
            rig.key(HotkeyEvent::Dictate, true);
            rig.key(HotkeyEvent::Dictate, false);
        } else {
            QVERIFY(rig.send(how));
        }
        QVERIFY(rig.rewritten());
        QCOMPARE(rig.state.value("phase").toString(), "idle");
        QCOMPARE(rig.history(), 0);
    }

    void theKeyIsRefusedWhileDictating() {
        Rig rig;
        QVERIFY(rig.start());
        QVERIFY(rig.send(u"start"_s));
        QTRY_COMPARE(rig.state.value("phase").toString(), "listening");
        rig.key(HotkeyEvent::Edit, true);
        QTRY_COMPARE(rig.state.value("error").toString(), "finish dictating first");
        QVERIFY(!rig.listening());
        QVERIFY(rig.send(u"cancel"_s));
    }

    void signingOutDeletesTheConversation() {
        Rig rig;
        QVERIFY(rig.start());
        const QString file = KiviPaths::dataDir() + "/hey-kivi/conversation";
        rig.said = u"write an email"_s;
        rig.envelope = clarifyEnvelope("new", "Who is it to?");
        rig.speech.sawContext = false;
        rig.key(HotkeyEvent::Edit, true);
        QTRY_VERIFY(rig.speech.sawContext && rig.microphone.capture);
        rig.microphone.feed(QByteArray(kivi::take::kFrameBytes, 'a'));
        QTest::qWait(60);
        rig.key(HotkeyEvent::Edit, false);
        QTRY_VERIFY(!rig.section("input").isEmpty());
        QVERIFY(QFile::exists(file));

        QVERIFY(rig.send(u"sign_out"_s));
        QTRY_VERIFY(!QFile::exists(file));
        QTRY_VERIFY(!rig.box.value("open").toBool());
    }
};

QTEST_GUILESS_MAIN(HeyKiviWiringTests)
#include "heykivi_wiring_tests.moc"
