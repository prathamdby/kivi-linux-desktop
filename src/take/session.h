#pragma once

#include "core/ports.h"

#include <QByteArray>
#include <QObject>
#include <QString>

#include <functional>
#include <memory>
#include <optional>

namespace Kivi {
struct Endpoints;
struct Timings;
}

namespace kivi::take {

// A saved recording to send again under its first take ID.
struct Replay {
    QString takeId;
    QByteArray pcm;
};

struct SessionConfig {
    QString bearer;
    QString languageHint;
    QString stylePreset;
    QString appName;
    QString appClass;
    QString windowTitle;
    QString inputDevice;
    bool incognito = false;
    bool formatting = true;
    int idleTimeoutSecs = 0;
    std::optional<Replay> replay; // instead of the microphone
    std::function<void(QObject *context, BearerCallback)> refreshBearer;
};

struct Transcript {
    QString formatted;
    QString raw;
    QString resolvedPreset;
    bool outputSuspect = false;
    bool formattingDegraded = false;
};

struct Failure {
    QString code;
    Message message;
};

// One recording on its way through the dictation service. It ends with one
// completed() or failed(), or with cancel(). Destroying it stops everything.
class Session : public QObject {
    Q_OBJECT

public:
    using QObject::QObject;

    virtual QString takeId() const = 0;
    virtual void start() = 0;
    virtual void stopCapture() = 0;
    // Ends the speech; what is on screen goes with it. Follows stopCapture().
    virtual void finish(const Kivi::ScreenContext &screen) = 0;
    virtual void cancel(const QString &reason) = 0;
    virtual QByteArray pcm() const = 0;
    virtual qint64 elapsedMs() const = 0;

signals:
    void listening();
    void finishing(); // the session ended the speech itself
    void partial(const QString &text);
    void level(double value);
    void completed(const kivi::take::Transcript &transcript);
    void failed(const kivi::take::Failure &failure);
};

using SessionFactory = std::function<std::unique_ptr<Session>(const SessionConfig &)>;

// Sessions that record the microphone and talk to the dictation service.
SessionFactory dictationSessions(const Kivi::Endpoints &endpoints, const Kivi::Timings &timings);

} // namespace kivi::take
