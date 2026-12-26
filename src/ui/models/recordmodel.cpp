#include "ui/models/recordmodel.h"

#include <QJsonObject>

namespace kivi::ui {

RecordModel::RecordModel(kivi::ipc::Client &client, QObject *parent) : Model(client, parent) {
    connect(&client, &kivi::ipc::Client::event, this, [this](const QString &topic, const QJsonObject &payload) {
        if (topic == QLatin1String("state")) {
            applyState(stateFrom(payload));
        } else if (topic == QLatin1String("level")) {
            const QJsonObject object = unwrapEvent(payload);
            setMicLevel(qBound(0.0, object.value(QStringLiteral("level")).toDouble(), 1.0));
        }
    });
}

void RecordModel::startDictation() {
    command(QStringLiteral("start"));
}

void RecordModel::stopDictation() {
    command(QStringLiteral("stop"));
}

void RecordModel::cancelDictation() {
    command(QStringLiteral("cancel"));
}

void RecordModel::command(const QString &name) {
    request(name, {}, [this](bool ok, const QJsonObject &result, const Message &error) {
        if (!ok) {
            if (!error.raw.isEmpty())
                reportNotice(error.raw);
            return;
        }
        if (result.contains(QStringLiteral("phase")))
            applyState(result);
    });
}

void RecordModel::applyState(const QJsonObject &state) {
    m_phase = state.value(QStringLiteral("phase")).toString(QStringLiteral("idle"));
    m_partialText = state.value(QStringLiteral("partial")).toString();
    m_lastText = state.value(QStringLiteral("lastText")).toString();
    m_lastRaw = state.value(QStringLiteral("lastRaw")).toString();
    m_outputWarning = state.value(QStringLiteral("outputWarning")).toString();
    m_lastTakeStatus = state.value(QStringLiteral("lastTakeStatus")).toString();
    m_lastTakeRetryable = state.value(QStringLiteral("lastTakeRetryable")).toBool();
    m_lastTakeId = state.value(QStringLiteral("lastTakeId")).toString();
    m_retrying = state.value(QStringLiteral("retrying")).toBool();
    if (m_phase == QLatin1String("idle"))
        setMicLevel(0.0);
    emit changed();
}

void RecordModel::setMicLevel(double level) {
    if (level == m_micLevel)
        return;
    m_micLevel = level;
    emit micLevelChanged();
}

} // namespace kivi::ui
