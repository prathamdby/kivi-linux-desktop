#pragma once

#include <QByteArray>
#include <QList>
#include <QObject>
#include <QString>

#include <functional>
#include <optional>

struct AudioInputDevice {
    QString name;
    QString description;
};

QList<AudioInputDevice> parsePactlSourcesJson(const QByteArray &data);
// Empty when the audio server has no microphone, no value when it cannot be read.
// Destroying context drops the result. The callback is not called then.
void listAudioInputDevices(QObject *context, std::function<void(std::optional<QList<AudioInputDevice>>)> done);
