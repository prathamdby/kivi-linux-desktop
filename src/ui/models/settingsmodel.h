#pragma once

#include "audio/devices.h"
#include "ui/models/model.h"

#include <QVariantList>

#include <memory>
#include <optional>

namespace kivi::ui {

class SettingsModel : public Model {
    Q_OBJECT
    Q_PROPERTY(QString languageHint READ languageHint NOTIFY changed)
    Q_PROPERTY(QString stylePreset READ stylePreset NOTIFY changed)
    Q_PROPERTY(QString appearance READ appearance NOTIFY changed)
    Q_PROPERTY(bool autoPaste READ autoPaste NOTIFY changed)
    Q_PROPERTY(bool voiceSendEnabled READ voiceSendEnabled NOTIFY changed)
    Q_PROPERTY(QString voiceSendTrigger READ voiceSendTrigger NOTIFY voiceSendTriggerChanged)
    Q_PROPERTY(bool voiceSendAutoStop READ voiceSendAutoStop NOTIFY changed)
    Q_PROPERTY(bool voiceSendPressEnter READ voiceSendPressEnter NOTIFY changed)
    Q_PROPERTY(bool voiceSendAllowTerminals READ voiceSendAllowTerminals NOTIFY changed)
    Q_PROPERTY(bool voiceSendAllowUnverifiedFocus READ voiceSendAllowUnverifiedFocus NOTIFY changed)
    Q_PROPERTY(bool screenContext READ screenContext NOTIFY changed)
    Q_PROPERTY(bool clipboardHistory READ clipboardHistory NOTIFY changed)
    Q_PROPERTY(bool incognito READ incognito NOTIFY changed)
    Q_PROPERTY(bool retainFailedTakeAudio READ retainFailedTakeAudio NOTIFY changed)
    Q_PROPERTY(int idleTimeoutSecs READ idleTimeoutSecs NOTIFY changed)
    Q_PROPERTY(QString pillVisibility READ pillVisibility NOTIFY changed)
    Q_PROPERTY(QString pillPosition READ pillPosition NOTIFY changed)
    Q_PROPERTY(double pillScale READ pillScale NOTIFY changed)
    Q_PROPERTY(bool sounds READ sounds NOTIFY changed)
    Q_PROPERTY(QString audioWhenDictating READ audioWhenDictating NOTIFY changed)
    Q_PROPERTY(QString inputDevice READ inputDevice NOTIFY changed)
    Q_PROPERTY(QVariantList audioDevices READ audioDevices NOTIFY changed)
    Q_PROPERTY(bool audioDevicesFailed READ audioDevicesFailed NOTIFY changed)

public:
    explicit SettingsModel(kivi::ipc::Client &client, QObject *parent = nullptr);

    QString languageHint() const { return m_languageHint; }
    QString stylePreset() const { return m_stylePreset; }
    QString appearance() const { return m_appearance; }
    bool autoPaste() const { return m_autoPaste; }
    bool voiceSendEnabled() const { return m_voiceSendEnabled; }
    QString voiceSendTrigger() const { return m_voiceSendTrigger; }
    bool voiceSendAutoStop() const { return m_voiceSendAutoStop; }
    bool voiceSendPressEnter() const { return m_voiceSendPressEnter; }
    bool voiceSendAllowTerminals() const { return m_voiceSendAllowTerminals; }
    bool voiceSendAllowUnverifiedFocus() const { return m_voiceSendAllowUnverifiedFocus; }
    bool screenContext() const { return m_screenContext; }
    bool clipboardHistory() const { return m_clipboardHistory; }
    bool incognito() const { return m_incognito; }
    bool retainFailedTakeAudio() const { return m_retainFailedTakeAudio; }
    int idleTimeoutSecs() const { return m_idleTimeoutSecs; }
    QString pillVisibility() const { return m_pillVisibility; }
    QString pillPosition() const { return m_pillPosition; }
    double pillScale() const { return m_pillScale; }
    bool sounds() const { return m_sounds; }
    QString audioWhenDictating() const { return m_audioWhenDictating; }
    QString inputDevice() const { return m_inputDevice; }
    QVariantList audioDevices() const { return m_audioDevices; }
    bool audioDevicesFailed() const { return m_audioDevicesFailed; }

    Q_INVOKABLE void setLanguageHint(const QString &code);
    Q_INVOKABLE void setStylePreset(const QString &preset);
    Q_INVOKABLE void setAppearance(const QString &appearance);
    Q_INVOKABLE void setAutoPaste(bool on);
    Q_INVOKABLE void setVoiceSendEnabled(bool on);
    Q_INVOKABLE void setVoiceSendTrigger(const QString &trigger);
    Q_INVOKABLE void setVoiceSendAutoStop(bool on);
    Q_INVOKABLE void setVoiceSendPressEnter(bool on);
    Q_INVOKABLE void setVoiceSendAllowTerminals(bool on);
    Q_INVOKABLE void setVoiceSendAllowUnverifiedFocus(bool on);
    Q_INVOKABLE void setScreenContext(bool on);
    Q_INVOKABLE void setClipboardHistory(bool on);
    Q_INVOKABLE void setIncognito(bool on);
    Q_INVOKABLE void setRetainFailedTakeAudio(bool on);
    Q_INVOKABLE void setIdleTimeoutSecs(int seconds);
    Q_INVOKABLE void setPillVisibility(const QString &visibility);
    Q_INVOKABLE void setPillPosition(const QString &position);
    Q_INVOKABLE void setPillScale(double scale);
    Q_INVOKABLE void setSounds(bool on);
    Q_INVOKABLE void setAudioWhenDictating(const QString &mode);
    Q_INVOKABLE void setInputDevice(const QString &device);
    Q_INVOKABLE void refreshAudioDevices();

signals:
    void changed();
    // Apart from changed(), so that nothing else rewrites a half-typed trigger word.
    void voiceSendTriggerChanged();

private:
    void applyState(const QJsonObject &state);
    void showVoiceSendTrigger(const QString &trigger);
    void sendSetting(const QString &key, const QJsonValue &value);
    void applyAudioDevices(std::optional<QList<AudioInputDevice>> inputs);
    void listSelectedDevice();

    QString m_languageHint;
    QString m_stylePreset;
    QString m_appearance = QStringLiteral("system");
    bool m_autoPaste = true;
    bool m_voiceSendEnabled = false;
    QString m_voiceSendTrigger = QStringLiteral("send");
    bool m_voiceSendAutoStop = true;
    bool m_voiceSendPressEnter = true;
    bool m_voiceSendAllowTerminals = false;
    bool m_voiceSendAllowUnverifiedFocus = false;
    bool m_screenContext = false;
    bool m_clipboardHistory = false;
    bool m_incognito = false;
    bool m_retainFailedTakeAudio = true;
    int m_idleTimeoutSecs = 180;
    QString m_pillVisibility = QStringLiteral("show");
    QString m_pillPosition = QStringLiteral("bottom");
    double m_pillScale = 1.3;
    bool m_sounds = true;
    QString m_audioWhenDictating = QStringLiteral("keepPlaying");
    QString m_inputDevice;
    QVariantList m_audioDevices;
    bool m_audioDevicesFailed = false;
    QJsonObject m_reported;
    std::unique_ptr<QObject> m_deviceQuery;
};

} // namespace kivi::ui
