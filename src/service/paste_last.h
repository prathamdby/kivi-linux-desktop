#pragma once

#include "core/ports.h"
#include "store/settings_store.h"
#include "store/text_ring.h"

#include <QObject>

namespace kivi::service {

// Reinserts the newest dictated text when the desktop reports the paste-last
// key. The chord lives in SettingsStore. The desktop grabs the key.
class PasteLast : public QObject {
    Q_OBJECT

public:
    PasteLast(store::TextRing &ring, const SettingsStore &settings, DesktopPort &desktop,
              QObject *parent = nullptr);

private:
    enum class Stage { Idle, Pasting };

    void onHotkey(const HotkeyEvent &event);
    void paste();

    store::TextRing &m_ring;
    const SettingsStore &m_settings;
    DesktopPort &m_desktop;
    Stage m_stage = Stage::Idle;
};

} // namespace kivi::service
