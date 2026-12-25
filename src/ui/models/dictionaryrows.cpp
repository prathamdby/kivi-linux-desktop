#include "ui/models/dictionaryrows.h"

#include "ui/models/text.h"

#include <QLocale>

using namespace Qt::StringLiterals;

namespace kivi::ui {

namespace {

constexpr int kRowForms = 4;

struct Palette {
    const char *chip, *ink, *icon, *hover, *rim;
};

// Both tables follow the order of DictionaryFilter::Category. Colors with alpha are #AARRGGBB.
constexpr Palette kLight[] = {
    {"#FFDED6", "#8F3721", "#8F3721", "#8CFFDED6", "#598F3721"},
    {"#FEF5CA", "#64550E", "#B08400", "#8CFEF5CA", "#5964550E"},
    {"#FCE1EE", "#93255C", "#93255C", "#8CFCE1EE", "#5993255C"},
    {"#D6F1FB", "#0A5D7B", "#0A5D7B", "#8CD6F1FB", "#590A5D7B"},
    {"#CFD7CE", "#254922", "#254922", "#8CCFD7CE", "#59254922"},
    {"#EDE7FB", "#5D479E", "#5D479E", "#8CEDE7FB", "#595D479E"},
    {"#EFE4D8", "#6B4A2E", "#6B4A2E", "#8CEFE4D8", "#596B4A2E"},
};

constexpr Palette kDark[] = {
    {"#33FF7A59", "#FF7A59", "#FF7A59", "#1FFF7A59", "#59FF7A59"},
    {"#33FCE57A", "#FCE57A", "#FCE57A", "#1FFCE57A", "#59FCE57A"},
    {"#30FF54A2", "#FF95C6", "#FF95C6", "#1DFF54A2", "#59FF95C6"},
    {"#3330BCED", "#30BCED", "#30BCED", "#1F30BCED", "#5930BCED"},
    {"#2E34C88C", "#5DBE86", "#5DBE86", "#1C34C88C", "#595DBE86"},
    {"#33E0D2FF", "#E0D2FF", "#E0D2FF", "#1FE0D2FF", "#59E0D2FF"},
    {"#408A5A34", "#C9A27E", "#C9A27E", "#268A5A34", "#59C9A27E"},
};

QVariantMap colorMap(const Palette &palette) {
    return {
        {u"chip"_s, QString::fromLatin1(palette.chip)}, {u"ink"_s, QString::fromLatin1(palette.ink)},
        {u"icon"_s, QString::fromLatin1(palette.icon)}, {u"hover"_s, QString::fromLatin1(palette.hover)},
        {u"rim"_s, QString::fromLatin1(palette.rim)},
    };
}

void addColors(QVariantMap &map, DictionaryFilter::Category category) {
    const int index = static_cast<int>(category);
    map.insert(u"light"_s, colorMap(kLight[index]));
    map.insert(u"dark"_s, colorMap(kDark[index]));
}

} // namespace

QVariantMap dictionaryChipMap(DictionaryFilter::Category category, int count) {
    QVariantMap map{
        {u"category"_s, static_cast<int>(category)},
        {u"label"_s, shown(DictionaryFilter::label(category))},
        {u"about"_s, shown(DictionaryFilter::about(category))},
        {u"count"_s, QLocale().toString(count)},
    };
    addColors(map, category);
    return map;
}

QVariantList dictionarySortMenu(DictionaryFilter::Order chosen, bool metadataAvailable) {
    using Order = DictionaryFilter::Order;
    const Order inEffect = DictionaryFilter::effectiveOrder(chosen, metadataAvailable);
    QVariantList menu;
    for (const Order order : {Order::Recent, Order::Alphabetical, Order::Frequent, Order::Taught, Order::Learned}) {
        menu.append(QVariantMap{
            {u"order"_s, static_cast<int>(order)},
            {u"title"_s, shown(DictionaryFilter::title(order))},
            {u"enabled"_s, metadataAvailable || !DictionaryFilter::needsMetadata(order)},
            {u"checked"_s, order == inEffect},
        });
    }
    return menu;
}

Message importedHint() {
    return Message{QT_TRANSLATE_NOOP("Kivi", "Imported from Wispr Flow"), {}, {}};
}

QVariantMap dictionaryRowMap(const DictionaryFilter::Term &term) {
    const QList<DictionaryFilter::Category> categories = DictionaryFilter::normalized(term.categories);
    QStringList labels;
    for (const DictionaryFilter::Category category : categories)
        labels.append(shown(DictionaryFilter::label(category)));

    const bool learned = term.origin == DictionaryFilter::Origin::Learned;
    const QString learnedHint =
        learned ? shown(DictionaryFilter::title(DictionaryFilter::Order::Learned)) : QString();
    const QString teamHint =
        term.readOnly ? shown(Message{QT_TRANSLATE_NOOP("Kivi", "Team term"), {}, {}}) : QString();
    const QString imported = term.imported ? shown(importedHint()) : QString();

    const QStringList forms = DictionaryFilter().heardForms(term.forms);
    QStringList spoken{term.term, term.note.trimmed()};
    if (!forms.isEmpty())
        spoken << shown(Message{QT_TRANSLATE_NOOP("Kivi", "Wrong forms: %1"), {forms.join(u", "_s)}, {}});
    spoken << labels.join(u", "_s) << learnedHint;
    if (term.origin == DictionaryFilter::Origin::Taught)
        spoken << shown(DictionaryFilter::title(DictionaryFilter::Order::Taught));
    spoken << teamHint << imported;
    spoken.removeAll(QString());

    QStringList chips;
    for (const QString &form : forms.mid(0, kRowForms))
        chips.append(u'\u201C' + form + u'\u201D');

    QVariantMap map{
        {u"id"_s, term.id},
        {u"term"_s, term.term},
        {u"category"_s, static_cast<int>(categories.first())},
        {u"categoryHint"_s, labels.join(u", "_s)},
        {u"forms"_s, chips},
        {u"moreForms"_s, static_cast<int>(forms.size() - chips.size())},
        {u"learnedHint"_s, learnedHint},
        {u"teamHint"_s, teamHint},
        {u"importedHint"_s, imported},
        {u"name"_s, spoken.join(u". "_s)},
        {u"help"_s, shown(Message{term.readOnly ? QT_TRANSLATE_NOOP("Kivi", "Opens this team term")
                                                : QT_TRANSLATE_NOOP("Kivi", "Opens this term to edit"),
                                  {},
                                  {}})},
    };
    addColors(map, categories.first());
    return map;
}

} // namespace kivi::ui
