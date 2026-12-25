#include "account/dictionary_filter.h"

#include <QJsonArray>
#include <QJsonValue>
#include <QRegularExpression>
#include <QSet>
#include <QUrl>

#include <algorithm>
#include <functional>
#include <limits>

namespace Kivi {

namespace {

bool isKnownCategory(const QString &wire) {
    for (const auto &category : dictionaryCategoryInfo())
        if (category.wire == wire)
            return true;
    return false;
}

QString parseWireCategory(const QJsonValue &value) {
    const QString wire = value.toString().trimmed();
    return isKnownCategory(wire) ? wire : QString();
}

QDateTime parseAddedAt(const QString &value) {
    if (value.trimmed().isEmpty())
        return {};
    QDateTime parsed = QDateTime::fromString(value, Qt::ISODateWithMs);
    if (!parsed.isValid())
        parsed = QDateTime::fromString(value, Qt::ISODate);
    if (!parsed.isValid())
        return {};
    if (parsed.timeSpec() == Qt::LocalTime)
        parsed = QDateTime(parsed.date(), parsed.time(), Qt::UTC);
    return parsed.toUTC();
}

qint64 addedAtKey(const DictionaryItem &item) {
    return item.addedAt.isValid() ? item.addedAt.toMSecsSinceEpoch() : std::numeric_limits<qint64>::min();
}

QStringList scopeNamesOf(const QJsonValue &scopesValue, const QHash<QString, QString> &catalogNames) {
    QStringList names;
    for (const QJsonValue &scopeValue : scopesValue.toArray()) {
        const QJsonObject scope = scopeValue.toObject();
        QString name = scope.value(QStringLiteral("display_name")).toString().trimmed();
        if (name.isEmpty())
            name = catalogNames.value(scope.value(QStringLiteral("scope_node_id")).toString()).trimmed();
        if (name.isEmpty())
            name = scope.value(QStringLiteral("scope_node_id")).toString().trimmed();
        if (!name.isEmpty() && !names.contains(name))
            names.append(name);
    }
    return names;
}

QString foldCaseWidth(const QString &text) {
    const QString decomposed = text.normalized(QString::NormalizationForm_KD);
    QString out;
    out.reserve(decomposed.size());
    for (const QChar ch : decomposed) {
        if (ch.category() == QChar::Mark_NonSpacing)
            continue;
        out.append((ch == QChar(0x2018) || ch == QChar(0x2019)) ? QLatin1Char('\'') : ch);
    }
    return out.normalized(QString::NormalizationForm_KC).toLower();
}

int naturalCompare(const QString &left, const QString &right) {
    const QString a = foldCaseWidth(left);
    const QString b = foldCaseWidth(right);
    int i = 0;
    int j = 0;
    while (i < a.size() && j < b.size()) {
        if (a.at(i).isDigit() && b.at(j).isDigit() && a.at(i).unicode() < 128 && b.at(j).unicode() < 128) {
            int ai = i;
            int bj = j;
            while (i < a.size() && a.at(i).unicode() < 128 && a.at(i).isDigit())
                ++i;
            while (j < b.size() && b.at(j).unicode() < 128 && b.at(j).isDigit())
                ++j;
            QString an = a.mid(ai, i - ai);
            QString bn = b.mid(bj, j - bj);
            while (an.size() > 1 && an.startsWith(QLatin1Char('0')))
                an.remove(0, 1);
            while (bn.size() > 1 && bn.startsWith(QLatin1Char('0')))
                bn.remove(0, 1);
            if (an.size() != bn.size())
                return an.size() < bn.size() ? -1 : 1;
            const int cmp = an.compare(bn);
            if (cmp != 0)
                return cmp;
            continue;
        }
        int ai = i;
        int bj = j;
        while (ai < a.size() && !(a.at(ai).unicode() < 128 && a.at(ai).isDigit()))
            ++ai;
        while (bj < b.size() && !(b.at(bj).unicode() < 128 && b.at(bj).isDigit()))
            ++bj;
        const int cmp = QString::compare(a.mid(i, ai - i), b.mid(j, bj - j));
        if (cmp != 0)
            return cmp;
        i = ai;
        j = bj;
    }
    return (a.size() - i) - (b.size() - j);
}

bool lessById(const DictionaryItem &a, const DictionaryItem &b) {
    return a.id < b.id;
}

struct ParsedMetadata {
    bool available = false;
    bool labelsEditable = true;
    QHash<QString, QJsonObject> terms;
};

ParsedMetadata parseMetadata(const QJsonObject &forest) {
    ParsedMetadata metadata;
    const QJsonValue value = forest.value(QStringLiteral("dictionary_metadata"));
    if (!value.isObject()) {
        metadata.available = false;
        metadata.labelsEditable = true;
        return metadata;
    }
    const QJsonObject block = value.toObject();
    if (block.value(QStringLiteral("version")).toInt(-1) != 1) {
        metadata.available = false;
        metadata.labelsEditable = false;
        return metadata;
    }
    metadata.available = true;
    metadata.labelsEditable = block.value(QStringLiteral("labels_editable")).toBool(true);
    for (const QJsonValue &termValue : block.value(QStringLiteral("terms")).toArray()) {
        const QJsonObject term = termValue.toObject();
        const QString id = term.value(QStringLiteral("object_id")).toString();
        if (!id.isEmpty())
            metadata.terms.insert(id, term);
    }
    return metadata;
}

} // namespace

const QVector<DictionaryCategoryInfo> &dictionaryCategoryInfo() {
    static const QVector<DictionaryCategoryInfo> info{
        {QStringLiteral("people"), QStringLiteral("People"),
         QStringLiteral("Names of people, fictional characters, bots, and AI assistants.")},
        {QStringLiteral("entities"), QStringLiteral("Entities"),
         QStringLiteral("Organizations, products, projects, and named works such as documents and courses.")},
        {QStringLiteral("slang_and_acronyms"), QStringLiteral("Shorthand & phrases"),
         QStringLiteral("Expressions, greetings, conversational shorthand, and preferred Roman spellings.")},
        {QStringLiteral("technical_terms"), QStringLiteral("Specialist terms"),
         QStringLiteral("Specialist vocabulary from your work, studies, or interests.")},
        {QStringLiteral("places"), QStringLiteral("Places"),
         QStringLiteral("Cities, neighborhoods, landmarks, and other locations.")},
        {QStringLiteral("contact_details"), QStringLiteral("Contact details"),
         QStringLiteral("Emails, phone numbers, usernames, handles, URLs, and postal addresses.")},
        {QStringLiteral("other"), QStringLiteral("Other"),
         QStringLiteral("Terms that don’t fit in any particular category.")},
    };
    return info;
}

QString dictionaryCategoryLabel(const QString &wire) {
    for (const auto &category : dictionaryCategoryInfo())
        if (category.wire == wire)
            return category.label;
    return QStringLiteral("Other");
}

QString dictionaryCategoryAbout(const QString &wire) {
    for (const auto &category : dictionaryCategoryInfo())
        if (category.wire == wire)
            return category.about;
    return {};
}

QStringList storedDictionaryCategories(const QStringList &categories) {
    QStringList stored;
    for (const QString &raw : categories) {
        const QString wire = raw.trimmed();
        const QString canonical = isKnownCategory(wire) ? wire : QString();
        if (canonical.isEmpty() || canonical == QLatin1String("other") || stored.contains(canonical))
            continue;
        stored.append(canonical);
    }
    return stored;
}

QStringList normalizedDictionaryCategories(const QStringList &categories) {
    const QStringList stored = storedDictionaryCategories(categories);
    return stored.isEmpty() ? QStringList{QStringLiteral("other")} : stored;
}

QString foldDictionaryText(const QString &text) {
    if (text.isEmpty())
        return {};
    const QString decomposed = text.normalized(QString::NormalizationForm_KD);
    QString out;
    out.reserve(decomposed.size());
    for (const QChar ch : decomposed) {
        if (ch.category() == QChar::Mark_NonSpacing)
            continue;
        out.append((ch == QChar(0x2018) || ch == QChar(0x2019)) ? QLatin1Char('\'') : ch);
    }
    return out.normalized(QString::NormalizationForm_C).toLower();
}

bool dictionaryMetadataAvailable(const QJsonObject &forest) {
    return parseMetadata(forest).available;
}

QString DictionaryItem::leadCategory() const {
    return categories.isEmpty() ? QStringLiteral("other") : categories.constFirst();
}

QStringList DictionaryItem::categoryLabels() const {
    QStringList labels;
    for (const QString &category : categories)
        labels.append(dictionaryCategoryLabel(category));
    return labels;
}

QString DictionaryItem::spokenLabel() const {
    QStringList parts{term};
    if (!note.trimmed().isEmpty())
        parts.append(note.trimmed());
    if (!forms.isEmpty())
        parts.append(QStringLiteral("Wrong forms: ") + forms.join(QStringLiteral(", ")));
    parts.append(categoryLabels().join(QStringLiteral(", ")));
    if (learned())
        parts.append(QStringLiteral("Learned by Kivi"));
    else if (taught())
        parts.append(QStringLiteral("Taught by you"));
    if (readOnly)
        parts.append(QStringLiteral("Team term"));
    if (imported)
        parts.append(QStringLiteral("Imported from Wispr Flow"));
    return parts.join(QStringLiteral(". "));
}

DictionaryItem DictionaryItem::fromVariantMap(const QVariantMap &map) {
    DictionaryItem item;
    item.id = map.value(QStringLiteral("id")).toString();
    item.term = map.value(QStringLiteral("term")).toString();
    item.note = map.value(QStringLiteral("note")).toString();
    item.forms = map.value(QStringLiteral("forms")).toStringList();
    item.categories = normalizedDictionaryCategories(map.value(QStringLiteral("categories")).toStringList());
    item.origin = map.value(QStringLiteral("origin")).toString();
    item.readOnly = map.value(QStringLiteral("readOnly")).toBool();
    item.usage = map.value(QStringLiteral("usage")).toInt();
    item.addedAt = map.value(QStringLiteral("addedAt")).toDateTime();
    item.imported = map.value(QStringLiteral("imported")).toBool();
    item.labelsEditable = map.value(QStringLiteral("labelsEditable"), true).toBool();
    item.search = foldDictionaryText(item.term + QLatin1Char('\n') + item.note + QLatin1Char('\n')
                                    + item.forms.join(QLatin1Char('\n')) + QLatin1Char('\n')
                                    + item.categoryLabels().join(QLatin1Char('\n')));
    return item;
}

QVector<DictionaryItem> dictionaryItems(const QJsonObject &forest, const QStringList &importedIds) {
    const ParsedMetadata metadata = parseMetadata(forest);
    QSet<QString> personalScopes;
    QHash<QString, QString> catalogNames;
    QString rootScope;
    const QJsonArray catalogs = forest.value(QStringLiteral("scope_catalog")).toArray();
    for (const QJsonValue &value : catalogs) {
        const QJsonObject scope = value.toObject();
        const QString id = scope.value(QStringLiteral("id")).toString();
        if (catalogNames.value(id).isEmpty())
            catalogNames.insert(id, scope.value(QStringLiteral("display_name")).toString());
    }
    for (const QJsonValue &value : catalogs) {
        const QJsonObject scope = value.toObject();
        if (scope.value(QStringLiteral("scope_type")).toString() == QLatin1String("everywhere")) {
            rootScope = scope.value(QStringLiteral("id")).toString();
            break;
        }
    }
    for (const QJsonValue &value : catalogs) {
        const QJsonObject scope = value.toObject();
        const QString id = scope.value(QStringLiteral("id")).toString();
        if (id.isEmpty())
            continue;
        bool personal = !rootScope.isEmpty() && id == rootScope;
        if (!personal && !rootScope.isEmpty()) {
            for (const QJsonValue &ancestor : scope.value(QStringLiteral("ancestor_scope_node_ids")).toArray()) {
                if (ancestor.toString() == rootScope) {
                    personal = true;
                    break;
                }
            }
        }
        if (personal)
            personalScopes.insert(id);
    }

    QVector<DictionaryItem> result;
    std::function<void(const QJsonArray &)> walk = [&](const QJsonArray &trees) {
        for (const QJsonValue &treeValue : trees) {
            const QJsonObject tree = treeValue.toObject();
            const QJsonObject node = tree.value(QStringLiteral("node")).toObject();
            const QString state = node.value(QStringLiteral("state")).toString(QStringLiteral("active"));
            const QString kind = node.value(QStringLiteral("kind")).toString();
            if (state == QLatin1String("active") && kind != QLatin1String("suppression")) {
                const QString id = node.value(QStringLiteral("id")).toString();
                const QJsonObject termMeta = metadata.terms.value(id);
                const bool hasTermMeta = !termMeta.isEmpty();
                QStringList rawCategories;
                bool unknownCategory = false;
                if (hasTermMeta) {
                    for (const QJsonValue &categoryValue : termMeta.value(QStringLiteral("categories")).toArray()) {
                        const QString raw = categoryValue.toString().trimmed();
                        if (!raw.isEmpty() && parseWireCategory(categoryValue).isEmpty())
                            unknownCategory = true;
                        if (!parseWireCategory(categoryValue).isEmpty())
                            rawCategories.append(parseWireCategory(categoryValue));
                    }
                }
                DictionaryItem item;
                item.id = id;
                item.term = node.value(QStringLiteral("canonical_words")).toString();
                item.note = node.value(QStringLiteral("description")).toString();
                item.categories = normalizedDictionaryCategories(rawCategories);
                item.origin = node.value(QStringLiteral("origin")).toString().trimmed().toLower();
                item.usage = termMeta.value(QStringLiteral("usage_count")).toInt(0);
                item.addedAt = parseAddedAt(node.value(QStringLiteral("created_at")).toString());
                item.scopeNames = scopeNamesOf(node.value(QStringLiteral("scopes")), catalogNames);
                item.imported = importedIds.contains(id);
                item.labelsEditable = !metadata.available
                                          ? (metadata.labelsEditable || hasTermMeta)
                                          : (metadata.labelsEditable && !unknownCategory
                                             && termMeta.value(QStringLiteral("labels_editable")).toBool(true));
                if (metadata.available && !hasTermMeta)
                    item.labelsEditable = metadata.labelsEditable;

                for (const QJsonValue &aliasValue : tree.value(QStringLiteral("aliases")).toArray()) {
                    const QJsonObject alias = aliasValue.toObject();
                    if (alias.value(QStringLiteral("alias_source")).toString() == QLatin1String("generated"))
                        continue;
                    const QJsonValue aliasState = alias.value(QStringLiteral("state"));
                    if (aliasState.isString() && aliasState.toString() != QLatin1String("active"))
                        continue;
                    const QString form = alias.value(QStringLiteral("heard_form")).toString().trimmed();
                    if (form.isEmpty())
                        continue;
                    bool duplicate = false;
                    for (const QString &existing : item.forms)
                        if (existing.compare(form, Qt::CaseInsensitive) == 0) {
                            duplicate = true;
                            break;
                        }
                    if (!duplicate)
                        item.forms.append(form);
                }

                bool readOnly = false;
                for (const QJsonValue &scopeValue : node.value(QStringLiteral("scopes")).toArray()) {
                    const QString scopeId = scopeValue.toObject().value(QStringLiteral("scope_node_id")).toString();
                    if (!scopeId.isEmpty() && !personalScopes.contains(scopeId)) {
                        readOnly = true;
                        break;
                    }
                }
                item.readOnly = readOnly;
                item.search = foldDictionaryText(item.term + QLatin1Char('\n') + item.note + QLatin1Char('\n')
                                                + item.forms.join(QLatin1Char('\n')) + QLatin1Char('\n')
                                                + item.categoryLabels().join(QLatin1Char('\n')));
                result.append(item);
            }
            walk(tree.value(QStringLiteral("children")).toArray());
        }
    };
    walk(forest.value(QStringLiteral("trees")).toArray());
    return result;
}

const QVector<DictionaryOrderInfo> &dictionaryOrders() {
    static const QVector<DictionaryOrderInfo> orders{
        {QStringLiteral("recent"), QStringLiteral("Recently added"), false},
        {QStringLiteral("frequent"), QStringLiteral("Frequently used"), true},
        {QStringLiteral("alphabetical"), QStringLiteral("A–Z"), false},
        {QStringLiteral("taught"), QStringLiteral("Taught by you"), true},
        {QStringLiteral("learned"), QStringLiteral("Learned by Kivi"), true},
    };
    return orders;
}

QString dictionaryOrderTitle(const QString &order) {
    for (const auto &entry : dictionaryOrders())
        if (entry.id == order)
            return entry.title;
    return QStringLiteral("Recently added");
}

bool dictionaryOrderNeedsMetadata(const QString &order) {
    for (const auto &entry : dictionaryOrders())
        if (entry.id == order)
            return entry.needsMetadata;
    return false;
}

QString effectiveDictionaryOrder(const QString &requested, bool metadataAvailable) {
    if (metadataAvailable || !dictionaryOrderNeedsMetadata(requested))
        return requested;
    return QStringLiteral("recent");
}

DictionaryFilterResult applyDictionaryFilter(const QVector<DictionaryItem> &items, const DictionaryFilter &filter) {
    DictionaryFilterResult result;
    const QString effectiveOrder = effectiveDictionaryOrder(filter.order, filter.metadataAvailable);
    QStringList words = foldDictionaryText(filter.query).split(QRegularExpression(QStringLiteral("\\s+")), Qt::SkipEmptyParts);
    QVector<DictionaryItem> filtered;
    for (const DictionaryItem &item : items) {
        bool matches = true;
        for (const QString &word : words) {
            if (!item.search.contains(word, Qt::CaseSensitive)) {
                matches = false;
                break;
            }
        }
        if (!matches)
            continue;
        if (effectiveOrder == QLatin1String("taught") && !item.taught())
            continue;
        if (effectiveOrder == QLatin1String("learned") && !item.learned())
            continue;
        filtered.append(item);
    }
    result.all = filtered.size();
    for (const DictionaryItem &item : filtered) {
        for (const QString &category : item.categories)
            result.categoryCounts[category] += 1;
    }
    QVector<DictionaryItem> rows;
    QSet<QString> selected;
    for (const QString &category : filter.categories)
        selected.insert(category);
    for (const DictionaryItem &item : filtered) {
        if (selected.isEmpty())
            rows.append(item);
        else {
            for (const QString &category : item.categories) {
                if (selected.contains(category)) {
                    rows.append(item);
                    break;
                }
            }
        }
    }
    if (effectiveOrder == QLatin1String("alphabetical")) {
        std::stable_sort(rows.begin(), rows.end(), [](const DictionaryItem &a, const DictionaryItem &b) {
            const int cmp = naturalCompare(a.term, b.term);
            if (cmp != 0)
                return cmp < 0;
            return lessById(a, b);
        });
    } else if (effectiveOrder == QLatin1String("frequent")) {
        std::stable_sort(rows.begin(), rows.end(), [](const DictionaryItem &a, const DictionaryItem &b) {
            if (a.usage != b.usage)
                return a.usage > b.usage;
            const qint64 left = addedAtKey(a);
            const qint64 right = addedAtKey(b);
            if (left != right)
                return left > right;
            return lessById(a, b);
        });
    } else {
        std::stable_sort(rows.begin(), rows.end(), [](const DictionaryItem &a, const DictionaryItem &b) {
            const qint64 left = addedAtKey(a);
            const qint64 right = addedAtKey(b);
            if (left != right)
                return left > right;
            return lessById(a, b);
        });
    }
    result.rows = rows;
    return result;
}

DictionaryEmptyState dictionaryEmptyState(const QString &query, bool categoryFilterActive, int visibleRows) {
    DictionaryEmptyState state;
    if (visibleRows > 0)
        return state;
    const QString trimmed = query.trimmed();
    if (!trimmed.isEmpty()) {
        state.visible = true;
        state.title = QStringLiteral("No matching words");
        state.subtitle = QStringLiteral("Nothing matches “%1”. Try a wrong form or part of the word.").arg(trimmed);
        state.actionLabel = QStringLiteral("Clear search");
        state.action = QStringLiteral("clearSearch");
        return state;
    }
    if (categoryFilterActive) {
        state.visible = true;
        state.title = QStringLiteral("No matching words");
        state.subtitle = QStringLiteral("Nothing in these categories yet.");
        state.actionLabel = QStringLiteral("Show all words");
        state.action = QStringLiteral("clearCategories");
    }
    return state;
}

DictionaryRowView dictionaryRowView(const DictionaryItem &item) {
    DictionaryRowView view;
    view.id = item.id;
    view.term = item.term;
    view.leadCategory = item.leadCategory();
    view.leadLabel = dictionaryCategoryLabel(view.leadCategory);
    view.categoriesTooltip = item.categoryLabels().join(QStringLiteral(", "));
    const int shown = qMin(4, item.forms.size());
    for (int i = 0; i < shown; ++i)
        view.chips.append(item.forms.at(i));
    view.overflow = qMax(0, item.forms.size() - 4);
    view.learned = item.learned();
    view.readOnly = item.readOnly;
    view.imported = item.imported;
    view.spokenLabel = item.spokenLabel();
    view.accessibleName = view.spokenLabel;
    view.helpText = item.readOnly ? QStringLiteral("Opens this team term") : QStringLiteral("Opens this term to edit");
    return view;
}

QStringList dictionaryCategoryMenu() {
    QStringList wires;
    for (const auto &category : dictionaryCategoryInfo())
        wires.append(category.wire);
    return wires;
}


} // namespace Kivi
