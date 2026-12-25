#include "take/dictation_session.h"

#include "audio/audio.h"

#include <QPointer>

using namespace Qt::StringLiterals;

namespace kivi::take {

namespace {

constexpr int kMaxFramesBeforeReady = 600; // 12 seconds
constexpr int kMaxResends = 3;

// For an object that may be the one calling: nothing it says counts from here on.
template <typename Object>
void drop(std::unique_ptr<Object> &object) {
    if (Object *dropped = object.release()) {
        dropped->disconnect();
        dropped->deleteLater();
    }
}

} // namespace

SessionFactory dictationSessions(const Kivi::Endpoints &endpoints, const Kivi::Timings &timings) {
    return [&endpoints, &timings](const SessionConfig &config) {
        return std::make_unique<DictationSession>(
            config, endpoints, timings, config.replay ? nullptr : std::make_unique<ParecAudioCapture>(nullptr, timings));
    };
}

DictationSession::DictationSession(SessionConfig config, const Kivi::Endpoints &endpoints, const Kivi::Timings &timings,
                                   std::unique_ptr<AudioCapture> capture)
    : m_config(std::move(config)), m_endpoints(endpoints), m_timings(timings), m_capture(std::move(capture)),
      m_takeId(m_config.replay ? QUuid::fromString(m_config.replay->takeId) : QUuid()),
      m_sessionId(idText(QUuid::createUuid())), m_traceId(randomHex(16)), m_traceparent(traceparentFor(m_traceId)) {
    if (m_takeId.isNull())
        m_takeId = QUuid::createUuid();
    if (m_capture) {
        connect(m_capture.get(), &AudioCapture::chunk, this, &DictationSession::onCaptured);
        connect(m_capture.get(), &AudioCapture::levelChanged, this, &Session::level);
        connect(m_capture.get(), &AudioCapture::error, this,
                [this](const QString &why) { fail(u"AUDIO_ERROR"_s, Message::text(why)); });
    }
    m_reconnectTimer.setSingleShot(true);
    connect(&m_reconnectTimer, &QTimer::timeout, this, &DictationSession::connectToServer);
    m_finalTimer.setSingleShot(true);
    connect(&m_finalTimer, &QTimer::timeout, this, [this] {
        if (m_upload.endOfSpeechSent)
            lookUpFinal();
        else
            fail(u"FINAL_TIMEOUT"_s, {QT_TRANSLATE_NOOP("Kivi", "Kivi did not finish in time.")});
    });
}

DictationSession::~DictationSession() {
    end();
}

void DictationSession::start() {
    m_clock.start();
    if (m_config.replay) {
        m_audio.append(m_config.replay->pcm);
        m_audio.finish();
    } else {
        m_capture->start(m_config.inputDevice);
    }
    if (!m_ended)
        connectToServer();
}

void DictationSession::connectToServer() {
    m_upload = {};
    ServerLink::Setup setup;
    setup.url = QUrl(m_endpoints.dictation);
    setup.bearer = m_config.bearer;
    setup.generation = ++m_generation;
    setup.context = [this](const QString &sessionId) {
        if (!sessionId.isEmpty())
            m_sessionId = sessionId;
        ContextInfo info;
        info.sessionId = m_sessionId;
        info.clientTakeId = takeId();
        info.traceId = m_traceId;
        info.traceparent = m_traceparent;
        info.languageHint = m_config.languageHint;
        info.stylePreset = m_config.stylePreset;
        info.appName = m_config.appName;
        info.appClass = m_config.appClass;
        info.windowTitle = m_config.windowTitle;
        info.incognito = m_config.incognito;
        info.formatting = m_config.formatting;
        info.socketGeneration = m_generation;
        info.idleTimeoutSecs = m_config.idleTimeoutSecs;
        return contextMessage(info);
    };
    // The new token is kept even if this link is gone when it comes.
    setup.refreshBearer = [this](QObject *context, BearerCallback done) {
        m_config.refreshBearer(this, [this, link = QPointer<QObject>(context), done](
                                         bool ok, const QString &bearer, const QString &error) {
            if (ok) {
                m_config.bearer = bearer;
                if (m_lateFinal)
                    m_lateFinal->useBearer(bearer);
            }
            if (link)
                done(ok, bearer, error);
        });
    };
    drop(m_link);
    m_link = std::make_unique<ServerLink>(std::move(setup), m_timings, this);
    connect(m_link.get(), &ServerLink::ready, this, &DictationSession::onReady);
    connect(m_link.get(), &ServerLink::message, this, &DictationSession::onMessage);
    connect(m_link.get(), &ServerLink::lost, this, &DictationSession::onLost);
    connect(m_link.get(), &ServerLink::failed, this, &DictationSession::fail);
    m_link->open();
}

void DictationSession::onCaptured(const QByteArray &pcm) {
    if (m_ended || m_audio.isFinished())
        return;
    m_audio.append(pcm);
    sendNewAudio();
    if (m_generation == 1 && !m_wasReady && m_audio.frameCount() > kMaxFramesBeforeReady)
        fail(u"AUDIO_BACKLOG"_s, {QT_TRANSLATE_NOOP("Kivi", "Kivi took too long to connect.")});
}

void DictationSession::onReady() {
    m_reconnects = 0;
    m_wasReady = true;
    emit listening();
    sendNewAudio();
    if (m_audio.isFinished())
        sendEndOfSpeech();
}

void DictationSession::stopCapture() {
    if (m_capture)
        m_capture->stop();
}

void DictationSession::finish(const Kivi::ScreenContext &screen) {
    if (m_ended || m_audio.isFinished())
        return;
    m_screen = screen;
    m_audio.finish();
    m_finalTimer.start(m_timings.dictation.final);
    if (m_link && m_link->isReady()) {
        sendNewAudio();
        sendEndOfSpeech();
    }
}

void DictationSession::cancel(const QString &reason) {
    if (m_ended)
        return;
    if (m_link) {
        QJsonObject message{{"type"_L1, "cancel"_L1}};
        if (!reason.isEmpty())
            message.insert("reason"_L1, reason);
        m_link->send(message);
        m_link->close(u"cancelled"_s);
    }
    end();
}

void DictationSession::sendNewAudio() {
    if (!m_link || !m_link->isReady() || m_upload.sentFrames == m_audio.frameCount())
        return;
    sendAudio({{m_upload.sentFrames, m_audio.frameCount() - m_upload.sentFrames}});
    m_upload.sentFrames = m_audio.frameCount();
}

// False when none of the ranges is part of the recording.
bool DictationSession::sendAudio(const QList<FrameRange> &ranges) {
    bool sent = false;
    for (const FrameRange &range : ranges) {
        const qint64 count = qMin(range.count, m_audio.frameCount() - range.first);
        if (range.first < 0 || count <= 0)
            continue;
        for (const QByteArray &packet :
             audioPackets(m_takeId, m_generation, range.first, m_audio.pcm({range.first, count})))
            m_link->send(packet);
        sent = true;
    }
    return sent;
}

void DictationSession::sendEndOfSpeech() {
    m_link->send(endOfSpeechMessage(m_traceId, m_config.stylePreset, m_config.languageHint,
                                    m_audio.manifest(m_generation), m_screen));
    m_upload.endOfSpeechSent = true;
    m_upload.audioComplete = false;
    m_finalTimer.start(m_timings.dictation.final);
    emit finishing();
}

void DictationSession::onMessage(const ServerMessage &message) {
    const auto &wait = m_timings.dictation;
    switch (message.kind) {
    case ServerMessage::Kind::Interim:
        if (!message.text.isEmpty()) {
            m_partial = message.text;
            emit partial(m_partial);
        }
        break;
    case ServerMessage::Kind::FormattingProgress:
        if (message.expectedFormatMs > 0)
            m_finalTimer.start(qBound(wait.formatMin, static_cast<int>(message.expectedFormatMs) + wait.formatSlack,
                                      wait.formatMax));
        break;
    case ServerMessage::Kind::AudioAck:
        onAudioAck(message);
        break;
    case ServerMessage::Kind::AudioIncomplete:
        onAudioIncomplete(message);
        break;
    case ServerMessage::Kind::AudioComplete:
        onAudioComplete(message);
        break;
    case ServerMessage::Kind::Final:
        onFinal(message);
        break;
    case ServerMessage::Kind::Error:
        fail(message.errorCode.isEmpty() ? u"ERROR"_s : message.errorCode,
             message.errorMessage.isEmpty() ? Message{QT_TRANSLATE_NOOP("Kivi", "Kivi reported an error.")}
                                            : Message::text(message.errorMessage));
        break;
    default:
        break;
    }
}

void DictationSession::onAudioAck(const ServerMessage &message) {
    if (message.socketGeneration == m_generation && !message.missing.isEmpty() && m_upload.resends < kMaxResends) {
        ++m_upload.resends;
        sendAudio(message.missing);
    }
}

void DictationSession::onAudioIncomplete(const ServerMessage &message) {
    if (m_upload.endOfSpeechSent && message.socketGeneration != m_generation)
        return;
    QList<FrameRange> missing = message.missing;
    if (missing.isEmpty()) {
        const qint64 first = message.acceptedFrameCount > 0 ? message.acceptedFrameCount
                                                            : message.highestContiguousSequence + 1;
        missing.append({first, m_audio.frameCount() - first});
    }
    if (!m_upload.endOfSpeechSent || m_upload.resends >= kMaxResends || !sendAudio(missing)) {
        fail(u"AUDIO_INCOMPLETE"_s, {QT_TRANSLATE_NOOP("Kivi", "Kivi did not receive all of the audio.")});
        return;
    }
    ++m_upload.resends;
    sendEndOfSpeech(); // the server wants the manifest again after a repair
}

void DictationSession::onAudioComplete(const ServerMessage &message) {
    if (!m_upload.endOfSpeechSent)
        return;
    const bool matches = message.socketGeneration == m_generation && message.frameCount == m_audio.frameCount()
                         && message.pcmSha256.compare(QLatin1StringView(m_audio.sha256()), Qt::CaseInsensitive) == 0;
    if (!matches) {
        fail(u"AUDIO_COMPLETE_MISMATCH"_s,
             {QT_TRANSLATE_NOOP("Kivi", "Kivi's audio receipt did not match the recording.")});
        return;
    }
    m_upload.audioComplete = true;
    m_finalTimer.start(m_timings.dictation.final);
}

void DictationSession::onFinal(const ServerMessage &message) {
    if (!m_upload.audioComplete) {
        fail(u"FINAL_BEFORE_AUDIO_COMPLETE"_s,
             {QT_TRANSLATE_NOOP("Kivi", "Kivi finished before confirming the recording.")});
        return;
    }
    m_link->close(u"done"_s);
    complete(message);
}

void DictationSession::onLost(const QString &code, const Message &why) {
    if (m_upload.endOfSpeechSent) {
        lookUpFinal();
        return;
    }
    drop(m_link);
    if (m_reconnects >= static_cast<int>(std::size(m_timings.dictation.reconnect))) {
        fail(code, why);
        return;
    }
    m_reconnectTimer.start(m_timings.dictation.reconnect[m_reconnects++]);
}

void DictationSession::lookUpFinal() {
    drop(m_link);
    m_finalTimer.stop();
    m_lateFinal = std::make_unique<LateFinal>(m_endpoints.rest, m_sessionId, m_config.bearer, m_timings, this);
    connect(m_lateFinal.get(), &LateFinal::found, this, &DictationSession::complete);
    connect(m_lateFinal.get(), &LateFinal::failed, this,
            [this](const Failure &failure) { fail(failure.code, failure.message); });
}

void DictationSession::complete(const ServerMessage &message) {
    Transcript transcript;
    transcript.formatted = message.formattedText;
    transcript.raw = message.rawTranscript;
    if (transcript.raw.isEmpty())
        transcript.raw = message.rawSegments.join(u' ');
    if (transcript.raw.isEmpty())
        transcript.raw = m_partial;
    transcript.resolvedPreset = message.resolvedPreset;
    transcript.outputSuspect = message.outputSuspect;
    transcript.formattingDegraded = message.formattingDegraded;
    end();
    emit completed(transcript);
}

void DictationSession::fail(const QString &code, const Message &why) {
    if (m_ended)
        return;
    end();
    emit failed({code, why});
}

void DictationSession::end() {
    m_ended = true;
    m_reconnectTimer.stop();
    m_finalTimer.stop();
    drop(m_link);
    drop(m_lateFinal);
    if (m_capture) {
        m_capture->disconnect(this);
        m_capture->stop();
    }
}

} // namespace kivi::take
