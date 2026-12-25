#include "ui/models/shortcutrows.h"

#include "ui/models/dictionaryrows.h"
#include "ui/models/shortcutrules.h"
#include "ui/models/text.h"

#include <QVariantList>

using namespace Qt::StringLiterals;

namespace kivi::ui {

namespace {

QVariantList segments(const QString &text, const QString &query) {
    QVariantList out;
    qsizetype at = 0;
    const auto add = [&](qsizetype end, bool match) {
        if (end > at)
            out.append(QVariantMap{{u"text"_s, text.mid(at, end - at)}, {u"match"_s, match}});
        at = end;
    };
    for (const ShortcutRules::Range &range : ShortcutRules::matchRanges(text, query)) {
        add(range.start, false);
        add(range.start + range.length, true);
    }
    add(text.size(), false);
    return out;
}

} // namespace

QVariantMap shortcutRowMap(const ShortcutRow &row, int number, const QString &query) {
    return {
        {u"id"_s, row.id},
        {u"number"_s, QString::number(number) + u'.'},
        {u"trigger"_s, segments(row.trigger, query)},
        {u"preview"_s, segments(ShortcutRules::rowPreview(row.replacement, query), query)},
        {u"name"_s, row.trigger + u". "_s + ShortcutRules::preview(row.replacement)},
        {u"help"_s, shown(Message{QT_TRANSLATE_NOOP("Kivi", "Opens the shortcut to edit"), {}, {}})},
        {u"inactiveHint"_s,
         row.active ? QString() : shown(Message{QT_TRANSLATE_NOOP("Kivi", "Not in use"), {}, {}})},
        {u"importedHint"_s, row.imported ? shown(importedHint()) : QString()},
    };
}

} // namespace kivi::ui
