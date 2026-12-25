#pragma once

#include "core/ports.h"
#include "store/history.h"
#include "store/settings.h"
#include "take/commands.h"
#include "take/retry_sources.h"
#include "take/session.h"
#include "take/voice_send.h"

#include <QObject>

#include <memory>
#include <optional>

class SettingsStore;

namespace kivi::take {

// Everything a take needs to know, fixed when it is created.
struct Spec {
    Kind kind = Kind::Dictation;
    AccountScope scope;
    Settings settings;
    std::optional<FocusedWindow> editTarget; // the window `selection` was read from
    QString selection;                       // the text to edit
    RetrySource retry;
};

// What a take came to. The controller stores and shows it.
struct Outcome {
    QString status;                // the last take's status: "complete", "rawOnly", "failed" or none
    TakeRecord record;             // its id is empty when the take never reached the service
    bool saveRecord = false;
    bool hasText = false;          // `text` and `raw` become the last dictation
    QString text;
    QString raw;
    QByteArray recording;          // audio to keep for a retry
    QString failureCode;
    Message error;
    Message warning;
    std::optional<Delivery> delivery;
    bool reachedService = false;   // words may have been counted
};

// One take from start to end. It owns its session and everything it is waiting
// for, so once it is closed or destroyed nothing late can act.
class Take : public QObject {
    Q_OBJECT

public:
    struct Services {
        AccountPort &account;
        DesktopPort &desktop;
        const SettingsStore &settings;
        const Kivi::Timings &timings;
        const SessionFactory &makeSession;
    };

    Take(Spec spec, Services services, QObject *parent = nullptr);
    ~Take() override;

    void start();
    void endSpeech(); // in Connecting or Listening
    // Ends the take without an outcome. The reason goes to the service.
    void close(const QString &reason);

    const Spec &spec() const { return m_spec; }
    Slot slot() const { return {m_spec.kind, m_stage}; }
    QString id() const { return m_id; } // empty until the session exists
    QString partialText() const { return m_partial; }

signals:
    void stageChanged();
    void partial();
    void level(double value);
    void finished(const kivi::take::Outcome &outcome); // at most once

private:
    void onAuthorized();
    void openSession();
    SessionConfig sessionConfig() const;
    void prepareVoiceSend();
    void setStage(Stage stage);
    void onPartial(const QString &text);
    void onTranscript(const Transcript &transcript);
    void onFailure(const Failure &failure);
    void finishDictation(const Transcript &transcript);
    void keepRawText(const Transcript &transcript);
    void requestEdit(const QString &instruction);
    void finishEdit(const QString &instruction, const QJsonObject &reply);
    void requestFormatting();
    void finishFormatting(const QString &preset, const QJsonObject &reply);
    TakeRecord newRecord(const QString &status) const;
    bool isPrivate() const;
    void refuse(const Message &error);
    void finish(const Outcome &outcome);

    const Spec m_spec;
    const Services m_services;
    Stage m_stage = Stage::Authorizing;
    // Every callback handed out is bound to this; dropping it drops them all.
    std::unique_ptr<QObject> m_waiting = std::make_unique<QObject>();
    std::unique_ptr<Session> m_session;
    QString m_id;
    QString m_bearer;
    bool m_hasBearer = false;
    bool m_hasWindow = false; // and what voice send has to know about it
    std::optional<FocusedWindow> m_window;
    bool m_windowIsKivi = false;
    QString m_appName;
    QString m_appClass;
    VoiceSend m_voiceSend;
    QString m_partial;
    qint64 m_durationMs = 0;
};

} // namespace kivi::take
