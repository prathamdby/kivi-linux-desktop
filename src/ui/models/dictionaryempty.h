#pragma once

#include "core/types.h"

#include <QString>

#include <optional>

namespace kivi::ui {

struct DictionaryEmptyCopy {
    Message title;
    Message subtitle;
    Message action;
};

// The action is a label. This class does not apply it.
class DictionaryEmpty {
public:
    explicit DictionaryEmpty(bool anyRowVisible, bool hasItems, QString query);

    const std::optional<DictionaryEmptyCopy> &copy() const { return m_copy; }

private:
    std::optional<DictionaryEmptyCopy> m_copy;
};

} // namespace kivi::ui
