#include "ui/models/settingsmodel.h"

#include "audio/devices.h"
#include "audio/playback.h"
#include "core/trigger.h"

#include <QJsonObject>
#include <QPointer>

#include <algorithm>

namespace kivi::ui {

SettingsModel::SettingsModel(kivi::ipc::Client &client, QObject *parent) : Model(client, parent) {
    connect(&client, &kivi::ipc::Client::event, this, [this](const QString &topic, const QJsonObject &payload) {
        if (topic == QLatin1String("state"))
            applyState(stateFrom(payload));
    });
}

void SettingsModel::applyState(const QJsonObject &state) {
    m_reported = state;
    const QJsonObject settings = state.value(QStringLiteral("settings")).toObject();
    m_languageHint = settings.value(QStringLiteral("languageHint")).toString();
    m_stylePreset = settings.value(QStringLiteral("stylePreset")).toString();
    m_appearance = settings.value(QStringLiteral("appearance")).toString(QStringLiteral("system"));
    m_autoPaste = settings.value(QStringLiteral("autoPaste")).toBool(true);
    m_voiceSendEnabled = settings.value(QStringLiteral("voiceSendEnabled")).toBool(false);
    showVoiceSendTrigger(settings.value(QStringLiteral("voiceSendTrigger")).toString(QStringLiteral("send")));
    m_voiceSendAutoStop = settings.value(QStringLiteral("voiceSendAutoStop")).toBool(true);
    m_voiceSendPressEnter = settings.value(QStringLiteral("voiceSendPressEnter")).toBool(true);
    m_voiceSendAllowTerminals = settings.value(QStringLiteral("voiceSendAllowTerminals")).toBool(false);
    m_voiceSendAllowUnverifiedFocus =
        settings.value(QStringLiteral("voiceSendAllowUnverifiedFocus")).toBool(false);
    m_screenContext = settings.value(QStringLiteral("screenContext")).toBool(false);
    m_clipboardHistory = settings.value(QStringLiteral("clipboardHistory")).toBool(false);
    m_incognito = settings.value(QStringLiteral("incognito")).toBool(false);
    m_retainFailedTakeAudio = settings.value(QStringLiteral("retainFailedTakeAudio")).toBool(true);
    m_idleTimeoutSecs = qBound(30, settings.value(QStringLiteral("idleTimeoutSecs")).toInt(180), 1800);
    m_pillVisibility = settings.value(QStringLiteral("pillVisibility")).toString(QStringLiteral("show"));
    m_pillPosition = settings.value(QStringLiteral("pillPosition")).toString(QStringLiteral("bottom"));
    m_pillScale = qBound(0.8, settings.value(QStringLiteral("pillScale")).toDouble(1.3), 1.6);
    m_sounds = settings.value(QStringLiteral("sounds")).toBool(true);
    const QString audioMode = settings.value(QStringLiteral("audioWhenDictating")).toString();
    m_audioWhenDictating = Kivi::playbackModeKey(Kivi::playbackModeFromString(audioMode));
    m_inputDevice = settings.value(QStringLiteral("inputDevice")).toString();
    listSelectedDevice();
    emit changed();
}

void SettingsModel::showVoiceSendTrigger(const QString &trigger) {
    if (trigger == m_voiceSendTrigger)
        return;
    m_voiceSendTrigger = trigger;
    emit voiceSendTriggerChanged();
}

void SettingsModel::sendSetting(const QString &key, const QJsonValue &value) {
    QString offline;
    if (unavailable(offline)) {
        reportNotice(offline);
        return;
    }
    request(QStringLiteral("settings_set"), {{QStringLiteral("settings"), QJsonObject{{key, value}}}},
            [this](bool ok, const QJsonObject &result, const Message &error) {
                if (!ok) {
                    const QString text = error.raw;
                    const bool connected = client()->connected();
                    const QJsonObject reported = m_reported;
                    QPointer<SettingsModel> alive(this);
                    reportNotice(text);
                    if (alive && connected)
                        alive->applyState(reported);
                    return;
                }
                if (result.contains(QStringLiteral("settings")))
                    applyState(result);
            });
}

void SettingsModel::setLanguageHint(const QString &code) {
    if (code == m_languageHint)
        return;
    m_languageHint = code;
    emit changed();
    sendSetting(QStringLiteral("languageHint"), code);
}

void SettingsModel::setStylePreset(const QString &preset) {
    if (preset == m_stylePreset)
        return;
    m_stylePreset = preset;
    emit changed();
    sendSetting(QStringLiteral("stylePreset"), preset);
}

void SettingsModel::setAppearance(const QString &appearance) {
    QString normalized = appearance.trimmed().toLower();
    if (normalized != QLatin1String("light") && normalized != QLatin1String("dark"))
        normalized = QStringLiteral("system");
    if (normalized == m_appearance)
        return;
    m_appearance = normalized;
    emit changed();
    sendSetting(QStringLiteral("appearance"), normalized);
}

void SettingsModel::setAutoPaste(bool on) {
    if (on == m_autoPaste)
        return;
    m_autoPaste = on;
    emit changed();
    sendSetting(QStringLiteral("autoPaste"), on);
}

void SettingsModel::setVoiceSendEnabled(bool on) {
    if (on == m_voiceSendEnabled)
        return;
    m_voiceSendEnabled = on;
    emit changed();
    sendSetting(QStringLiteral("voiceSendEnabled"), on);
}

void SettingsModel::setVoiceSendTrigger(const QString &trigger) {
    if (!Kivi::isValidVoiceSendTrigger(trigger)) {
        emit changed();
        return;
    }
    const QString normalized = Kivi::normalizeVoiceSendTrigger(trigger);
    if (normalized == m_voiceSendTrigger)
        return;
    showVoiceSendTrigger(normalized);
    sendSetting(QStringLiteral("voiceSendTrigger"), normalized);
}

void SettingsModel::setVoiceSendAutoStop(bool on) {
    if (on == m_voiceSendAutoStop)
        return;
    m_voiceSendAutoStop = on;
    emit changed();
    sendSetting(QStringLiteral("voiceSendAutoStop"), on);
}

void SettingsModel::setVoiceSendPressEnter(bool on) {
    if (on == m_voiceSendPressEnter)
        return;
    m_voiceSendPressEnter = on;
    emit changed();
    sendSetting(QStringLiteral("voiceSendPressEnter"), on);
}

void SettingsModel::setVoiceSendAllowTerminals(bool on) {
    if (on == m_voiceSendAllowTerminals)
        return;
    m_voiceSendAllowTerminals = on;
    emit changed();
    sendSetting(QStringLiteral("voiceSendAllowTerminals"), on);
}

void SettingsModel::setVoiceSendAllowUnverifiedFocus(bool on) {
    if (on == m_voiceSendAllowUnverifiedFocus)
        return;
    m_voiceSendAllowUnverifiedFocus = on;
    emit changed();
    sendSetting(QStringLiteral("voiceSendAllowUnverifiedFocus"), on);
}

void SettingsModel::setScreenContext(bool on) {
    if (on == m_screenContext)
        return;
    m_screenContext = on;
    emit changed();
    sendSetting(QStringLiteral("screenContext"), on);
}

void SettingsModel::setClipboardHistory(bool on) {
    if (on == m_clipboardHistory)
        return;
    m_clipboardHistory = on;
    emit changed();
    sendSetting(QStringLiteral("clipboardHistory"), on);
}

void SettingsModel::setIncognito(bool on) {
    if (on == m_incognito)
        return;
    m_incognito = on;
    emit changed();
    sendSetting(QStringLiteral("incognito"), on);
}

void SettingsModel::setRetainFailedTakeAudio(bool on) {
    if (on == m_retainFailedTakeAudio)
        return;
    m_retainFailedTakeAudio = on;
    emit changed();
    sendSetting(QStringLiteral("retainFailedTakeAudio"), on);
}

void SettingsModel::setIdleTimeoutSecs(int seconds) {
    const int bounded = qBound(30, seconds, 1800);
    if (bounded == m_idleTimeoutSecs)
        return;
    m_idleTimeoutSecs = bounded;
    emit changed();
    sendSetting(QStringLiteral("idleTimeoutSecs"), bounded);
}

void SettingsModel::setPillVisibility(const QString &visibility) {
    QString normalized = visibility.trimmed().toLower();
    if (normalized != QLatin1String("auto") && normalized != QLatin1String("hide"))
        normalized = QStringLiteral("show");
    if (normalized == m_pillVisibility)
        return;
    m_pillVisibility = normalized;
    emit changed();
    sendSetting(QStringLiteral("pillVisibility"), normalized);
}

void SettingsModel::setPillPosition(const QString &position) {
    const QString normalized = position.trimmed().toLower() == QLatin1String("top")
                                   ? QStringLiteral("top")
                                   : QStringLiteral("bottom");
    if (normalized == m_pillPosition)
        return;
    m_pillPosition = normalized;
    emit changed();
    sendSetting(QStringLiteral("pillPosition"), normalized);
}

void SettingsModel::setPillScale(double scale) {
    if (!qIsFinite(scale))
        return;
    const double bounded = qBound(0.8, qRound(scale * 100.0) / 100.0, 1.6);
    if (bounded == m_pillScale)
        return;
    m_pillScale = bounded;
    emit changed();
    sendSetting(QStringLiteral("pillScale"), bounded);
}

void SettingsModel::setSounds(bool on) {
    if (on == m_sounds)
        return;
    m_sounds = on;
    emit changed();
    sendSetting(QStringLiteral("sounds"), on);
}

void SettingsModel::setAudioWhenDictating(const QString &mode) {
    const QString normalized = Kivi::playbackModeKey(Kivi::playbackModeFromString(mode));
    if (normalized == m_audioWhenDictating)
        return;
    m_audioWhenDictating = normalized;
    emit changed();
    sendSetting(QStringLiteral("audioWhenDictating"), normalized);
}

void SettingsModel::setInputDevice(const QString &device) {
    const QString trimmed = device.trimmed();
    if (trimmed == m_inputDevice)
        return;
    m_inputDevice = trimmed;
    emit changed();
    sendSetting(QStringLiteral("inputDevice"), trimmed);
}

void SettingsModel::refreshAudioDevices() {
    m_deviceQuery = std::make_unique<QObject>();
    listAudioInputDevices(m_deviceQuery.get(), [this](std::optional<QList<AudioInputDevice>> inputs) {
        applyAudioDevices(std::move(inputs));
    });
}

void SettingsModel::applyAudioDevices(std::optional<QList<AudioInputDevice>> inputs) {
    QVariantList devices;
    devices.append(QVariantMap{
        {QStringLiteral("name"), QString()},
        {QStringLiteral("label"), tr("System default")},
    });
    m_audioDevicesFailed = !inputs.has_value();
    for (const AudioInputDevice &device : inputs.value_or(QList<AudioInputDevice>())) {
        devices.append(QVariantMap{
            {QStringLiteral("name"), device.name},
            {QStringLiteral("label"), device.description.isEmpty() ? device.name : device.description},
        });
    }
    m_audioDevices = std::move(devices);
    listSelectedDevice();
    emit changed();
}

// A saved microphone that the list lacks, such as an unplugged one, is listed under its own name.
void SettingsModel::listSelectedDevice() {
    const bool listed = std::any_of(m_audioDevices.cbegin(), m_audioDevices.cend(), [this](const QVariant &device) {
        return device.toMap().value(QStringLiteral("name")).toString() == m_inputDevice;
    });
    if (m_audioDevices.isEmpty() || listed)
        return;
    m_audioDevices.append(QVariantMap{
        {QStringLiteral("name"), m_inputDevice},
        {QStringLiteral("label"), m_inputDevice},
    });
}

} // namespace kivi::ui
