#include "ui/models/dictionaryempty.h"

#include <QStringList>

#include <utility>

namespace kivi::ui {

DictionaryEmpty::DictionaryEmpty(bool anyRowVisible, bool hasItems, QString query) {
    if (anyRowVisible || !hasItems)
        return;

    DictionaryEmptyCopy copy;
    copy.title = Message{QT_TRANSLATE_NOOP("Kivi", "No matching words"), {}, {}};
    if (query.isEmpty()) {
        copy.subtitle = Message{QT_TRANSLATE_NOOP("Kivi", "Nothing in these categories yet."), {}, {}};
        copy.action = Message{QT_TRANSLATE_NOOP("Kivi", "Show all words"), {}, {}};
    } else {
        copy.subtitle = Message{
            QT_TRANSLATE_NOOP("Kivi", "Nothing matches “%1”. Try a wrong form or part of the word."),
            QStringList{std::move(query)},
            {}};
        copy.action = Message{QT_TRANSLATE_NOOP("Kivi", "Clear search"), {}, {}};
    }
    m_copy = std::move(copy);
}

} // namespace kivi::ui
