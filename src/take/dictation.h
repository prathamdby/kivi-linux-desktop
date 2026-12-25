#pragma once

#include "take/protocol.h"
#include "core/endpoints.h"

#include <QElapsedTimer>
#include <QList>
#include <QNetworkAccessManager>
#include <QObject>
#include <QPointer>
#include <QTimer>
#include <QWebSocket>
#include <functional>
#include <memory>

class AudioCapture;
class QNetworkReply;

struct DictationConfig {
    QString wsUrl = Kivi::kEndpoints.dictation;
    // Optional override for REST recovery (tests); defaults to the wsUrl host.
    QString restBaseUrl;
    QString bearer;
    QString platform = QString::fromLatin1(Kivi::kClientPlatform);
    QString version = QString::fromLatin1(Kivi::kClientVersion);
    QString build = QString::fromLatin1(Kivi::kClientBuild);
    QString timezone;
    QString languageHint;
    QString stylePreset;
    QString appName;
    QString appClass;
    QString windowTitle;
    QString inputDevice;
    qint64 appPid = 0;
    bool screenContext = false;
    bool incognito = false;
    bool formattingEnabled = true;
    int idleTimeoutSecs = 180;

    // Retained-audio retry: replay PCM with the original client take id.
    QByteArray replayPcm;
    QString replayTakeId;

    // Refreshes the bearer before sending auth_refresh (long sessions).
    std::function<void(std::function<void(bool, const QString &, const QString &)>)> refreshBearer;
};

// One push-to-talk take: microphone PCM → addressed KAF1 audio over the Kivi
// WebSocket → final formatted text. Reconnects replay the whole take under a
// new socket generation, and an EOS without a final falls back to the REST
// late-final endpoint instead of dropping the user's recording.
class DictationSession : public QObject {
    Q_OBJECT

public:
    explicit DictationSession(const DictationConfig &config, AudioCapture *capture = nullptr,
                              QObject *parent = nullptr);
    ~DictationSession() override;

    void start();
    void stop();
    void cancel(const QString &reason = QString());

    bool isActive() const;
    QString phase() const { return m_phase; }
    QString takeId() const { return m_takeIdText; }
    QString partialText() const { return m_partialText; }
    qint64 elapsedMs() const;
    QString errorCode() const { return m_errorCode; }
    QString errorMessage() const { return m_errorMessage; }
    QByteArray recordedPcm() const;
    bool lateFinalPending() const { return m_lateFinalActive; }

signals:
    void phaseChanged(const QString &phase);
    void partialReceived(const QString &text);
    void finalReceived(const QString &formatted, const QString &raw, const QString &resolvedPersona,
                       const QString &resolvedPreset, bool outputSuspect, bool formattingDegraded);
    void audioLevelChanged(double level);
    void failed(const QString &code, const QString &message);
    void finished();

private:
    enum class State { Idle, Connecting, Listening, Finishing, AwaitingFinal, Done, Failed };

    void onConnected();
    void onTextMessage(const QString &text);
    void onSocketError();
    void onDisconnected();
    void onAudioChunk(const QByteArray &pcm);
    void onCaptureError(const QString &message);
    void handleAck(const Kivi::ServerMessage &message);
    void handleReady(const Kivi::ServerMessage &message);
    void handleAudioIncomplete(const Kivi::ServerMessage &message);
    void sendAudioChunk(const Kivi::AddressedTake::Chunk &chunk);
    void sendAudioRange(qint64 firstFrame, qint64 lastFrame);
    void flushPending();
    void finishTake();
    void sendEos();
    void sendJson(const QJsonObject &object);
    void sendPing();
    void onPongTimeout();
    void onFinalTimeout();
    void sendAuthRefresh();
    void openSocket();
    void handleLinkLoss(const QString &code, const QString &message);
    void startLateFinalLookup(const QString &fallbackCode, const QString &fallbackMessage);
    void scheduleLateFinalPoll(int delayMs);
    void pollLateFinal();
    void handleLateFinalReply(QNetworkReply *reply);
    void finishLateFinalFinal(const Kivi::ServerMessage &message);
    void fail(const QString &code, const QString &message);
    void emitFinishedOnce();
    void stopSocketTimers();
    void stopTimers();

    DictationConfig m_config;
    AudioCapture *m_capture = nullptr;
    std::unique_ptr<Kivi::AddressedTake> m_addressed;
    QWebSocket m_socket;
    QTimer m_pingTimer;
    QTimer m_finalTimer;
    QTimer m_connectTimer;
    QTimer m_ackTimer;
    QTimer m_readyTimer;
    QTimer m_pongTimer;
    QTimer m_authRefreshTimer;
    QTimer m_authAckTimer;
    QTimer m_reconnectTimer;
    QTimer m_lateFinalTimer;
    QNetworkAccessManager m_network;
    QPointer<QNetworkReply> m_lateFinalReply;
    QElapsedTimer m_clock;
    QElapsedTimer m_lateFinalClock;

    State m_state = State::Idle;
    QString m_phase = QStringLiteral("idle");
    QUuid m_takeId;
    QString m_takeIdText;
    QString m_sessionId;
    QString m_traceId;
    QString m_traceparent;
    quint32 m_generation = 0;
    bool m_ackReceived = false;
    bool m_contextSent = false;
    bool m_ready = false;
    bool m_stopRequested = false;
    bool m_takeFinished = false;
    bool m_eosSent = false;
    bool m_audioComplete = false;
    bool m_cancelled = false;
    bool m_finishedEmitted = false;
    bool m_lossPending = false;
    bool m_everReady = false;
    bool m_lateFinalActive = false;
    int m_pongMisses = 0;
    int m_reconnectAttempts = 0;
    int m_audioResends = 0;
    int m_lateFinalTransientFailures = 0;
    QString m_lossCode;
    QString m_lossMessage;
    QList<Kivi::AddressedTake::Chunk> m_pending;
    int m_pendingFrames = 0;
    Kivi::ScreenContext m_screenContext;
    QString m_partialText;
    QString m_errorCode;
    QString m_errorMessage;
};
