#pragma once

#include "core/ports.h"

#include <QObject>

namespace kivi::take::heykivi {

class Controller;

// Tells Hey Kivi what dictation has been doing, from what the take reports. A retry is not dictation.
class DictationWatch : public QObject {
    Q_OBJECT

public:
    DictationWatch(TakePort &take, DesktopPort &desktop, Controller &controller, QObject *parent = nullptr);

private:
    void read();

    TakePort &m_take;
    DesktopPort &m_desktop;
    Controller &m_controller;
    QString m_phase;
    bool m_dictating = false;
};

} // namespace kivi::take::heykivi
