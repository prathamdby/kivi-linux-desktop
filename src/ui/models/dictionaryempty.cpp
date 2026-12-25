#include "ui/models/dictionaryempty.h"

#include "ui/models/text.h"

#include <QStringList>

#include <utility>

using namespace Qt::StringLiterals;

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
        copy.clearsSearch = true;
    }
    m_copy = std::move(copy);
}

QVariantMap dictionaryEmptyMap(const DictionaryEmptyCopy &copy) {
    return {
        {u"title"_s, shown(copy.title)},
        {u"subtitle"_s, shown(copy.subtitle)},
        {u"action"_s, shown(copy.action)},
        {u"clearsSearch"_s, copy.clearsSearch},
    };
}

} // namespace kivi::ui
