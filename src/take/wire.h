#pragma once

#include "core/screen_context.h"

#include <QByteArray>
#include <QCryptographicHash>
#include <QJsonObject>
#include <QList>
#include <QString>
#include <QStringList>
#include <QUuid>

// What goes over the dictation socket: 20 ms audio frames in KAF1 packets, and
// the JSON messages around them.
namespace kivi::take {

inline constexpr int kSampleRate = 16000;
inline constexpr int kFrameBytes = 640; // 20 ms of 16 kHz mono PCM16
inline constexpr int kMaxFramesPerPacket = 256;
inline constexpr char kAudioProtocol[] = "addressed_pcm_v1";
// The shipped Windows client identifies itself with these values. The hosted
// service is built for that client, so the Linux client presents the same
// identity until Sarvam offers a documented desktop protocol.
inline constexpr char kClientPlatform[] = "windows";
inline constexpr char kClientVersion[] = "1.9.9";
inline constexpr char kClientBuild[] = "f3b93a688b94";

QString idText(const QUuid &id);
QString randomHex(int bytes);
QString traceparentFor(const QString &traceId);

struct FrameRange {
    qint64 first = 0;
    qint64 count = 0;
};

// Everything one take recorded, cut into whole frames, with the checksum the
// service verifies the upload against.
class TakeAudio {
public:
    // Both return the frames that became whole. finish() pads the last one, and
    // makes one silent frame when nothing was recorded.
    FrameRange append(const QByteArray &capture);
    FrameRange finish();

    bool isFinished() const { return m_finished; }
    qint64 frameCount() const { return m_pcm.size() / kFrameBytes; }
    QByteArray pcm() const { return m_pcm; }
    QByteArray pcm(FrameRange range) const;
    QByteArray sha256() const { return m_sha256; }
    QJsonObject manifest(quint32 socketGeneration) const;

private:
    FrameRange take(const QByteArray &frames);

    QByteArray m_partialFrame;
    QByteArray m_pcm;
    QCryptographicHash m_hash{QCryptographicHash::Sha256};
    QByteArray m_sha256;
    bool m_finished = false;
};

// Empty when `pcm` is not a whole number of frames.
QList<QByteArray> audioPackets(const QUuid &takeId, quint32 socketGeneration, qint64 firstFrame,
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
    bool incognito = false;
    bool formatting = true;
    quint32 socketGeneration = 1;
    int idleTimeoutSecs = 0;
};

QJsonObject contextMessage(const ContextInfo &info);
QJsonObject endOfSpeechMessage(const QString &traceId, const QString &stylePreset, const QString &languageHint,
                               const QJsonObject &audioManifest, const ScreenContext &screen);

struct ServerMessage {
    enum class Kind {
        Other,
        Ack,
        Ready,
        AudioAck,
        AudioIncomplete,
        AudioComplete,
        Interim,
        FormattingProgress, // eos_ack too: both say how long formatting should take
        Final,
        Error,
        Pong,
        AuthRefreshAck,
    };

    Kind kind = Kind::Other;
    QString sessionId;
    QStringList audioProtocols;
    QString audioProtocol;
    quint32 socketGeneration = 0;
    qint64 replayFromSequence = 0;
    qint64 highestContiguousSequence = 0;
    qint64 acceptedFrameCount = 0;
    qint64 frameCount = 0;
    QList<FrameRange> missing;
    QString pcmSha256;
    QString text;
    double expectedFormatMs = 0;
    bool refused = false; // auth_refresh_ack
    QString errorCode;
    QString errorMessage;
    QString formattedText;
    QString rawTranscript;
    QStringList rawSegments;
    QString resolvedPersona;
    QString resolvedPreset;
    QString clientTakeId;
    bool outputSuspect = false;
    bool formattingDegraded = false;
    // The server said outright that the text is neither suspect nor degraded.
    bool declaredClean = false;
};

ServerMessage parseServerMessage(const QJsonObject &object);

// True only when both verdicts are present and false.
bool declaredClean(const QJsonObject &reply);

} // namespace kivi::take
