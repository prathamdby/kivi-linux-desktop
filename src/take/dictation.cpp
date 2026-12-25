#include "take/dictation.h"

#include "core/timings.h"
#include "audio/audio.h"
#include "desktop/screencontext.h"

#include <QAbstractSocket>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QTimeZone>
#include <QUrl>

namespace {
constexpr int kMaxPendingFrames = 600; // 12 seconds before the service is ready
constexpr int kMaxReconnectAttempts = 6;
constexpr int kMaxAudioResends = 3;
constexpr int kLateFinalTransientLimit = 6;
static_assert(std::size(Kivi::kTimings.dictation.reconnect) == kMaxReconnectAttempts);
} // namespace

DictationSession::DictationSession(const DictationConfig &config, AudioCapture *capture, QObject *parent)
    : QObject(parent), m_config(config), m_capture(capture ? capture : new ParecAudioCapture(this)) {
    connect(m_capture, &AudioCapture::chunk, this, &DictationSession::onAudioChunk);
    connect(m_capture, &AudioCapture::levelChanged, this, &DictationSession::audioLevelChanged);
    connect(m_capture, &AudioCapture::error, this, &DictationSession::onCaptureError);
    connect(&m_socket, &QWebSocket::connected, this, &DictationSession::onConnected);
    connect(&m_socket, &QWebSocket::textMessageReceived, this, &DictationSession::onTextMessage);
    connect(&m_socket, &QWebSocket::errorOccurred, this, [this](QAbstractSocket::SocketError) { onSocketError(); });
    connect(&m_socket, &QWebSocket::disconnected, this, &DictationSession::onDisconnected);

    m_pingTimer.setInterval(Kivi::kTimings.dictation.ping);
    connect(&m_pingTimer, &QTimer::timeout, this, &DictationSession::sendPing);

    m_finalTimer.setSingleShot(true);
    connect(&m_finalTimer, &QTimer::timeout, this, &DictationSession::onFinalTimeout);

    m_connectTimer.setSingleShot(true);
    connect(&m_connectTimer, &QTimer::timeout, this, [this] {
        handleLinkLoss(QStringLiteral("CONNECT_TIMEOUT"), tr("Kivi took too long to connect."));
    });

    m_ackTimer.setSingleShot(true);
    connect(&m_ackTimer, &QTimer::timeout, this, [this] {
        handleLinkLoss(QStringLiteral("ACK_TIMEOUT"), tr("Kivi did not acknowledge the connection."));
    });

    m_readyTimer.setSingleShot(true);
    connect(&m_readyTimer, &QTimer::timeout, this, [this] {
        handleLinkLoss(QStringLiteral("READY_TIMEOUT"), tr("Kivi did not confirm the audio session."));
    });

    m_pongTimer.setSingleShot(true);
    connect(&m_pongTimer, &QTimer::timeout, this, &DictationSession::onPongTimeout);

    m_authRefreshTimer.setSingleShot(false);
    connect(&m_authRefreshTimer, &QTimer::timeout, this, &DictationSession::sendAuthRefresh);

    m_authAckTimer.setSingleShot(true);
    connect(&m_authAckTimer, &QTimer::timeout, this, [this] {
        fail(QStringLiteral("AUTH_REFRESH_TIMEOUT"),
             tr("Kivi did not confirm your session refresh. Sign in again."));
    });

    m_reconnectTimer.setSingleShot(true);
    connect(&m_reconnectTimer, &QTimer::timeout, this, &DictationSession::openSocket);

    m_lateFinalTimer.setSingleShot(true);
    connect(&m_lateFinalTimer, &QTimer::timeout, this, &DictationSession::pollLateFinal);
}

DictationSession::~DictationSession() {
    m_cancelled = true;
    stopTimers();
    m_socket.disconnect(this);
    if (m_socket.state() != QAbstractSocket::UnconnectedState)
        m_socket.abort();
    if (m_capture) {
        m_capture->disconnect(this);
        m_capture->stop();
    }
}

bool DictationSession::isActive() const {
    return m_state == State::Connecting || m_state == State::Listening || m_state == State::Finishing
           || m_state == State::AwaitingFinal;
}

qint64 DictationSession::elapsedMs() const {
    return m_clock.isValid() ? m_clock.elapsed() : 0;
}

QByteArray DictationSession::recordedPcm() const {
    return m_addressed ? m_addressed->pcm() : QByteArray();
}

void DictationSession::start() {
    if (m_state != State::Idle)
        return;
    if (!m_config.replayTakeId.isEmpty()) {
        const QUuid replay = QUuid::fromString(m_config.replayTakeId);
        m_takeId = replay.isNull() ? QUuid::createUuid() : replay;
    } else {
        m_takeId = QUuid::createUuid();
    }
    m_takeIdText = m_takeId.toString(QUuid::WithoutBraces).toLower();
    m_sessionId = QUuid::createUuid().toString(QUuid::WithoutBraces).toLower();
    m_traceId = Kivi::randomHex(16);
    m_traceparent = Kivi::traceparentFor(m_traceId);
    m_addressed = std::make_unique<Kivi::AddressedTake>(m_takeId);

    m_state = State::Connecting;
    m_phase = QStringLiteral("connecting");
    emit phaseChanged(m_phase);
    m_clock.start();

    if (!m_config.replayPcm.isEmpty()) {
        m_addressed->append(m_config.replayPcm);
        m_stopRequested = true;
        finishTake();
        openSocket();
        return;
    }
    m_capture->start(m_config.inputDevice);
    openSocket();
}

void DictationSession::openSocket() {
    if (m_cancelled || m_state == State::Done || m_state == State::Failed || m_state == State::Idle)
        return;
    stopSocketTimers();
    m_socket.abort();
    m_lossPending = false;
    m_ackReceived = false;
    m_contextSent = false;
    m_ready = false;
    m_audioComplete = false;
    m_audioResends = 0;
    m_eosSent = false;
    m_pongMisses = 0;
    m_pending.clear();
    m_pendingFrames = 0;
    m_generation = m_addressed->nextSocketGeneration();

    QNetworkRequest request{QUrl(m_config.wsUrl)};
    request.setRawHeader("Authorization", QByteArray("Bearer ") + m_config.bearer.toUtf8());
    request.setRawHeader("X-Client-Platform", m_config.platform.toUtf8());
    request.setRawHeader("X-Client-Version", m_config.version.toUtf8());
    if (!m_config.build.isEmpty())
        request.setRawHeader("X-Client-Build", m_config.build.toUtf8());
    const QString timezone = m_config.timezone.isEmpty() ? QString::fromLatin1(QTimeZone::systemTimeZoneId())
                                                        : m_config.timezone;
    request.setRawHeader("X-Client-Timezone", timezone.toUtf8());
    request.setRawHeader("User-Agent", QByteArray("Kivi/") + m_config.version.toUtf8());
    m_socket.open(request);
    m_connectTimer.start(Kivi::kTimings.dictation.connect);
}

void DictationSession::onConnected() {
    if (!isActive() || m_cancelled)
        return;
    m_connectTimer.stop();
    m_ackTimer.start(Kivi::kTimings.dictation.ack);
}

void DictationSession::stop() {
    if (!isActive() || m_stopRequested)
        return;
    m_stopRequested = true;
    m_state = State::Finishing;
    if (m_phase != QLatin1String("finishing")) {
        m_phase = QStringLiteral("finishing");
        emit phaseChanged(m_phase);
    }
    if (m_capture)
        m_capture->stop();
    finishTake();
    if (!m_finalTimer.isActive())
        m_finalTimer.start(Kivi::kTimings.dictation.final);
    if (m_ready && m_contextSent)
        sendEos();
}

void DictationSession::cancel(const QString &reason) {
    if (!isActive())
        return;
    m_cancelled = true;
    m_lateFinalActive = false;
    m_state = State::Done;
    m_phase = QStringLiteral("idle");
    stopTimers();
    if (m_socket.state() == QAbstractSocket::ConnectedState) {
        QJsonObject object{{QStringLiteral("type"), QStringLiteral("cancel")}};
        if (!reason.isEmpty())
            object.insert(QStringLiteral("reason"), reason);
        sendJson(object);
        m_socket.close(QWebSocketProtocol::CloseCodeNormal, QStringLiteral("cancelled"));
    } else {
        m_socket.disconnect(this);
        m_socket.abort();
    }
    if (m_capture)
        m_capture->stop();
    emitFinishedOnce();
}

void DictationSession::onTextMessage(const QString &text) {
    const QJsonDocument document = QJsonDocument::fromJson(text.toUtf8());
    if (!document.isObject())
        return;
    const Kivi::ServerMessage message = Kivi::parseServerMessage(document.object());
    switch (message.kind) {
    case Kivi::ServerMessage::Kind::Ack:
        handleAck(message);
        break;
    case Kivi::ServerMessage::Kind::Ready:
        handleReady(message);
        break;
    case Kivi::ServerMessage::Kind::Interim:
        if (!message.text.isEmpty() && isActive()) {
            m_partialText = message.text;
            emit partialReceived(message.text);
        }
        break;
    case Kivi::ServerMessage::Kind::EosAck:
    case Kivi::ServerMessage::Kind::FormattingProgress:
        if (message.expectedFormatMs > 0) {
            m_finalTimer.start(qBound(Kivi::kTimings.dictation.formatMin,
                                       static_cast<int>(message.expectedFormatMs) + Kivi::kTimings.dictation.formatSlack,
                                       Kivi::kTimings.dictation.formatMax));
        } else if (m_eosSent && !m_finalTimer.isActive()) {
            m_finalTimer.start(Kivi::kTimings.dictation.final);
        }
        break;
    case Kivi::ServerMessage::Kind::AudioIncomplete:
        handleAudioIncomplete(message);
        break;
    case Kivi::ServerMessage::Kind::AudioComplete: {
        if (!m_eosSent || !m_addressed)
            break;
        const QString expectedDigest = QString::fromLatin1(m_addressed->pcmSha256());
        const bool matches = message.socketGeneration == m_generation
                             && message.frameCount == m_addressed->frameCount()
                             && message.hasPcmSha256
                             && message.pcmSha256.compare(expectedDigest, Qt::CaseInsensitive) == 0;
        if (!matches) {
            fail(QStringLiteral("AUDIO_COMPLETE_MISMATCH"),
                 tr("Kivi's audio receipt did not match the recording."));
            break;
        }
        m_audioComplete = true;
        m_finalTimer.start(Kivi::kTimings.dictation.final);
        break;
    }
    case Kivi::ServerMessage::Kind::Final: {
        if (!m_addressed)
            break;
        if (!m_audioComplete) {
            fail(QStringLiteral("FINAL_BEFORE_AUDIO_COMPLETE"),
                 tr("Kivi finished before confirming the recording."));
            break;
        }
        if (m_finishedEmitted || m_cancelled)
            break;
        QString raw = message.rawTranscript;
        if (raw.isEmpty() && !message.rawSegments.isEmpty())
            raw = message.rawSegments.join(QStringLiteral(" "));
        if (raw.isEmpty())
            raw = m_partialText;
        m_state = State::Done;
        m_phase = QStringLiteral("idle");
        stopTimers();
        if (m_capture)
            m_capture->stop();
        emit finalReceived(message.formattedText, raw, message.resolvedPersona, message.resolvedPreset,
                           message.outputSuspect, message.formattingDegraded);
        m_socket.disconnect(this);
        m_socket.close(QWebSocketProtocol::CloseCodeNormal, QStringLiteral("done"));
        emitFinishedOnce();
        break;
    }
    case Kivi::ServerMessage::Kind::Error:
        fail(message.errorCode.isEmpty() ? QStringLiteral("ERROR") : message.errorCode,
             message.errorMessage.isEmpty() ? tr("Kivi reported an error.") : message.errorMessage);
        break;
    case Kivi::ServerMessage::Kind::Pong:
        m_pongMisses = 0;
        m_pongTimer.stop();
        break;
    case Kivi::ServerMessage::Kind::AuthRefreshAck:
        m_authAckTimer.stop();
        if (message.hasOk && !message.ok) {
            fail(QStringLiteral("UNAUTHORIZED"),
                 tr("Your Sarvam session expired. Sign in again."));
        }
        break;
    case Kivi::ServerMessage::Kind::AudioAck:
        if (m_addressed && message.socketGeneration == m_generation
            && !message.missingRanges.isEmpty() && m_audioResends < kMaxAudioResends) {
            ++m_audioResends;
            const qint64 frameCount = m_addressed->frameCount();
            for (auto range : message.missingRanges) {
                const qint64 first = qBound<qint64>(0, range.first, frameCount - 1);
                const qint64 last = qBound<qint64>(first, range.second, frameCount - 1);
                if (first <= last)
                    sendAudioRange(first, last);
            }
        }
        break;
    case Kivi::ServerMessage::Kind::SpeechStart:
    case Kivi::ServerMessage::Kind::RouteHint:
    case Kivi::ServerMessage::Kind::EditFinal:
    case Kivi::ServerMessage::Kind::Unknown:
        break;
    }
}

void DictationSession::handleAck(const Kivi::ServerMessage &message) {
    if (m_ackReceived || !isActive())
        return;
    m_ackTimer.stop();
    m_ackReceived = true;
    if (!message.sessionId.isEmpty())
        m_sessionId = message.sessionId;
    if (!message.audioProtocols.contains(QStringLiteral("addressed_pcm_v1"))) {
        fail(QStringLiteral("UNSUPPORTED_AUDIO"), tr("Kivi did not offer the streaming audio protocol."));
        return;
    }
    Kivi::ContextInfo info;
    info.sessionId = m_sessionId;
    info.clientTakeId = m_takeIdText;
    info.traceId = m_traceId;
    info.traceparent = m_traceparent;
    info.languageHint = m_config.languageHint;
    info.stylePreset = m_config.stylePreset;
    info.appName = m_config.appName;
    info.appClass = m_config.appClass;
    info.windowTitle = m_config.windowTitle;
    info.incognito = m_config.incognito;
    info.addressed = true;
    info.socketGeneration = m_generation;
    info.formattingEnabled = m_config.formattingEnabled;
    info.idleTimeoutSecs = m_config.idleTimeoutSecs;
    sendJson(Kivi::buildContextJson(info));
    m_contextSent = true;
    m_readyTimer.start(Kivi::kTimings.dictation.ready);
    m_pingTimer.start();
    m_authRefreshTimer.start(Kivi::kTimings.dictation.authRefresh);
    m_pongMisses = 0;
    m_pongTimer.stop();
}

void DictationSession::handleReady(const Kivi::ServerMessage &message) {
    if (!isActive())
        return;
    if (!m_ackReceived || !m_contextSent) {
        fail(QStringLiteral("PROTOCOL_ERROR"), tr("Kivi sent an unexpected ready message."));
        return;
    }
    m_readyTimer.stop();
    if (message.audioProtocol != QLatin1String("addressed_pcm_v1") || message.socketGeneration != m_generation
        || message.replayFromSequence != 0) {
        fail(QStringLiteral("ADDRESSED_READY_MISMATCH"),
             tr("Kivi did not confirm the streaming audio session."));
        return;
    }
    m_ready = true;
    m_everReady = true;
    m_reconnectAttempts = 0;
    m_lossPending = false;
    if (m_state == State::Connecting) {
        m_state = State::Listening;
        m_phase = QStringLiteral("listening");
        emit phaseChanged(m_phase);
    }
    // A fresh/reconnecting socket starts from sequence 0; replay the whole
    // take so the server can rebuild the addressed stream deterministically.
    m_pending = m_addressed->replayChunks(0);
    m_pendingFrames = 0;
    for (const Kivi::AddressedTake::Chunk &chunk : m_pending)
        m_pendingFrames += static_cast<int>(chunk.pcm.size() / Kivi::kFrameBytes);
    flushPending();
    if (m_stopRequested && m_takeFinished)
        sendEos();
}

void DictationSession::handleAudioIncomplete(const Kivi::ServerMessage &message) {
    if (!m_addressed || !isActive())
        return;
    if (!m_eosSent) {
        fail(QStringLiteral("AUDIO_INCOMPLETE"), tr("Kivi did not receive all of the audio."));
        return;
    }
    if (message.socketGeneration != m_generation)
        return;
    if (m_audioResends >= kMaxAudioResends) {
        fail(QStringLiteral("AUDIO_INCOMPLETE"), tr("Kivi did not receive all of the audio."));
        return;
    }
    const qint64 frameCount = m_addressed->frameCount();
    QList<QPair<qint64, qint64>> ranges = message.missingRanges;
    if (ranges.isEmpty()) {
        qint64 start = message.acceptedFrameCount > 0 ? message.acceptedFrameCount
                                                      : message.highestContiguousSequence + 1;
        start = qBound<qint64>(0, start, frameCount);
        if (start < frameCount)
            ranges.append(qMakePair(start, frameCount - 1));
    }
    bool sent = false;
    for (auto range : ranges) {
        const qint64 first = qBound<qint64>(0, range.first, frameCount - 1);
        const qint64 last = qBound<qint64>(first, range.second, frameCount - 1);
        if (frameCount <= 0 || first > last)
            continue;
        sendAudioRange(first, last);
        sent = true;
    }
    if (!sent) {
        fail(QStringLiteral("AUDIO_INCOMPLETE"), tr("Kivi did not receive all of the audio."));
        return;
    }
    ++m_audioResends;
    m_audioComplete = false;
    // The server asks for the manifest again after repairing an EOS upload.
    sendJson(Kivi::buildEndOfSpeechJson(m_traceId, m_config.stylePreset, m_config.languageHint,
                                       m_addressed->manifest(m_generation), true, m_screenContext));
    m_finalTimer.start(Kivi::kTimings.dictation.final);
}

void DictationSession::onAudioChunk(const QByteArray &pcm) {
    if (!m_addressed || m_cancelled || m_takeFinished || !isActive() || !m_config.replayPcm.isEmpty())
        return;
    const QList<Kivi::AddressedTake::Chunk> chunks = m_addressed->append(pcm);
    for (const Kivi::AddressedTake::Chunk &chunk : chunks) {
        if (m_ready && m_contextSent) {
            sendAudioChunk(chunk);
        } else if (m_generation <= 1) {
            m_pending.append(chunk);
            m_pendingFrames += static_cast<int>(chunk.pcm.size() / Kivi::kFrameBytes);
            if (m_pendingFrames > kMaxPendingFrames) {
                fail(QStringLiteral("AUDIO_BACKLOG"), tr("Kivi took too long to connect."));
                return;
            }
        }
    }
}

void DictationSession::onCaptureError(const QString &message) {
    fail(QStringLiteral("AUDIO_ERROR"), message);
}

void DictationSession::flushPending() {
    while (!m_pending.isEmpty() && m_ready && m_contextSent) {
        const Kivi::AddressedTake::Chunk chunk = m_pending.takeFirst();
        m_pendingFrames = qMax(0, m_pendingFrames - static_cast<int>(chunk.pcm.size() / Kivi::kFrameBytes));
        sendAudioChunk(chunk);
    }
}

void DictationSession::finishTake() {
    if (m_takeFinished || !m_addressed)
        return;
    if (m_config.screenContext && !m_config.incognito && m_config.replayPcm.isEmpty()) {
        Kivi::ScreenTarget target;
        target.pid = m_config.appPid;
        target.appClass = m_config.appClass;
        target.appName = m_config.appName;
        target.windowTitle = m_config.windowTitle;
        m_screenContext = Kivi::captureScreenContext(target, Kivi::kTimings.desktop.screenContext);
    }
    const QList<Kivi::AddressedTake::Chunk> chunks = m_addressed->finish();
    m_takeFinished = true;
    for (const Kivi::AddressedTake::Chunk &chunk : chunks) {
        if (m_ready && m_contextSent) {
            sendAudioChunk(chunk);
        } else if (m_generation <= 1) {
            m_pending.append(chunk);
            m_pendingFrames += static_cast<int>(chunk.pcm.size() / Kivi::kFrameBytes);
        }
    }
}

void DictationSession::sendEos() {
    if (m_eosSent || !m_addressed || !m_addressed->isFinished() || !m_ready || !m_contextSent)
        return;
    if (m_socket.state() != QAbstractSocket::ConnectedState)
        return;
    const QJsonObject manifest = m_addressed->manifest(m_generation);
    sendJson(Kivi::buildEndOfSpeechJson(m_traceId, m_config.stylePreset, m_config.languageHint, manifest, true,
                                       m_screenContext));
    m_eosSent = true;
    m_readyTimer.stop();
    m_state = State::AwaitingFinal;
    if (m_phase != QLatin1String("finishing")) {
        m_phase = QStringLiteral("finishing");
        emit phaseChanged(m_phase);
    }
    m_finalTimer.start(Kivi::kTimings.dictation.final);
}

void DictationSession::sendAudioChunk(const Kivi::AddressedTake::Chunk &chunk) {
    if (m_socket.state() != QAbstractSocket::ConnectedState)
        return;
    const QList<QByteArray> packets = Kivi::buildKaf1Packets(m_takeId, m_generation, chunk.firstSequence, chunk.pcm);
    for (const QByteArray &packet : packets)
        m_socket.sendBinaryMessage(packet);
}

void DictationSession::sendAudioRange(qint64 firstFrame, qint64 lastFrame) {
    if (!m_addressed || firstFrame < 0 || lastFrame < firstFrame)
        return;
    const QByteArray pcm = m_addressed->pcm();
    const qint64 totalFrames = pcm.size() / Kivi::kFrameBytes;
    if (firstFrame >= totalFrames)
        return;
    lastFrame = qMin(lastFrame, totalFrames - 1);
    Kivi::AddressedTake::Chunk chunk;
    chunk.firstSequence = static_cast<quint64>(firstFrame);
    chunk.pcm = pcm.mid(static_cast<qsizetype>(firstFrame * Kivi::kFrameBytes),
                        static_cast<qsizetype>((lastFrame - firstFrame + 1) * Kivi::kFrameBytes));
    sendAudioChunk(chunk);
}

void DictationSession::sendJson(const QJsonObject &object) {
    if (m_socket.state() != QAbstractSocket::ConnectedState)
        return;
    m_socket.sendTextMessage(QString::fromUtf8(QJsonDocument(object).toJson(QJsonDocument::Compact)));
}

void DictationSession::sendPing() {
    if (isActive() && m_socket.state() == QAbstractSocket::ConnectedState) {
        QJsonObject ping{{QStringLiteral("type"), QStringLiteral("ping")}};
        sendJson(ping);
        m_pongTimer.start(Kivi::kTimings.dictation.pong);
    }
}

void DictationSession::onPongTimeout() {
    if (!isActive() || m_cancelled)
        return;
    ++m_pongMisses;
    if (m_pongMisses >= 2) {
        handleLinkLoss(QStringLiteral("PONG_TIMEOUT"), tr("Kivi stopped answering."));
        return;
    }
    sendPing();
}

void DictationSession::onFinalTimeout() {
    if (!isActive() || m_cancelled || m_lateFinalActive)
        return;
    if (m_eosSent && !m_sessionId.isEmpty()) {
        startLateFinalLookup(QStringLiteral("FINAL_TIMEOUT"), tr("Kivi did not finish in time."));
        return;
    }
    fail(QStringLiteral("FINAL_TIMEOUT"), tr("Kivi did not finish in time."));
}

void DictationSession::sendAuthRefresh() {
    if (!isActive() || m_cancelled || m_socket.state() != QAbstractSocket::ConnectedState)
        return;
    auto proceed = [this](bool ok, const QString &bearer, const QString &error) {
        if (!isActive() || m_cancelled)
            return;
        if (!ok) {
            fail(QStringLiteral("UNAUTHORIZED"),
                 error.isEmpty() ? tr("Your Sarvam session expired. Sign in again.") : error);
            return;
        }
        if (!bearer.isEmpty())
            m_config.bearer = bearer;
        sendJson(QJsonObject{{QStringLiteral("type"), QStringLiteral("auth_refresh")},
                             {QStringLiteral("token"), m_config.bearer}});
        m_authAckTimer.start(Kivi::kTimings.dictation.authAck);
    };
    if (m_config.refreshBearer)
        m_config.refreshBearer(proceed);
    else
        proceed(true, m_config.bearer, QString());
}

void DictationSession::handleLinkLoss(const QString &code, const QString &message) {
    if (!isActive() || m_cancelled || m_lossPending)
        return;
    m_lossPending = true;
    m_lossCode = code;
    m_lossMessage = message;
    stopSocketTimers();
    m_socket.abort();
    if (m_eosSent) {
        if (!m_sessionId.isEmpty()) {
            startLateFinalLookup(code, message);
            return;
        }
        fail(code, message);
        return;
    }
    if (m_reconnectAttempts >= kMaxReconnectAttempts) {
        fail(code, message);
        return;
    }
    const int index = qBound(0, m_reconnectAttempts, kMaxReconnectAttempts - 1);
    ++m_reconnectAttempts;
    m_reconnectTimer.start(Kivi::kTimings.dictation.reconnect[index]);
}

void DictationSession::onSocketError() {
    if (!isActive() || m_cancelled || m_lossPending)
        return;
    const QString error = m_socket.errorString();
    if (error.contains(QStringLiteral("401"), Qt::CaseInsensitive)
        || error.contains(QStringLiteral("Unauthorized"), Qt::CaseInsensitive)
        || error.contains(QStringLiteral("403"), Qt::CaseInsensitive)
        || error.contains(QStringLiteral("Forbidden"), Qt::CaseInsensitive)) {
        fail(QStringLiteral("UNAUTHORIZED"), tr("Your Sarvam session was rejected. Sign in again."));
        return;
    }
    handleLinkLoss(QStringLiteral("WS_ERROR"), error.isEmpty() ? tr("Could not connect to Kivi.") : error);
}

void DictationSession::onDisconnected() {
    if (!isActive() || m_cancelled || m_lossPending)
        return;
    const QString error = m_socket.errorString();
    handleLinkLoss(QStringLiteral("CLOSED"), error.isEmpty() ? tr("Kivi closed the connection.") : error);
}

void DictationSession::startLateFinalLookup(const QString &fallbackCode, const QString &fallbackMessage) {
    if (!isActive() || m_cancelled || m_lateFinalActive)
        return;
    if (m_sessionId.isEmpty()) {
        fail(fallbackCode, fallbackMessage);
        return;
    }
    m_lossPending = true;
    m_lateFinalActive = true;
    stopSocketTimers();
    m_finalTimer.stop();
    m_reconnectTimer.stop();
    m_socket.disconnect(this);
    if (m_socket.state() != QAbstractSocket::UnconnectedState)
        m_socket.abort();
    if (m_capture)
        m_capture->stop();
    m_state = State::Finishing;
    if (m_phase != QLatin1String("finishing")) {
        m_phase = QStringLiteral("finishing");
        emit phaseChanged(m_phase);
    }
    m_lateFinalClock.restart();
    m_lateFinalTransientFailures = 0;
    scheduleLateFinalPoll(0);
}

void DictationSession::scheduleLateFinalPoll(int delayMs) {
    if (!isActive() || m_cancelled || !m_lateFinalActive)
        return;
    m_lateFinalTimer.start(qBound(0, delayMs, Kivi::kTimings.dictation.lateFinalPollMax));
}

void DictationSession::pollLateFinal() {
    if (!isActive() || m_cancelled || !m_lateFinalActive)
        return;
    if (m_lateFinalClock.isValid() && m_lateFinalClock.elapsed() >= Kivi::kTimings.dictation.lateFinalWindow) {
        fail(QStringLiteral("LATE_FINAL_TIMEOUT"), tr("Kivi could not recover the final text."));
        return;
    }
    QUrl url;
    if (!m_config.restBaseUrl.isEmpty()) {
        url = QUrl(m_config.restBaseUrl);
    } else {
        const QUrl ws(QUrl(m_config.wsUrl));
        url.setScheme(ws.scheme() == QLatin1String("wss") ? QStringLiteral("https") : QStringLiteral("http"));
        url.setHost(ws.host());
        if (ws.port() != -1)
            url.setPort(ws.port());
    }
    url.setPath(QStringLiteral("/v1/sessions/%1/final")
                    .arg(QString::fromLatin1(QUrl::toPercentEncoding(m_sessionId))));
    QNetworkRequest request(url);
    request.setRawHeader("Authorization", QByteArray("Bearer ") + m_config.bearer.toUtf8());
    request.setRawHeader("Accept", QByteArrayLiteral("application/json"));
    request.setRawHeader("User-Agent", QByteArray("Kivi/") + m_config.version.toUtf8());
    QNetworkReply *reply = m_network.get(request);
    m_lateFinalReply = reply;
    connect(reply, &QNetworkReply::finished, this, [this, reply] { handleLateFinalReply(reply); });
}

void DictationSession::handleLateFinalReply(QNetworkReply *reply) {
    if (!reply || reply != m_lateFinalReply)
        return;
    m_lateFinalReply = nullptr;
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const QByteArray body = reply->readAll();
    const QNetworkReply::NetworkError networkError = reply->error();
    reply->deleteLater();
    if (!isActive() || m_cancelled || !m_lateFinalActive)
        return;

    const QJsonDocument document = QJsonDocument::fromJson(body);
    const QJsonObject object = document.isObject() ? document.object() : QJsonObject();
    const QString state = object.value(QStringLiteral("state")).toString();
    auto retryAfter = [&object]() {
        const QJsonValue value = object.value(QStringLiteral("retry_after_ms"));
        const int delay = value.isDouble() ? static_cast<int>(value.toDouble()) : Kivi::kTimings.dictation.lateFinalPoll;
        return qBound(Kivi::kTimings.dictation.lateFinalPollMin, delay, Kivi::kTimings.dictation.lateFinalPollMax);
    };

    if (status == 200 && document.isObject()) {
        if (state == QLatin1String("completed")) {
            const QJsonValue session = object.value(QStringLiteral("session_id"));
            const QJsonValue formatted = object.value(QStringLiteral("formatted_text"));
            const QJsonValue raw = object.value(QStringLiteral("raw_transcript"));
            if (!session.isString() || !formatted.isString() || !raw.isString()) {
                fail(QStringLiteral("LATE_FINAL_INVALID"),
                     tr("Kivi's recovered answer was incomplete."));
                return;
            }
            QJsonObject finalObject = object;
            finalObject.insert(QStringLiteral("type"), QStringLiteral("final"));
            const Kivi::ServerMessage message = Kivi::parseServerMessage(finalObject);
            finishLateFinalFinal(message);
            return;
        }
        if (state == QLatin1String("in_progress") || state == QLatin1String("not_ready")) {
            scheduleLateFinalPoll(retryAfter());
            return;
        }
        fail(QStringLiteral("LATE_FINAL_UNAVAILABLE"), tr("Kivi could not recover the final text."));
        return;
    }

    if (state == QLatin1String("in_progress") || state == QLatin1String("not_ready")) {
        scheduleLateFinalPoll(retryAfter());
        return;
    }
    if (status == 401 || status == 403) {
        fail(QStringLiteral("UNAUTHORIZED"), tr("Your Sarvam session expired. Sign in again."));
        return;
    }
    const bool transient = status == 0 || status >= 500;
    if (transient) {
        ++m_lateFinalTransientFailures;
        if (m_lateFinalTransientFailures >= kLateFinalTransientLimit) {
            fail(QStringLiteral("LATE_FINAL_UNAVAILABLE"),
                 networkError == QNetworkReply::NoError ? tr("Kivi could not recover the final text.")
                                                         : tr("Could not reach Kivi to recover the final text."));
            return;
        }
        scheduleLateFinalPoll(Kivi::kTimings.dictation.lateFinalPoll * m_lateFinalTransientFailures);
        return;
    }
    fail(QStringLiteral("LATE_FINAL_UNAVAILABLE"), tr("Kivi could not recover the final text."));
}

void DictationSession::finishLateFinalFinal(const Kivi::ServerMessage &message) {
    if (m_finishedEmitted || m_cancelled)
        return;
    QString raw = message.rawTranscript;
    if (raw.isEmpty() && !message.rawSegments.isEmpty())
        raw = message.rawSegments.join(QStringLiteral(" "));
    if (raw.isEmpty())
        raw = m_partialText;
    m_state = State::Done;
    m_phase = QStringLiteral("idle");
    stopTimers();
    emit finalReceived(message.formattedText, raw, message.resolvedPersona, message.resolvedPreset,
                       message.outputSuspect, message.formattingDegraded);
    emitFinishedOnce();
}

void DictationSession::fail(const QString &code, const QString &message) {
    if (m_state == State::Failed || m_state == State::Done || m_state == State::Idle || m_cancelled)
        return;
    m_state = State::Failed;
    m_phase = QStringLiteral("idle");
    m_errorCode = code;
    m_errorMessage = message;
    stopTimers();
    m_socket.disconnect(this);
    if (m_socket.state() != QAbstractSocket::UnconnectedState)
        m_socket.abort();
    if (m_capture)
        m_capture->stop();
    emit failed(code, message);
    emitFinishedOnce();
}

void DictationSession::emitFinishedOnce() {
    if (m_finishedEmitted)
        return;
    m_finishedEmitted = true;
    emit finished();
}

void DictationSession::stopSocketTimers() {
    m_connectTimer.stop();
    m_ackTimer.stop();
    m_readyTimer.stop();
    m_pingTimer.stop();
    m_pongTimer.stop();
    m_authRefreshTimer.stop();
    m_authAckTimer.stop();
    m_reconnectTimer.stop();
}

void DictationSession::stopTimers() {
    stopSocketTimers();
    m_finalTimer.stop();
    m_lateFinalTimer.stop();
    m_lateFinalActive = false;
    if (m_lateFinalReply) {
        m_lateFinalReply->disconnect(this);
        m_lateFinalReply->abort();
        m_lateFinalReply->deleteLater();
        m_lateFinalReply = nullptr;
    }
}
