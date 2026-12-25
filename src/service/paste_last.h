#pragma once

#include "core/ports.h"
#include "store/text_ring.h"

#include <QObject>

#include <functional>

namespace kivi::service {

// Reinserts the newest dictated text. The service calls paste() when that key
// was pressed.
class PasteLast : public QObject {
    Q_OBJECT

public:
    PasteLast(store::TextRing &ring, DesktopPort &desktop, std::function<bool()> allowed = {},
              QObject *parent = nullptr);

    void paste();
    Message error() const { return m_error; }

signals:
    void errorChanged();

private:
    enum class Stage { Idle, Looking, Pasting };

    void focused(const QString &text, const std::optional<FocusedWindow> &window);
    void delivered(const DeliveryResult &result);

    store::TextRing &m_ring;
    DesktopPort &m_desktop;
    std::function<bool()> m_allowed;
    Stage m_stage = Stage::Idle;
    Message m_error;
};

} // namespace kivi::service
