#include "store/settings_store.h"

#include "core/handover.h"
#include "core/trigger.h"

SettingsStore::SettingsStore(QObject *parent) : QObject(parent), m_settings(Settings::load()) {
    m_settings.incognito = qEnvironmentVariable(kIncognitoVariable) == QLatin1String("1");
    qunsetenv(kIncognitoVariable); // what the service starts is not incognito by inheritance
}

void SettingsStore::apply(const QJsonObject &changes) {
    QJsonObject merged = m_settings.toJson();
    for (auto it = changes.begin(); it != changes.end(); ++it) {
        if (it.key() == QLatin1String("voiceSendTrigger") && !Kivi::isValidVoiceSendTrigger(it.value().toString()))
            continue;
        merged.insert(it.key(), it.value());
    }
    const Settings before = m_settings;
    m_settings = Settings::fromJson(merged);
    m_settings.save();
    emit changed(before);
}
