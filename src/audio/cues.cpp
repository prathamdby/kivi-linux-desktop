#include "audio/cues.h"

#include <QHash>
#include <QMetaObject>
#include <QSoundEffect>
#include <QThread>

class CueWorker : public QObject {
public:
    void prewarm() {
        for (CuePlayer::Cue cue : {CuePlayer::Cue::Start, CuePlayer::Cue::Stop, CuePlayer::Cue::Complete})
            ensure(cue);
    }

    void play(CuePlayer::Cue cue) {
        QSoundEffect *effect = ensure(cue);
        if (!effect)
            return;
        effect->setVolume(CuePlayer::volume(cue));
        effect->play();
    }

private:
    QSoundEffect *ensure(CuePlayer::Cue cue) {
        const int key = static_cast<int>(cue);
        if (QSoundEffect *existing = m_effects.value(key, nullptr))
            return existing;
        auto *effect = new QSoundEffect(this);
        effect->setSource(CuePlayer::assetUrl(cue));
        effect->setLoopCount(1);
        m_effects.insert(key, effect);
        return effect;
    }

    QHash<int, QSoundEffect *> m_effects;
};

CuePlayer::CuePlayer(QObject *parent) : QObject(parent) {}

CuePlayer::~CuePlayer() {
    if (!m_worker)
        return;
    CueWorker *worker = m_worker;
    m_worker = nullptr;
    QMetaObject::invokeMethod(worker, [worker] { delete worker; }, Qt::BlockingQueuedConnection);
    m_thread->quit();
    m_thread->wait();
    delete m_thread;
    m_thread = nullptr;
}

QUrl CuePlayer::assetUrl(Cue cue) {
    switch (cue) {
    case Cue::Start:
        return QUrl(QStringLiteral("qrc:/sounds/start.wav"));
    case Cue::Stop:
        return QUrl(QStringLiteral("qrc:/sounds/stop.wav"));
    case Cue::Complete:
        return QUrl(QStringLiteral("qrc:/sounds/complete.wav"));
    case Cue::Soften:
        return QUrl(QStringLiteral("qrc:/sounds/soften.wav"));
    case Cue::Error:
        return QUrl(QStringLiteral("qrc:/sounds/error.wav"));
    case Cue::Blocked:
        return QUrl(QStringLiteral("qrc:/sounds/blocked.wav"));
    case Cue::Notify:
        return QUrl(QStringLiteral("qrc:/sounds/notify.wav"));
    }
    return {};
}

qreal CuePlayer::volume(Cue cue) {
    switch (cue) {
    case Cue::Start:
    case Cue::Stop:
    case Cue::Complete:
        return 1.0;
    default:
        return 0.2;
    }
}

void CuePlayer::ensureWorker() {
    if (m_worker)
        return;
    m_thread = new QThread;
    m_worker = new CueWorker;
    m_worker->moveToThread(m_thread);
    m_thread->start();
}

void CuePlayer::prewarm() {
    if (!m_enabled)
        return;
    ensureWorker();
    QMetaObject::invokeMethod(m_worker, [worker = m_worker] { worker->prewarm(); }, Qt::QueuedConnection);
}

void CuePlayer::play(Cue cue) {
    if (!m_enabled)
        return;
    ensureWorker();
    QMetaObject::invokeMethod(m_worker, [worker = m_worker, cue] { worker->play(cue); }, Qt::QueuedConnection);
}
