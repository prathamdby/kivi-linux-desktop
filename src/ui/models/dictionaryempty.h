#pragma once

#include "core/types.h"

#include <QString>
#include <QVariantMap>

#include <optional>

namespace kivi::ui {

struct DictionaryEmptyCopy {
    Message title;
    Message subtitle;
    Message action;
    // The action clears the search. Otherwise it clears the chosen categories.
    bool clearsSearch = false;
};

// The action is a label. This class does not apply it.
class DictionaryEmpty {
public:
    explicit DictionaryEmpty(bool anyRowVisible, bool hasItems, QString query);

    const std::optional<DictionaryEmptyCopy> &copy() const { return m_copy; }

private:
    std::optional<DictionaryEmptyCopy> m_copy;
};

QVariantMap dictionaryEmptyMap(const DictionaryEmptyCopy &copy);

} // namespace kivi::ui
