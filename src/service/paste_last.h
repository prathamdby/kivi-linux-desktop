#pragma once

#include "core/ports.h"
#include "store/settings_store.h"
#include "store/text_ring.h"

#include <QObject>

#include <functional>

namespace kivi::service {

// Reinserts the newest dictated text. The service calls paste() when the
// desktop reports the paste-last key. The chord lives in SettingsStore.
class PasteLast : public QObject {
    Q_OBJECT

public:
    PasteLast(store::TextRing &ring, const SettingsStore &settings, DesktopPort &desktop,
              std::function<bool()> allowed = {}, QObject *parent = nullptr);

    void paste();
    Message error() const { return m_error; }

signals:
    void errorChanged();

private:
    enum class Stage { Idle, Looking, Pasting };

    void focused(const QString &text, const std::optional<FocusedWindow> &window);
    void delivered(const DeliveryResult &result);

    store::TextRing &m_ring;
    const SettingsStore &m_settings;
    DesktopPort &m_desktop;
    std::function<bool()> m_allowed;
    Stage m_stage = Stage::Idle;
    Message m_error;
};

} // namespace kivi::service
