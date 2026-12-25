#pragma once

#include <QByteArray>
#include <QHash>
#include <QObject>
#include <QString>
#include <QVector>

class QThread;
class QTimer;

namespace Kivi {

enum class PlaybackMode {
    KeepPlaying,
    Lower,
    Mute,
    Pause,
    Muffle,
};

PlaybackMode playbackModeFromString(const QString &value);
QString playbackModeKey(PlaybackMode mode);

struct SinkInputInfo {
    int id = 0;
    int sinkId = 0;
    bool corked = false;
    bool mute = false;
    QVector<int> channelVolumes;
    QHash<QString, QString> properties;
};

QVector<SinkInputInfo> parseSinkInputs(const QByteArray &pactlOutput);
QHash<int, QString> parseSinkNames(const QByteArray &pactlShortOutput);
bool isEligibleBackgroundStream(const SinkInputInfo &input, qint64 kiviPid);

class PlaybackWorker;

// Applies the "Audio when dictating" choice to background playback:
//   - KeepPlaying: no effect
//   - Lower: drops playing stream volumes to 30% while a take is active
//   - Mute: mutes playing streams while a take is active
//   - Pause: pauses MPRIS players and resumes those it paused
//   - Muffle: routes streams through Kivi's PipeWire filter sink (bypassed at
//             idle) and sweeps the filter closed only while a take is active.
class PlaybackController : public QObject {
    Q_OBJECT

public:
    explicit PlaybackController(QObject *parent = nullptr);
    ~PlaybackController() override;

    void setMode(PlaybackMode mode);
    void setDictating(bool active);

    PlaybackMode mode() const { return m_mode; }
    bool dictating() const { return m_dictating; }
    static QString pluginPath();

private:
    void writeControl(bool active);
    void updatePolling();
    bool pollingNeeded() const;

    QThread *m_thread = nullptr;
    PlaybackWorker *m_worker = nullptr;
    QTimer *m_pollTimer = nullptr;
    QString m_controlPath;
    PlaybackMode m_mode = PlaybackMode::KeepPlaying;
    bool m_dictating = false;
    bool m_scanInFlight = false;
 };

} // namespace Kivi
