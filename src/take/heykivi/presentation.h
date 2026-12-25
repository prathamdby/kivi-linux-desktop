#pragma once

#include "take/heykivi/conversation.h"

#include <QVariantList>

namespace kivi::take::heykivi {

struct UndoOffer {
    enum State { None, Ready, Working, PutBack, LeftAlone };
    State state = None;
    QString turnId, appName, reason;
};

struct Presentation {
    int selected = -1;
    bool expanded = false;
    bool busy = false;
    QString error;
    QString answerKey;
    UndoOffer undo;
};

int eventCount(const Conversation &conversation);
QVariantList sections(const Conversation &conversation, const Presentation &presentation);
QString outputText(const Conversation &conversation, int event);

} // namespace kivi::take::heykivi
