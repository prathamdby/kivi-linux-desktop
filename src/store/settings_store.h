#pragma once

#include "store/settings.h"

#include <QObject>

// The settings in force. Incognito lasts for as long as this object, as it does
// in Kivi until it quits.
class SettingsStore : public QObject {
    Q_OBJECT

public:
    explicit SettingsStore(QObject *parent = nullptr);

    const Settings &current() const { return m_settings; }
    // Changes the keys given and leaves the rest, then saves. An unusable voice
    // send trigger is left as it was.
    void apply(const QJsonObject &changes);

signals:
    void changed(const Settings &before); // after every apply()

private:
    Settings m_settings;
};
