#pragma once

#include <QObject>
#include <QUrl>

class CueWorker;
class QThread;

// Plays Kivi's synthesized earcons on a dedicated audio thread so loading the
// multimedia backend can never delay the daemon's state broadcast or pill.
class CuePlayer : public QObject {
    Q_OBJECT

public:
    enum class Cue {
        Start,
        Stop,
        Complete,
        Soften,
        Error,
        Blocked,
        Notify,
    };

    explicit CuePlayer(QObject *parent = nullptr);
    ~CuePlayer() override;

    bool enabled() const { return m_enabled; }
    void setEnabled(bool enabled) { m_enabled = enabled; }
    void prewarm();
    void play(Cue cue);

    static QUrl assetUrl(Cue cue);
    static qreal volume(Cue cue);

private:
    void ensureWorker();

    bool m_enabled = true;
    CueWorker *m_worker = nullptr;
    QThread *m_thread = nullptr;
};
