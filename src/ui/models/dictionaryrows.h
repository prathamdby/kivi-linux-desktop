#pragma once

#include "ui/models/dictionaryfilter.h"

#include <QVariantList>
#include <QVariantMap>

namespace kivi::ui {

// A category pill: its texts, its count and its colors in the light and the dark palette.
QVariantMap dictionaryChipMap(DictionaryFilter::Category category, int count);

// One entry per order. The checked one is the order in effect.
QVariantList dictionarySortMenu(DictionaryFilter::Order chosen, bool metadataAvailable);

// The mark on a word or shortcut that came from an import.
Message importedHint();

// One word's row: what it shows and what a screen reader says.
QVariantMap dictionaryRowMap(const DictionaryFilter::Term &term);

} // namespace kivi::ui
