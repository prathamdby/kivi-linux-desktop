#pragma once

#include "take/heykivi/conversation.h"
#include "take/heykivi/presentation.h"

#include <QString>
#include <QVariantMap>

namespace kivi::take::heykivi {

// What the answer box is showing, apart from the conversation itself.
struct BoxView {
    bool open = false;
    bool expanded = false;
    bool hovered = false;
    int selected = -1; // -1 follows the newest
    QString error, banner;
    QString text; // Kivi's own text, shown instead of the conversation

    void close();
    int selectedEvent(const Conversation &conversation) const;
    const Turn *selectedTurn(const Conversation &conversation) const;
    QString shownText(const Conversation &conversation) const;
};

struct BoxStatus {
    bool busy = false;       // listening, transcribing or waiting for Kivi
    bool requesting = false; // waiting for Kivi
    bool writing = false;    // typing into another app
    bool restored = false;   // the conversation was read back from disk
    QString answerKey;
    UndoOffer undo;
};

QVariantMap boxMap(const BoxView &view, const Conversation &conversation, const BoxStatus &status);

} // namespace kivi::take::heykivi
