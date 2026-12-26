#pragma once

#include "core/types.h"

#include <QString>

namespace kivi::ui {

// A failed styles request as a Message. This is not model::errorText.
class StyleFailure {
public:
    // status 0 means no answer arrived, and offline says why. action is the sentence
    // for what did not happen; without one the request was a save of rules.
    static Message from(int status, const QString &serverText, bool offline = false, const Message &action = {});
    // Whether a failed save of rules leaves them to be read again.
    static bool rulesOweRead(int status, const QString &serverText);
    static Message rulesChanged();

private:
    StyleFailure() = delete;
};

} // namespace kivi::ui
