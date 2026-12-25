#pragma once

#include <QByteArray>
#include <QCryptographicHash>
#include <QJsonObject>
#include <QList>
#include <QPair>
#include <QString>
#include <QStringList>
#include <QUuid>

#include "desktop/screencontext.h"

namespace Kivi {

inline constexpr int kSampleRate = 16000;
inline constexpr int kFrameBytes = 640; // 20 ms of 16 kHz mono PCM16
inline constexpr int kMaxFramesPerPacket = 256;
inline constexpr char kDefaultWsUrl[] = "wss://kivi.sarvam.ai/v1/dictate/stream";
// The shipped Windows client identifies itself with these values. The hosted
// service is built for that client, so the Linux client presents the same
// identity until Sarvam offers a documented desktop protocol.
inline constexpr char kClientPlatform[] = "windows";
inline constexpr char kClientVersion[] = "1.9.9";
inline constexpr char kClientBuild[] = "f3b93a688b94";

QString randomHex(int bytes);
QString traceparentFor(const QString &traceId);

// One take's PCM stream, sliced into 20 ms frames, with KAF1 packets and the
// manifest the service uses to verify the upload.
class AddressedTake {
public:
    struct Chunk {
        quint64 firstSequence = 0;
        QByteArray pcm; // whole 640-byte frames
    };

    explicit AddressedTake(const QUuid &takeId);

    QUuid takeId() const { return m_takeId; }
    QString takeIdText() const;
    quint32 nextSocketGeneration();

    // Accepts arbitrary PCM bytes; returns whole frames that are ready to send.
    QList<Chunk> append(const QByteArray &capture);
    // Pads a trailing partial frame (or an empty take) and finishes the hash.
    QList<Chunk> finish();

    bool isFinished() const { return m_finished; }
    qint64 frameCount() const { return m_nextSequence; }
    QByteArray pcmSha256() const { return m_digest; }
    QJsonObject manifest(quint32 generation) const;

    // Complete whole frames recorded so far (finished/padded once finish() ran).
    QByteArray pcm() const { return m_pcm; }
    // Rebuilds chunks starting at an absolute frame sequence, for replay after
    // a reconnect or from retained audio.
    QList<Chunk> replayChunks(qint64 fromFrame) const;

private:
    QUuid m_takeId;
    QByteArray m_partial;
    QByteArray m_pcm;
    qint64 m_nextSequence = 0;
    quint32 m_generations = 0;
    QCryptographicHash m_hash;
    QByteArray m_digest;
    bool m_finished = false;
};

QByteArray buildKaf1Packet(const QUuid &takeId, quint32 generation, quint64 firstSequence, const QByteArray &pcm);
QList<QByteArray> buildKaf1Packets(const QUuid &takeId, quint32 generation, quint64 firstSequence,
                                   const QByteArray &pcm);

struct ContextInfo {
    QString sessionId;
    QString clientTakeId;
    QString traceId;
    QString traceparent;
    QString languageHint;
    QString stylePreset;
    QString appName;
    QString appClass;
    QString windowTitle;
    QString transcriptionMode = QStringLiteral("codemix");
    bool incognito = false;
    bool formattingEnabled = true;
    bool addressed = true;
    quint32 socketGeneration = 1;
    int idleTimeoutSecs = 0;
};

QJsonObject buildContextJson(const ContextInfo &info);
QJsonObject buildEndOfSpeechJson(const QString &traceId, const QString &stylePreset, const QString &languageHint,
                                 const QJsonObject &audioManifest, bool hasManifest,
                                 const ScreenContext &screenContext = ScreenContext());

struct ServerMessage {
    enum class Kind {
        Unknown,
        Ack,
        Ready,
        AudioAck,
        AudioIncomplete,
        AudioComplete,
        SpeechStart,
        Interim,
        RouteHint,
        EosAck,
        FormattingProgress,
        Final,
        EditFinal,
        Error,
        Pong,
        AuthRefreshAck,
    };

    Kind kind = Kind::Unknown;
    QString rawType;
    QString sessionId;
    QStringList audioProtocols;
    QString audioProtocol;
    quint32 socketGeneration = 0;
    bool hasSocketGeneration = false;
    qint64 replayFromSequence = 0;
    qint64 highestContiguousSequence = 0;
    qint64 acceptedFrameCount = 0;
    qint64 frameCount = 0;
    QList<QPair<qint64, qint64>> missingRanges;
    QString pcmSha256;
    bool hasPcmSha256 = false;
    QString text;
    int segmentIdx = 0;
    bool isFinal = true;
    qint64 rawWords = 0;
    double expectedFormatMs = 0;
    double elapsedMs = 0;
    bool ok = false;
    bool hasOk = false;
    QString errorCode;
    QString errorMessage;
    QString formattedText;
    QString rawTranscript;
    QString detectedLanguage;
    QString route;
    QString resolvedPersona;
    QString resolvedPreset;
    QString contentKind;
    QStringList rawSegments;
    bool outputSuspect = false;
    bool formattingDegraded = false;
    bool rootOutputSuspectPresent = false;
    bool rootOutputSuspectValue = false;
    bool rootFormattingDegradedPresent = false;
    bool rootFormattingDegradedValue = false;
    bool serverDurable = false;
    QString clientTakeId;
    // True only when both top-level recovery verdicts are explicitly false.
    bool recoveryClean() const {
        return !outputSuspect && !formattingDegraded && rootOutputSuspectPresent
               && !rootOutputSuspectValue && rootFormattingDegradedPresent
               && !rootFormattingDegradedValue;
    }
};

ServerMessage parseServerMessage(const QJsonObject &object);

} // namespace Kivi
