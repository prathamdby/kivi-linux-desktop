#pragma once

#include <QByteArray>
#include <QList>
#include <QString>

#include <optional>

struct AudioInputDevice {
    QString name;
    QString description;
};

QList<AudioInputDevice> parsePactlSourcesJson(const QByteArray &data);
// Empty when the audio server has no microphone, no value when it cannot be read.
std::optional<QList<AudioInputDevice>> listAudioInputDevices();
