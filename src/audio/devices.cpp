#include "audio/devices.h"

#include "core/timings.h"

#include <QCoreApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointer>
#include <QProcess>
#include <QSet>
#include <QTimer>

namespace {

QList<AudioInputDevice> parseShortSources(const QByteArray &data) {
    QList<AudioInputDevice> devices;
    for (const QByteArray &line : data.split('\n')) {
        const QList<QByteArray> parts = line.trimmed().split('\t');
        if (parts.size() < 2)
            continue;
        const QString name = QString::fromUtf8(parts.at(1)).trimmed();
        if (name.isEmpty() || name.endsWith(QStringLiteral(".monitor"), Qt::CaseInsensitive))
            continue;
        devices.append(AudioInputDevice{name, name});
    }
    return devices;
}

class PactlJob : public QObject {
public:
    using Done = std::function<void(bool ok, const QByteArray &output)>;

    PactlJob(QObject *parent, Done done) : QObject(parent), m_done(std::move(done)) {
        m_process = new QProcess(this);
        m_timer.setSingleShot(true);
        m_timer.setInterval(Kivi::kTimings.desktop.listCommand);
        connect(&m_timer, &QTimer::timeout, m_process, &QProcess::kill);
        connect(m_process, &QProcess::finished, this, [this](int code, QProcess::ExitStatus status) {
            complete(status == QProcess::NormalExit && code == 0);
        });
        connect(m_process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
            if (error == QProcess::FailedToStart)
                complete(false);
        });
    }

    ~PactlJob() override { releaseProcess(); }

    void start(const QStringList &args) {
        m_timer.start();
        m_process->start(QStringLiteral("pactl"), args);
    }

private:
    void complete(bool ok) {
        const QByteArray output = ok && m_process ? m_process->readAllStandardOutput() : QByteArray();
        releaseProcess();
        Done done = std::move(m_done);
        // Leave QProcess::finished before starting the next pactl or telling the caller.
        QTimer::singleShot(0, this, [this, ok, output, done = std::move(done)] {
            QPointer<PactlJob> alive(this);
            if (done)
                done(ok, output);
            if (alive)
                alive->deleteLater();
        });
    }

    void releaseProcess() {
        if (!m_process)
            return;
        QProcess *process = m_process;
        m_process = nullptr;
        disconnect(process, nullptr, this, nullptr);
        m_timer.stop();
        process->setParent(nullptr);
        if (process->state() == QProcess::NotRunning) {
            process->deleteLater();
            return;
        }
        process->kill();
        auto *reaper = new QObject(QCoreApplication::instance());
        process->setParent(reaper);
        connect(process, &QProcess::finished, reaper, &QObject::deleteLater);
    }

    QProcess *m_process = nullptr;
    QTimer m_timer;
    Done m_done;
};

void startPactl(QObject *context, const QStringList &args, PactlJob::Done done) {
    auto *job = new PactlJob(context, std::move(done));
    job->start(args);
}

} // namespace

QList<AudioInputDevice> parsePactlSourcesJson(const QByteArray &data) {
    QList<AudioInputDevice> devices;
    const QJsonDocument document = QJsonDocument::fromJson(data);
    if (!document.isArray())
        return devices;
    QSet<QString> seen;
    for (const QJsonValue &value : document.array()) {
        if (!value.isObject())
            continue;
        const QJsonObject object = value.toObject();
        const QString name = object.value(QStringLiteral("name")).toString().trimmed();
        if (name.isEmpty() || seen.contains(name))
            continue;
        const QString monitorSource = object.value(QStringLiteral("monitor_source")).toString();
        const QString description = object.value(QStringLiteral("description")).toString().trimmed();
        if (!monitorSource.isEmpty() || name.endsWith(QStringLiteral(".monitor"), Qt::CaseInsensitive)
            || description.startsWith(QStringLiteral("Monitor of "), Qt::CaseInsensitive))
            continue;
        seen.insert(name);
        devices.append(AudioInputDevice{name, description});
    }
    return devices;
}

void listAudioInputDevices(QObject *context, std::function<void(std::optional<QList<AudioInputDevice>>)> done) {
    startPactl(context,
               {QStringLiteral("-f"), QStringLiteral("json"), QStringLiteral("list"), QStringLiteral("sources")},
               [context, done = std::move(done)](bool ok, const QByteArray &output) {
                   std::optional<QList<AudioInputDevice>> listed;
                   if (ok) {
                       listed = parsePactlSourcesJson(output);
                       if (!listed->isEmpty()) {
                           done(listed);
                           return;
                       }
                   }
                   startPactl(context, {QStringLiteral("list"), QStringLiteral("short"), QStringLiteral("sources")},
                              [listed, done = std::move(done)](bool fallbackOk, const QByteArray &fallbackOutput) {
                                  if (!fallbackOk) {
                                      done(listed);
                                      return;
                                  }
                                  done(parseShortSources(fallbackOutput));
                              });
               });
}
