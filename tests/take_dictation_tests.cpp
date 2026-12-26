// One recording on its way through a fake dictation service.

#include "audio/audio.h"
#include "core/client.h"
#include "core/endpoints.h"
#include "core/timings.h"
#include "support/fake_servers.h"
#include "take/dictation_session.h"

#include <QElapsedTimer>
#include <QJsonArray>
#include <QPointer>
#include <QTimeZone>
#include <QWebSocket>
#include <QWebSocketServer>
#include <QtEndian>
#include <QtTest>

using namespace kivi::take;
using support::FakeJsonServer;

namespace {

class Microphone : public AudioCapture {
public:
    using AudioCapture::AudioCapture;
    void start(const QString &name) override {
        device = name;
        running = true;
    }
    void stop() override { running = false; }
    void feed(int frames, char value = 'a') { emit chunk(QByteArray(frames * kFrameBytes, value)); }

    QString device;
    bool running = false;
};

// Acknowledges, confirms, checks the audio and answers "Hello world", unless the
// test steps in.
class DictationService : public QObject {
public:
    struct Link {
        QPointer<QWebSocket> socket;
        int number = 0;
        QJsonObject context;
        QList<QJsonObject> messages;
        QByteArray pcm;
        QStringList problems;
        qint64 nextFrame = 0;

        void send(const QJsonObject &message) const {
            if (socket)
                socket->sendTextMessage(QString::fromUtf8(support::compactJson(message)));
        }
        int count(const QString &type) const {
            return static_cast<int>(std::count_if(messages.begin(), messages.end(), [&](const QJsonObject &message) {
                return message.value("type").toString() == type;
            }));
        }
        QJsonObject last(const QString &type) const {
            for (auto it = messages.rbegin(); it != messages.rend(); ++it)
                if (it->value("type").toString() == type)
                    return *it;
            return {};
        }
        void confirmAudio() const {
            const QJsonObject manifest = last("end_of_speech").value("audio_manifest").toObject();
            send({{"type", "audio_complete"},
                  {"socket_generation", number},
                  {"frame_count", manifest.value("frame_count")},
                  {"pcm_sha256", manifest.value("pcm_sha256")}});
        }
    };

    DictationService() : m_server("dictation", QWebSocketServer::NonSecureMode) {
        m_server.listen(QHostAddress::LocalHost, 0);
        connect(&m_server, &QWebSocketServer::newConnection, this, &DictationService::onConnection);
    }

    QString url() const { return QString("ws://127.0.0.1:%1/v1/dictate/stream").arg(m_server.serverPort()); }
    Link &link() { return *links.back(); }

    std::vector<std::unique_ptr<Link>> links;
    QNetworkRequest request;
    QJsonArray protocols{"addressed_pcm_v1"};
    bool acknowledges = true;
    bool hangsUp = false; // closes each connection as soon as it is open
    // True when the test has dealt with the message or the packet itself.
    std::function<bool(Link &, const QJsonObject &)> onMessage;
    std::function<bool(Link &)> onPacket;

private:
    void onConnection() {
        QWebSocket *socket = m_server.nextPendingConnection();
        socket->setParent(this);
        request = socket->request();
        links.push_back(std::make_unique<Link>());
        Link *link = links.back().get();
        link->socket = socket;
        link->number = static_cast<int>(links.size());
        connect(socket, &QWebSocket::textMessageReceived, this, [this, link](const QString &text) {
            const QJsonObject message = QJsonDocument::fromJson(text.toUtf8()).object();
            const QString type = message.value("type").toString();
            link->messages.append(message);
            if (type == "context")
                link->context = message;
            if (onMessage && onMessage(*link, message))
                return;
            if (type == "context") {
                link->send({{"type", "ready"},
                            {"audio_protocol", "addressed_pcm_v1"},
                            {"socket_generation", link->number},
                            {"replay_from_sequence", 0}});
            } else if (type == "end_of_speech") {
                link->confirmAudio();
                link->send(support::finalMessage("Hello world"));
            } else if (type == "ping") {
                link->send({{"type", "pong"}});
            }
        });
        connect(socket, &QWebSocket::binaryMessageReceived, this, [this, link](const QByteArray &packet) {
            if (onPacket && onPacket(*link))
                return;
            const qint64 first = qFromBigEndian<quint64>(packet.constData() + 24);
            const int frames = qFromBigEndian<quint16>(packet.constData() + 32);
            if (!packet.startsWith("KAF1") || packet.size() != 34 + frames * kFrameBytes)
                link->problems << "bad packet";
            if (packet.mid(4, 16) != QUuid::fromString(link->context.value("client_take_id").toString()).toRfc4122())
                link->problems << "wrong take";
            if (qFromBigEndian<quint32>(packet.constData() + 20) != quint32(link->number))
                link->problems << "wrong generation";
            if (first != link->nextFrame)
                link->problems << QString("frame %1 instead of %2").arg(first).arg(link->nextFrame);
            link->nextFrame = first + frames;
            link->pcm.append(packet.mid(34));
        });
        if (hangsUp)
            socket->close();
        else if (acknowledges)
            link->send({{"type", "ack"}, {"session_id", "session-1"}, {"audio_protocols", protocols}});
    }

    QWebSocketServer m_server;
};

// A session with a microphone, the service, and short waits.
class Dictation {
public:
    Dictation() {
        endpoints.dictation = service.url();
        endpoints.rest = rest.url().toString();
        auto &wait = timings.dictation;
        for (int &pause : wait.reconnect)
            pause = 5;
        wait.lateFinalPoll = wait.lateFinalPollMin = 5;
        wait.lateFinalPollMax = 20;
        config.takeId = "fedcba98-7654-3210-fedc-ba9876543210";
        config.bearer = "token-1";
        config.refreshBearer = [this](QObject *context, BearerCallback done) {
            refreshed([context = QPointer(context), done](bool ok, const QString &bearer, const QString &error) {
                if (context)
                    done(ok, bearer, error);
            });
        };
    }

    void start() {
        auto capture = std::make_unique<Microphone>();
        microphone = capture.get();
        session = std::make_unique<DictationSession>(config, endpoints, timings, std::move(capture));
        QObject::connect(session.get(), &Session::listening, session.get(), [this] { ++listening; });
        QObject::connect(session.get(), &Session::partial, session.get(), [this](const QString &text) { partial = text; });
        QObject::connect(session.get(), &Session::completed, session.get(), [this](const Transcript &transcript) {
            ++ends;
            text = transcript;
        });
        QObject::connect(session.get(), &Session::failed, session.get(), [this](const Failure &why) {
            ++ends;
            failure = why.code;
            message = why.message.english();
        });
        session->start();
    }
    bool listen() {
        start();
        return QTest::qWaitFor([this] { return listening > 0; }, 3000);
    }
    void finish() {
        session->stopCapture();
        session->finish({});
    }
    bool ended() {
        return QTest::qWaitFor([this] { return ends > 0; }, 5000);
    }

    DictationService service;
    FakeJsonServer rest;
    Kivi::Endpoints endpoints;
    Kivi::Timings timings;
    SessionConfig config;
    std::function<void(const BearerCallback &)> refreshed = [](const BearerCallback &done) { done(true, "token-2", {}); };
    QPointer<Microphone> microphone;
    std::unique_ptr<DictationSession> session;
    int listening = 0;
    int ends = 0;
    QString partial;
    Transcript text;
    QString failure;
    QString message;
};

bool isType(const QJsonObject &message, const char *type) {
    return message.value("type").toString() == QLatin1String(type);
}

FakeJsonServer::Response completedText() {
    return {200, support::compactJson({{"state", "completed"},
                                       {"session_id", "session-1"},
                                       {"formatted_text", "Recovered"},
                                       {"raw_transcript", "recovered raw"},
                                       {"formatting_degraded", false},
                                       {"output_suspect", false}})};
}

} // namespace

class TakeDictationTests : public QObject {
    Q_OBJECT

private slots:
    void fromMicrophoneToText() {
        Dictation take;
        take.config.languageHint = "hi-IN";
        take.config.stylePreset = "casual";
        take.config.appName = "Test App";
        take.config.appClass = "test-app";
        take.config.windowTitle = "Test Window";
        take.config.inputDevice = "usb-mic";
        take.start();
        QVERIFY(take.microphone->running);
        QCOMPARE(take.microphone->device, "usb-mic");
        emit take.microphone->chunk(QByteArray(1500, 'a')); // two frames and 220 bytes left over
        emit take.microphone->chunk(QByteArray(500, 'b'));  // one frame and 80 bytes left over
        take.finish();
        QVERIFY(!take.microphone->running);
        QVERIFY(take.ended());
        QCOMPARE(take.failure, "");
        QCOMPARE(take.text.formatted, "Hello world");
        QCOMPARE(take.text.raw, "hello world");
        QCOMPARE(take.text.resolvedPreset, "formal");
        QVERIFY(!take.text.outputSuspect && !take.text.formattingDegraded);

        const auto &link = take.service.link();
        QCOMPARE(link.problems, QStringList());
        QCOMPARE(link.pcm.size(), 4 * kFrameBytes);
        QCOMPARE(link.pcm, take.session->pcm());
        QCOMPARE(link.context.value("client_take_id").toString(), take.config.takeId);
        QCOMPARE(link.context.value("session_id").toString(), "session-1");
        QCOMPARE(link.context.value("language_hint").toString(), "hi-IN");
        QCOMPARE(link.context.value("app_context").toObject().value("window_title").toString(), "Test Window");
        const QJsonObject manifest = link.last("end_of_speech").value("audio_manifest").toObject();
        QCOMPARE(manifest.value("frame_count").toInt(), 4);
        QCOMPARE(manifest.value("pcm_sha256").toString().toLatin1(),
                 QCryptographicHash::hash(link.pcm, QCryptographicHash::Sha256).toHex());

        const QNetworkRequest &request = take.service.request;
        QCOMPARE(request.rawHeader("Authorization"), "Bearer token-1");
        QCOMPARE(request.rawHeader("X-Client-Platform"), "windows");
        QCOMPARE(request.rawHeader("X-Client-Version"), "1.9.9");
        QCOMPARE(request.rawHeader("X-Client-Build"), "f3b93a688b94");
        QCOMPARE(request.rawHeader("X-Client-Timezone"), QTimeZone::systemTimeZoneId());
        QCOMPARE(request.rawHeader("User-Agent"), "Kivi/1.9.9");
    }

    void styleAndIdleTimeoutReachALiveTake() {
        Dictation take;
        take.config.stylePreset = "casual";
        take.config.idleTimeoutSecs = 90;
        QVERIFY(take.listen());
        take.finish();
        QVERIFY(take.ended());
        QCOMPARE(take.failure, "");
        const DictationService::Link &link = take.service.link();
        QCOMPARE(link.context.value("general_app_style_preset").toString(), "casual");
        QCOMPARE(link.context.value("idle_timeout_secs").toInt(), 90);
        QCOMPARE(link.last("end_of_speech").value("general_app_style_preset").toString(), "casual");
    }

    void styleAndIdleTimeoutReachAReplay() {
        Dictation take;
        take.config.stylePreset = "formal";
        take.config.idleTimeoutSecs = 45;
        take.config.takeId = "12345678-1234-5678-9abc-def012345678";
        take.config.replay = Replay{QByteArray(kFrameBytes, 'z')};
        const auto session = dictationSessions(take.endpoints, take.timings)(take.config);
        bool ended = false;
        connect(session.get(), &Session::completed, this, [&](const Transcript &) { ended = true; });
        session->start();
        QTRY_VERIFY(ended);
        const DictationService::Link &link = take.service.link();
        QCOMPARE(link.context.value("general_app_style_preset").toString(), "formal");
        QCOMPARE(link.context.value("idle_timeout_secs").toInt(), 45);
        QCOMPARE(link.last("end_of_speech").value("general_app_style_preset").toString(), "formal");
    }

    void aFinalKeepsEachFlagOnItsOwn_data() {
        QTest::addColumn<bool>("suspect");
        QTest::addColumn<bool>("degraded");
        QTest::newRow("suspect only") << true << false;
        QTest::newRow("degraded only") << false << true;
    }

    void aFinalKeepsEachFlagOnItsOwn() {
        QFETCH(bool, suspect);
        QFETCH(bool, degraded);
        Dictation take;
        take.service.onMessage = [&](DictationService::Link &link, const QJsonObject &message) {
            if (!isType(message, "end_of_speech"))
                return false;
            link.confirmAudio();
            link.send({{"type", "final"},
                       {"formatted_text", "Hello"},
                       {"raw_transcript", "hello"},
                       {"formatting_degraded", degraded},
                       {"output_suspect", suspect}});
            return true;
        };
        QVERIFY(take.listen());
        take.finish();
        QVERIFY(take.ended());
        QCOMPARE(take.failure, "");
        QCOMPARE(take.text.formattingDegraded, degraded);
        // A degraded final is also suspect: that is how the wire answer is read.
        QCOMPARE(take.text.outputSuspect, suspect || degraded);
    }

    void aSavedRecordingIsSentUnderItsOwnId() {
        Dictation take;
        take.service.onMessage = [](DictationService::Link &link, const QJsonObject &message) {
            if (!isType(message, "end_of_speech"))
                return false;
            link.confirmAudio();
            link.send({{"type", "final"}, {"formatted_text", "polished"}, {"raw_transcript", "raw"},
                       {"formatting_degraded", true}, {"output_suspect", true}});
            return true;
        };
        take.config.takeId = "12345678-1234-5678-9abc-def012345678";
        take.config.replay = Replay{QByteArray(2 * kFrameBytes, 'z')};
        const auto session = dictationSessions(take.endpoints, take.timings)(take.config);
        std::optional<Transcript> text;
        connect(session.get(), &Session::completed, this, [&](const Transcript &transcript) { text = transcript; });
        session->start();
        QTRY_VERIFY(text);
        QCOMPARE(text->formatted, "polished");
        QCOMPARE(text->raw, "raw");
        QVERIFY(text->outputSuspect && text->formattingDegraded);
        QCOMPARE(take.service.link().context.value("client_take_id").toString(), take.config.takeId);
        QCOMPARE(take.service.link().pcm, take.config.replay->pcm);
    }

    void speechEndedBeforeTheServiceIsReadyIsSent() {
        Dictation take;
        take.start();
        take.microphone->feed(2);
        take.finish();
        QVERIFY(take.ended());
        QCOMPARE(take.text.formatted, "Hello world");
        QCOMPARE(take.service.link().pcm.size(), 2 * kFrameBytes);
    }

    void theLastPartialStandsInForAMissingTranscript() {
        Dictation take;
        take.service.onMessage = [](DictationService::Link &link, const QJsonObject &message) {
            if (!isType(message, "end_of_speech"))
                return false;
            link.confirmAudio();
            link.send({{"type", "final"}, {"formatted_text", "Hello."}});
            return true;
        };
        QVERIFY(take.listen());
        take.service.link().send({{"type", "interim"}, {"text", "hello"}});
        QTRY_COMPARE(take.partial, "hello");
        take.finish();
        QVERIFY(take.ended());
        QCOMPARE(take.text.raw, "hello");
    }

    void aLostConnectionIsReplacedAndGetsEverything() {
        Dictation take;
        take.service.onPacket = [](DictationService::Link &link) {
            if (link.number > 1)
                return false;
            link.socket->abort();
            return true;
        };
        take.start();
        take.microphone->feed(2, 'a');
        QTRY_COMPARE(take.service.links.size(), size_t(2));
        take.microphone->feed(1, 'b');
        QTRY_COMPARE(take.service.link().pcm.size(), 3 * kFrameBytes);
        take.finish();
        QVERIFY(take.ended());
        QCOMPARE(take.failure, "");
        QCOMPARE(take.service.link().problems, QStringList());
        QCOMPARE(take.service.link().pcm, QByteArray(2 * kFrameBytes, 'a') + QByteArray(kFrameBytes, 'b'));
        QCOMPARE(take.service.link().last("end_of_speech").value("audio_manifest").toObject()
                     .value("socket_generation").toInt(), 2);
    }

    void recordingGoesOnWhileThereIsNoConnection() {
        Dictation take;
        take.timings.dictation.reconnect[0] = 150;
        QVERIFY(take.listen());
        take.microphone->feed(700); // longer than Kivi waits for a first connection
        QTRY_COMPARE(take.service.link().pcm.size(), 700 * kFrameBytes);
        take.service.link().socket->abort();
        QTest::qWait(50);
        QCOMPARE(take.service.links.size(), size_t(1));
        take.microphone->feed(2);
        QTRY_COMPARE(take.service.links.size(), size_t(2));
        take.finish();
        QVERIFY(take.ended());
        QCOMPARE(take.failure, "");
        QCOMPARE(take.service.link().pcm.size(), 702 * kFrameBytes);
    }

    void itGivesUpAfterTheLastReconnect() {
        Dictation take;
        take.service.onMessage = [](DictationService::Link &link, const QJsonObject &) {
            link.socket->abort();
            return true;
        };
        take.start();
        QVERIFY(take.ended());
        QCOMPARE(take.service.links.size(), std::size(take.timings.dictation.reconnect) + 1);
        QVERIFY(!take.failure.isEmpty());
        QCOMPARE(take.ends, 1);
        QVERIFY(!take.microphone->running);
    }

    void aReadyLinkStartsTheReconnectCountAgain() {
        Dictation take;
        QVERIFY(take.listen());
        const int drops = static_cast<int>(std::size(take.timings.dictation.reconnect)) + 1;
        for (int drop = 0; drop < drops; ++drop) {
            const int heard = take.listening;
            take.service.link().socket->abort();
            QTRY_COMPARE(take.listening, heard + 1);
        }
        QCOMPARE(take.service.links.size(), size_t(drops + 1));
        take.finish();
        QVERIFY(take.ended());
        QCOMPARE(take.failure, "");
    }

    void silentServer_data() {
        QTest::addColumn<bool>("acknowledges");
        QTest::addColumn<QString>("code");
        QTest::newRow("no acknowledgement") << false << "ACK_TIMEOUT";
        QTest::newRow("no confirmation") << true << "READY_TIMEOUT";
    }

    void silentServer() {
        QFETCH(bool, acknowledges);
        Dictation take;
        take.timings.dictation.ack = take.timings.dictation.ready = 30;
        take.service.acknowledges = acknowledges;
        take.service.onMessage = [](DictationService::Link &, const QJsonObject &) { return true; };
        take.start();
        QVERIFY(take.ended());
        QTEST(take.failure, "code");
    }

    void aServiceThatHangsUpAtOnceIsReportedAsClosed() {
        Dictation take;
        take.service.hangsUp = true;
        take.start();
        QVERIFY(take.ended());
        QCOMPARE(take.message, "Kivi closed the connection.");
    }

    void tooMuchAudioBeforeTheServiceAnswers() {
        Dictation take;
        take.service.acknowledges = false;
        take.start();
        take.microphone->feed(600);
        QCOMPARE(take.ends, 0);
        take.microphone->feed(1);
        QCOMPARE(take.failure, "AUDIO_BACKLOG");
    }

    void missingAudioIsSentAgain() {
        Dictation take;
        take.service.onMessage = [](DictationService::Link &link, const QJsonObject &message) {
            if (!isType(message, "end_of_speech") || link.count("end_of_speech") > 1)
                return false;
            link.pcm.clear();
            link.nextFrame = 1;
            link.send({{"type", "audio_incomplete"},
                       {"socket_generation", 1},
                       {"missing_ranges", QJsonArray{QJsonObject{{"first", 1}, {"last", 1}}}}});
            return true;
        };
        take.start();
        take.microphone->feed(2);
        take.finish();
        QVERIFY(take.ended());
        QCOMPARE(take.text.formatted, "Hello world");
        QCOMPARE(take.service.link().count("end_of_speech"), 2);
        QCOMPARE(take.service.link().pcm.size(), kFrameBytes);
        QCOMPARE(take.service.link().problems, QStringList());
    }

    void audioThatStaysMissingFailsTheTake() {
        Dictation take;
        take.service.onMessage = [](DictationService::Link &link, const QJsonObject &message) {
            if (!isType(message, "end_of_speech"))
                return false;
            link.send({{"type", "audio_incomplete"}, {"socket_generation", 1}, {"accepted_frame_count", 1}});
            return true;
        };
        take.start();
        take.microphone->feed(2);
        take.finish();
        QVERIFY(take.ended());
        QCOMPARE(take.failure, "AUDIO_INCOMPLETE");
        QCOMPARE(take.service.link().count("end_of_speech"), 4);
    }

    void wrongAnswersFailTheTake_data() {
        QTest::addColumn<QString>("before"); // the message answered this way
        QTest::addColumn<QJsonObject>("answer");
        QTest::addColumn<QString>("code");
        QTest::newRow("another protocol")
            << "context"
            << QJsonObject{{"type", "ready"}, {"audio_protocol", "pcm"}, {"socket_generation", 1}}
            << "ADDRESSED_READY_MISMATCH";
        QTest::newRow("another connection")
            << "context"
            << QJsonObject{{"type", "ready"}, {"audio_protocol", "addressed_pcm_v1"}, {"socket_generation", 7}}
            << "ADDRESSED_READY_MISMATCH";
        QTest::newRow("another recording")
            << "end_of_speech"
            << QJsonObject{{"type", "audio_complete"}, {"socket_generation", 1}, {"frame_count", 1}, {"pcm_sha256", "0"}}
            << "AUDIO_COMPLETE_MISMATCH";
        QTest::newRow("text before the receipt")
            << "end_of_speech" << support::finalMessage("Too soon") << "FINAL_BEFORE_AUDIO_COMPLETE";
        QTest::newRow("an error") << "end_of_speech" << QJsonObject{{"type", "error"}, {"code", "STT_DOWN"}, {"message", "Down"}}
                                  << "STT_DOWN";
    }

    void wrongAnswersFailTheTake() {
        QFETCH(QString, before);
        QFETCH(QJsonObject, answer);
        Dictation take;
        take.service.onMessage = [&](DictationService::Link &link, const QJsonObject &message) {
            if (message.value("type").toString() != before)
                return false;
            link.send(answer);
            return true;
        };
        take.start();
        take.microphone->feed(1);
        take.finish();
        QVERIFY(take.ended());
        QTEST(take.failure, "code");
        QCOMPARE(take.service.links.size(), size_t(1));
        QVERIFY(!take.message.isEmpty());
    }

    void aServiceWithoutOurAudioProtocolIsRefused() {
        Dictation take;
        take.service.protocols = {"pcm"};
        take.start();
        QVERIFY(take.ended());
        QCOMPARE(take.failure, "UNSUPPORTED_AUDIO");
    }

    void aRejectedTokenEndsTheTake_data() {
        QTest::addColumn<QByteArray>("answer");
        QTest::newRow("401") << QByteArray("401 Unauthorized\r\n");
        QTest::newRow("401 with a challenge") << QByteArray("401 Unauthorized\r\nWWW-Authenticate: Bearer\r\n");
        QTest::newRow("401 asking for a password")
            << QByteArray("401 Unauthorized\r\nWWW-Authenticate: Basic realm=\"kivi\"\r\n");
        QTest::newRow("403") << QByteArray("403 Forbidden\r\n");
    }

    void aRejectedTokenEndsTheTake() {
        QFETCH(QByteArray, answer);
        QTcpServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost, 0));
        int connections = 0;
        connect(&server, &QTcpServer::newConnection, this, [&] {
            ++connections;
            QTcpSocket *socket = server.nextPendingConnection();
            connect(socket, &QTcpSocket::readyRead, socket, [socket, answer] {
                if (!socket->peek(socket->bytesAvailable()).contains("\r\n\r\n"))
                    return;
                socket->readAll();
                socket->write("HTTP/1.1 " + answer + "Content-Length: 0\r\n\r\n");
                socket->disconnectFromHost();
            });
        });
        Dictation take;
        take.endpoints.dictation = QString("ws://127.0.0.1:%1/").arg(server.serverPort());
        take.start();
        QVERIFY(take.ended());
        QVERIFY2(take.failure == "UNAUTHORIZED", qPrintable(take.failure + ": " + take.message));
        QCOMPARE(take.message, "Your Sarvam session was rejected. Sign in again.");
        QCOMPARE(connections, 1);
    }

    void aBrokenMicrophoneEndsTheTake() {
        Dictation take;
        QVERIFY(take.listen());
        emit take.microphone->error("No microphone");
        QCOMPARE(take.failure, "AUDIO_ERROR");
        QCOMPARE(take.message, "No microphone");
    }

    void aLinkThatStopsAnsweringIsReplaced() {
        Dictation take;
        take.timings.dictation.ping = 20;
        take.timings.dictation.pong = 10;
        take.service.onMessage = [](DictationService::Link &link, const QJsonObject &message) {
            return link.number == 1 && isType(message, "ping");
        };
        QVERIFY(take.listen());
        QTRY_COMPARE(take.service.links.size(), size_t(2));
        QTRY_COMPARE(take.listening, 2);
        QTest::qWait(100);
        QCOMPARE(take.service.links.size(), size_t(2));
        QCOMPARE(take.ends, 0);
    }

    void twoMissedPongsReplaceTheLink() {
        Dictation take;
        take.timings.dictation.ping = 100;
        take.timings.dictation.pong = 25;
        int pings = 0;
        take.service.onMessage = [&](DictationService::Link &link, const QJsonObject &message) {
            if (link.number != 1 || !isType(message, "ping"))
                return false;
            ++pings;
            return true;
        };
        QVERIFY(take.listen());
        QTRY_COMPARE(take.service.links.size(), size_t(2));
        QCOMPARE(pings, 2);
        QCOMPARE(take.ends, 0);
    }

    void theTokenIsRenewed_data() {
        QTest::addColumn<QString>("how");
        QTest::addColumn<QString>("code");
        QTest::newRow("accepted") << "accepted" << "";
        QTest::newRow("refused by the service") << "refused" << "UNAUTHORIZED";
        QTest::newRow("no answer") << "silence" << "AUTH_REFRESH_TIMEOUT";
        QTest::newRow("no new token") << "none" << "UNAUTHORIZED";
    }

    void theTokenIsRenewed() {
        QFETCH(QString, how);
        QFETCH(QString, code);
        Dictation take;
        take.timings.dictation.authRefresh = 300;
        take.timings.dictation.authAck = 200;
        if (how == "none")
            take.refreshed = [](const BearerCallback &done) { done(false, {}, {}); };
        take.service.onMessage = [&](DictationService::Link &link, const QJsonObject &message) {
            if (isType(message, "auth_refresh") && how != "silence")
                link.send({{"type", "auth_refresh_ack"}, {"ok", how == "accepted"}});
            return false;
        };
        take.start();
        QTRY_VERIFY(!take.service.links.empty());
        if (code.isEmpty()) {
            QTRY_VERIFY(take.service.link().count("auth_refresh") >= 2);
            QCOMPARE(take.service.link().last("auth_refresh").value("token").toString(), "token-2");
            QCOMPARE(take.ends, 0);
        } else {
            QVERIFY(take.ended());
            QCOMPARE(take.failure, code);
            QVERIFY2(!take.message.isEmpty(), "nothing tells the user why");
        }
    }

    void aLostFinalIsLookedUp_data() {
        QTest::addColumn<bool>("closed");
        QTest::newRow("connection closed") << true;
        QTest::newRow("no answer in time") << false;
    }

    void aLostFinalIsLookedUp() {
        QFETCH(bool, closed);
        Dictation take;
        take.timings.dictation.final = 100;
        take.service.onMessage = [&](DictationService::Link &link, const QJsonObject &message) {
            if (!isType(message, "end_of_speech"))
                return false;
            link.confirmAudio();
            if (closed)
                link.socket->close();
            return true;
        };
        int asked = 0;
        take.rest.respond = [&](const FakeJsonServer::Request &) {
            switch (++asked) {
            case 1:
                return FakeJsonServer::Response{200, R"({"state":"in_progress","retry_after_ms":5})"};
            case 2:
                return FakeJsonServer::Response{404, R"({"state":"not_ready"})"};
            case 3:
                return FakeJsonServer::Response{503, "{}"};
            default:
                return completedText();
            }
        };
        QVERIFY(take.listen());
        take.microphone->feed(1);
        take.finish();
        QVERIFY(take.ended());
        QCOMPARE(take.failure, "");
        QCOMPARE(take.text.formatted, "Recovered");
        QCOMPARE(take.text.raw, "recovered raw");
        QCOMPARE(asked, 4);
        QCOMPARE(take.rest.requests.first().path, "/v1/sessions/session-1/final");
        QCOMPARE(take.rest.requests.first().headers.value("authorization"), "Bearer token-1");
        QCOMPARE(take.rest.requests.first().headers.value("user-agent"), "Kivi/1.9.9");
        QCOMPARE(take.service.links.size(), size_t(1));
    }

    void aTokenRenewedAsTheConnectionEndsIsUsed() {
        Dictation take;
        take.timings.dictation.authRefresh = 20;
        BearerCallback answer;
        take.refreshed = [&](const BearerCallback &done) { answer = done; };
        take.service.onMessage = [](DictationService::Link &link, const QJsonObject &message) {
            if (!isType(message, "end_of_speech"))
                return false;
            link.socket->close();
            return true;
        };
        take.rest.respond = [&](const FakeJsonServer::Request &request) {
            if (request.headers.value("authorization") == "Bearer token-2")
                return completedText();
            answer(true, "token-2", {});
            return FakeJsonServer::Response{200, R"({"state":"in_progress"})"};
        };
        QVERIFY(take.listen());
        QTRY_VERIFY(answer);
        take.finish();
        QVERIFY(take.ended());
        QCOMPARE(take.failure, "");
        QCOMPARE(take.text.formatted, "Recovered");
        QCOMPARE(take.rest.requests.size(), 2);
    }

    void theServerSaysWhenToAskAgain_data() {
        QTest::addColumn<int>("hint");
        QTest::addColumn<int>("low");
        QTest::addColumn<int>("high");
        QTest::newRow("below the minimum") << 1 << 180 << 500;
        QTest::newRow("as asked") << 450 << 380 << 690;
        QTest::newRow("above the maximum") << 4000 << 600 << 1100;
    }

    void theServerSaysWhenToAskAgain() {
        QFETCH(int, hint);
        QFETCH(int, low);
        QFETCH(int, high);
        Dictation take;
        auto &wait = take.timings.dictation;
        wait.lateFinalPoll = 5000;
        wait.lateFinalPollMin = 250;
        wait.lateFinalPollMax = 700;
        wait.lateFinalWindow = 8000;
        QElapsedTimer clock;
        QList<qint64> askedAt;
        take.rest.respond = [&](const FakeJsonServer::Request &) {
            askedAt.append(clock.elapsed());
            if (askedAt.size() == 1) {
                QJsonObject body{{"state", "in_progress"}};
                body.insert("retry_after_ms", hint);
                return FakeJsonServer::Response{200, support::compactJson(body)};
            }
            return completedText();
        };
        take.service.onMessage = [](DictationService::Link &link, const QJsonObject &message) {
            if (!isType(message, "end_of_speech"))
                return false;
            link.socket->close();
            return true;
        };
        clock.start();
        QVERIFY(take.listen());
        take.finish();
        QVERIFY(take.ended());
        QCOMPARE(take.failure, "");
        QCOMPARE(askedAt.size(), 2);
        const qint64 gap = askedAt.at(1) - askedAt.at(0);
        QVERIFY2(gap >= low && gap <= high, qPrintable(QString("waited %1 ms").arg(gap)));
    }

    void aRecoveredFinalKeepsTheServersDoubts_data() {
        QTest::addColumn<bool>("suspect");
        QTest::addColumn<bool>("degraded");
        QTest::newRow("clean") << false << false;
        QTest::newRow("suspect") << true << false;
        QTest::newRow("degraded") << false << true;
    }

    void aRecoveredFinalKeepsTheServersDoubts() {
        QFETCH(bool, suspect);
        QFETCH(bool, degraded);
        Dictation take;
        take.service.onMessage = [](DictationService::Link &link, const QJsonObject &message) {
            if (!isType(message, "end_of_speech"))
                return false;
            link.socket->close();
            return true;
        };
        take.rest.respond = [&](const FakeJsonServer::Request &) {
            const QJsonObject body{{"state", "completed"},
                                   {"session_id", "session-1"},
                                   {"formatted_text", "Recovered"},
                                   {"raw_transcript", "recovered raw"},
                                   {"formatting_degraded", degraded},
                                   {"output_suspect", suspect}};
            return FakeJsonServer::Response{200, support::compactJson(body)};
        };
        QVERIFY(take.listen());
        take.finish();
        QVERIFY(take.ended());
        QCOMPARE(take.failure, "");
        QCOMPARE(take.text.outputSuspect, suspect || degraded);
        QCOMPARE(take.text.formattingDegraded, degraded);
    }

    void aFinalThatCannotBeRecovered_data() {
        QTest::addColumn<int>("status");
        QTest::addColumn<QByteArray>("body");
        QTest::addColumn<int>("requests");
        QTest::addColumn<QString>("code");
        QTest::newRow("signed out") << 401 << QByteArray("{}") << 1 << "UNAUTHORIZED";
        QTest::newRow("forbidden") << 403 << QByteArray("{}") << 1 << "UNAUTHORIZED";
        QTest::newRow("unknown session") << 404 << QByteArray("{}") << 1 << "LATE_FINAL_UNAVAILABLE";
        QTest::newRow("server down") << 500 << QByteArray("{}") << 6 << "LATE_FINAL_UNAVAILABLE";
        QTest::newRow("no text") << 200 << QByteArray(R"({"state":"completed","session_id":"session-1"})") << 1
                                 << "LATE_FINAL_INVALID";
        QTest::newRow("no raw transcript")
            << 200
            << QByteArray(R"({"state":"completed","session_id":"session-1","formatted_text":"Recovered"})") << 1
            << "LATE_FINAL_INVALID";
        QTest::newRow("never done") << 200 << QByteArray(R"({"state":"in_progress"})") << -1 << "LATE_FINAL_TIMEOUT";
    }

    void aFinalThatCannotBeRecovered() {
        QFETCH(int, status);
        QFETCH(QByteArray, body);
        QFETCH(int, requests);
        Dictation take;
        take.timings.dictation.lateFinalWindow = 300;
        take.service.onMessage = [](DictationService::Link &link, const QJsonObject &message) {
            if (!isType(message, "end_of_speech"))
                return false;
            link.socket->close();
            return true;
        };
        take.rest.respond = [&](const FakeJsonServer::Request &) { return FakeJsonServer::Response{status, body}; };
        QVERIFY(take.listen());
        take.finish();
        QVERIFY(take.ended());
        QTEST(take.failure, "code");
        if (requests > 0)
            QCOMPARE(take.rest.requests.size(), requests);
    }

    void anAnswerAskedForInTimeStillCounts() {
        Dictation take;
        take.timings.dictation.lateFinalWindow = 600;
        QTcpServer slow;
        QVERIFY(slow.listen(QHostAddress::LocalHost, 0));
        take.timings.dictation.lateFinalPollMax = 300;
        int asked = 0;
        connect(&slow, &QTcpServer::newConnection, this, [&] {
            QTcpSocket *socket = slow.nextPendingConnection();
            const bool last = ++asked == 2;
            const QByteArray body = last ? completedText().body : R"({"state":"in_progress","retry_after_ms":300})";
            connect(socket, &QTcpSocket::readyRead, socket, [=] {
                QTimer::singleShot(last ? 400 : 0, socket, [socket, body] {
                    socket->write("HTTP/1.1 200 OK\r\nContent-Length: " + QByteArray::number(body.size()) + "\r\n\r\n" + body);
                    socket->disconnectFromHost();
                });
            });
        });
        take.endpoints.rest = QString("http://127.0.0.1:%1/").arg(slow.serverPort());
        take.service.onMessage = [](DictationService::Link &link, const QJsonObject &message) {
            if (!isType(message, "end_of_speech"))
                return false;
            link.socket->close();
            return true;
        };
        QVERIFY(take.listen());
        take.finish();
        QVERIFY(take.ended());
        QCOMPARE(asked, 2);
        QCOMPARE(take.failure, "");
        QCOMPARE(take.text.formatted, "Recovered");
    }

    void formattingMayTakeAsLongAsTheServiceSays() {
        Dictation take;
        auto &wait = take.timings.dictation;
        wait.final = 60;
        wait.formatMin = 2000;
        wait.formatMax = 4000;
        take.service.onMessage = [this](DictationService::Link &link, const QJsonObject &message) {
            if (!isType(message, "end_of_speech"))
                return false;
            link.confirmAudio();
            link.send({{"type", "formatting_progress"}, {"expected_format_ms", 100}});
            QTimer::singleShot(200, this, [&link] { link.send(support::finalMessage("Slow")); });
            return true;
        };
        QVERIFY(take.listen());
        take.finish();
        QVERIFY(take.ended());
        QCOMPARE(take.text.formatted, "Slow");
        QVERIFY(take.rest.requests.isEmpty());
    }

    void cancelTellsTheServiceAndIsSilent() {
        Dictation take;
        QVERIFY(take.listen());
        take.session->cancel("user");
        QVERIFY(!take.microphone->running);
        QTRY_COMPARE(take.service.link().count("cancel"), 1);
        QCOMPARE(take.service.link().last("cancel").value("reason").toString(), "user");
        QTRY_VERIFY(!take.service.link().socket || take.service.link().socket->state() != QAbstractSocket::ConnectedState);
        QCOMPARE(take.ends, 0);
        QCOMPARE(take.service.links.size(), size_t(1));
    }

    void destroyingASessionStopsEverything() {
        Dictation take;
        QVERIFY(take.listen());
        take.session.reset();
        QVERIFY(!take.microphone);
        QTest::qWait(50);
        QCOMPARE(take.ends, 0);
        QCOMPARE(take.service.links.size(), size_t(1));
    }
};

QTEST_GUILESS_MAIN(TakeDictationTests)
#include "take_dictation_tests.moc"
