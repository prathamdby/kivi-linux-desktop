#pragma once

#include "core/endpoints.h"
#include "take/late_final.h"
#include "take/server_link.h"
#include "take/session.h"
#include "take/wire.h"

#include <QElapsedTimer>
#include <QTimer>

class AudioCapture;

namespace kivi::take {

// Streams the microphone, or a saved recording, to the dictation service. A lost
// connection is replaced and gets the whole take again; once the speech has
// ended, the text is looked up over REST instead.
class DictationSession : public Session {
    Q_OBJECT

public:
    // `capture` may be null for a replay.
    DictationSession(SessionConfig config, const Kivi::Endpoints &endpoints, const Kivi::Timings &timings,
                     std::unique_ptr<AudioCapture> capture);
    ~DictationSession() override;

    QString takeId() const override { return idText(m_takeId); }
    void start() override;
    void stopCapture() override;
    void finish(const Kivi::ScreenContext &screen) override;
    void cancel(const QString &reason) override;
    QByteArray pcm() const override { return m_audio.pcm(); }
    qint64 elapsedMs() const override { return m_clock.isValid() ? m_clock.elapsed() : 0; }

private:
    void connectToServer();
    void onCaptured(const QByteArray &pcm);
    void onReady();
    void onLost(const QString &code, const Message &why);
    void onMessage(const ServerMessage &message);
    void onAudioAck(const ServerMessage &message);
    void onAudioIncomplete(const ServerMessage &message);
    void onAudioComplete(const ServerMessage &message);
    void onFinal(const ServerMessage &message);
    void sendNewAudio();
    bool sendAudio(const QList<FrameRange> &ranges);
    void sendEndOfSpeech();
    void lookUpFinal();
    void complete(const ServerMessage &message);
    void fail(const QString &code, const Message &why);
    void end();

    SessionConfig m_config;
    const Kivi::Endpoints &m_endpoints;
    const Kivi::Timings &m_timings;
    std::unique_ptr<AudioCapture> m_capture;
    std::unique_ptr<ServerLink> m_link;
    std::unique_ptr<LateFinal> m_lateFinal;
    QTimer m_reconnectTimer;
    QTimer m_finalTimer;
    QElapsedTimer m_clock;

    QUuid m_takeId;
    QString m_sessionId;
    QString m_traceId;
    QString m_traceparent;
    TakeAudio m_audio;
    Kivi::ScreenContext m_screen;
    QString m_partial;
    quint32 m_generation = 0;
    int m_reconnects = 0;
    bool m_wasReady = false;
    bool m_ended = false;

    // What the server on the current link has.
    struct {
        qint64 sentFrames = 0;
        int resends = 0;
        bool endOfSpeechSent = false;
        bool audioComplete = false;
    } m_upload;
};

} // namespace kivi::take
