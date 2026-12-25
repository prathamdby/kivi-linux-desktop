#include "account/memory_guard.h"

namespace kivi::account {

Message refuseReadOnlyForget(bool readOnly) {
    if (!readOnly)
        return {};
    return Message{QT_TRANSLATE_NOOP("Kivi", "Your team shares this term. You can’t change it here."), {}, {}};
}

} // namespace kivi::account
