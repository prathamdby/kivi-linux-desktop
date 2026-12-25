#include "audio/devices.h"

#include "core/timings.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QSet>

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

std::optional<QList<AudioInputDevice>> listAudioInputDevices() {
    std::optional<QList<AudioInputDevice>> listed;
    QProcess process;
    process.start(QStringLiteral("pactl"), {QStringLiteral("-f"), QStringLiteral("json"), QStringLiteral("list"),
                                           QStringLiteral("sources")});
    if (process.waitForFinished(Kivi::kTimings.desktop.listCommand) && process.exitStatus() == QProcess::NormalExit && process.exitCode() == 0) {
        listed = parsePactlSourcesJson(process.readAllStandardOutput());
        if (!listed->isEmpty())
            return listed;
    }

    QProcess fallback;
    fallback.start(QStringLiteral("pactl"), {QStringLiteral("list"), QStringLiteral("short"),
                                            QStringLiteral("sources")});
    QList<AudioInputDevice> devices;
    if (!fallback.waitForFinished(Kivi::kTimings.desktop.listCommand) || fallback.exitStatus() != QProcess::NormalExit || fallback.exitCode() != 0)
        return listed;
    for (const QByteArray &line : fallback.readAllStandardOutput().split('\n')) {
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
