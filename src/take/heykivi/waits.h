#pragma once

#include <QList>

namespace kivi::take::heykivi {

struct Waits {
    int holdToSubmit = 420;
    int editHint = 500;
    int editorWarmup = 200;
    int ready = 4000;
    int request = 20000;
    int undoLinger = 5000;
    QList<int> readBack{120, 100, 200, 300};
    QList<int> readBackUndo{80, 160, 280, 480, 800};
    int selectionSpent = 1000;
};

} // namespace kivi::take::heykivi
