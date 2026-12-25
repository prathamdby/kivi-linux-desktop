#include "ui/models/dictionaryfilter.h"

#include <QLocale>
#include <QRegularExpression>

#include <algorithm>
#include <limits>

namespace kivi::ui {

namespace {

// A compatibility form stays itself. Only a width variant is folded here.
QString foldWidth(const QString &text) {
    QString out;
    out.reserve(text.size());
    for (const QChar ch : text) {
        const ushort code = ch.unicode();
        if (code == 0x3000 || (code >= 0xFF00 && code <= 0xFFEF))
            out.append(QString(ch).normalized(QString::NormalizationForm_KD));
        else
            out.append(ch);
    }
    return out;
}

QString foldMatch(const QString &text) {
    const QString decomposed = foldWidth(text).normalized(QString::NormalizationForm_D);
    QString base;
    base.reserve(decomposed.size());
    for (const QChar ch : decomposed) {
        if (ch.category() == QChar::Mark_NonSpacing)
            continue;
        base.append(ch);
    }
    return QLocale().toLower(base);
}

bool asciiDigit(QChar ch) {
    return ch.unicode() < 128 && ch.isDigit();
}

QString trimLeadingZeros(const QString &digits) {
    int index = 0;
    while (index < digits.size() && digits.at(index) == QLatin1Char('0'))
        ++index;
    return digits.mid(index);
}

int naturalCompare(const QString &left, const QString &right) {
    int i = 0;
    int j = 0;
    while (i < left.size() && j < right.size()) {
        if (asciiDigit(left.at(i)) && asciiDigit(right.at(j))) {
            const int leftStart = i;
            const int rightStart = j;
            while (i < left.size() && asciiDigit(left.at(i)))
                ++i;
            while (j < right.size() && asciiDigit(right.at(j)))
                ++j;
            const QString leftDigits = trimLeadingZeros(left.mid(leftStart, i - leftStart));
            const QString rightDigits = trimLeadingZeros(right.mid(rightStart, j - rightStart));
            if (leftDigits.size() != rightDigits.size())
                return leftDigits.size() < rightDigits.size() ? -1 : 1;
            const int compared = QString::compare(leftDigits, rightDigits);
            if (compared != 0)
                return compared;
            continue;
        }
        int leftEnd = i;
        int rightEnd = j;
        while (leftEnd < left.size() && !asciiDigit(left.at(leftEnd)))
            ++leftEnd;
        while (rightEnd < right.size() && !asciiDigit(right.at(rightEnd)))
            ++rightEnd;
        const int compared = QString::compare(foldMatch(left.mid(i, leftEnd - i)),
                                              foldMatch(right.mid(j, rightEnd - j)));
        if (compared != 0)
            return compared;
        i = leftEnd;
        j = rightEnd;
    }
    return (left.size() - i) - (right.size() - j);
}

bool needsMetadata(DictionaryFilter::Order order) {
    return order == DictionaryFilter::Order::Frequent || order == DictionaryFilter::Order::Taught
           || order == DictionaryFilter::Order::Learned;
}

DictionaryFilter::Order effectiveOrder(DictionaryFilter::Order order, bool metadataAvailable) {
    if (!metadataAvailable && needsMetadata(order))
        return DictionaryFilter::Order::Recent;
    return order;
}

QString searchKey(const DictionaryFilter::Term &term) {
    QStringList parts{term.term, term.note};
    parts += term.forms;
    for (const DictionaryFilter::Category category : DictionaryFilter::normalized(term.categories))
        parts.append(DictionaryFilter::label(category).english());
    return foldMatch(parts.join(QLatin1Char('\n')));
}

bool matchesQuery(const DictionaryFilter::Term &term, const QStringList &words) {
    if (words.isEmpty())
        return true;
    const QString key = searchKey(term);
    for (const QString &word : words) {
        if (!key.contains(word))
            return false;
    }
    return true;
}

bool orderKeeps(const DictionaryFilter::Term &term, DictionaryFilter::Order order) {
    if (order == DictionaryFilter::Order::Taught)
        return term.origin == DictionaryFilter::Origin::Taught;
    if (order == DictionaryFilter::Order::Learned)
        return term.origin == DictionaryFilter::Origin::Learned;
    return true;
}

bool categorySelected(const DictionaryFilter::Term &term, const QList<DictionaryFilter::Category> &selected) {
    for (const DictionaryFilter::Category category : DictionaryFilter::normalized(term.categories)) {
        if (selected.contains(category))
            return true;
    }
    return false;
}

qint64 addedKey(const DictionaryFilter::Term &term) {
    return term.addedAt.isValid() ? term.addedAt.toMSecsSinceEpoch() : std::numeric_limits<qint64>::min();
}

bool idBefore(const DictionaryFilter::Term &left, const DictionaryFilter::Term &right) {
    return QString::compare(left.id, right.id) < 0;
}

void sortKept(QList<DictionaryFilter::Term> &rows, DictionaryFilter::Order order) {
    if (order == DictionaryFilter::Order::Alphabetical) {
        std::stable_sort(rows.begin(), rows.end(), [](const DictionaryFilter::Term &left,
                                                      const DictionaryFilter::Term &right) {
            const int compared = naturalCompare(left.term, right.term);
            if (compared != 0)
                return compared < 0;
            return idBefore(left, right);
        });
        return;
    }
    if (order == DictionaryFilter::Order::Frequent) {
        std::stable_sort(rows.begin(), rows.end(), [](const DictionaryFilter::Term &left,
                                                      const DictionaryFilter::Term &right) {
            if (left.usage != right.usage)
                return left.usage > right.usage;
            const qint64 leftAdded = addedKey(left);
            const qint64 rightAdded = addedKey(right);
            if (leftAdded != rightAdded)
                return leftAdded > rightAdded;
            return idBefore(left, right);
        });
        return;
    }
    std::stable_sort(rows.begin(), rows.end(), [](const DictionaryFilter::Term &left,
                                                  const DictionaryFilter::Term &right) {
        const qint64 leftAdded = addedKey(left);
        const qint64 rightAdded = addedKey(right);
        if (leftAdded != rightAdded)
            return leftAdded > rightAdded;
        return idBefore(left, right);
    });
}

} // namespace

int DictionaryFilter::compare(const QString &left, const QString &right) const {
    return QString::compare(foldMatch(left), foldMatch(right));
}

QStringList DictionaryFilter::heardForms(const QStringList &forms) const {
    QStringList kept;
    const QLocale culture;
    for (const QString &form : forms) {
        if (form.trimmed().isEmpty())
            continue;
        const QString folded = culture.toLower(form);
        bool seen = false;
        for (const QString &existing : kept) {
            if (culture.toLower(existing) == folded) {
                seen = true;
                break;
            }
        }
        if (!seen)
            kept.append(form);
    }
    return kept;
}

DictionaryFilter::Kept DictionaryFilter::keep(const QList<Term> &terms, const QString &query,
                                              const QList<Category> &categories, Order order,
                                              bool metadataAvailable) const {
    const Order orderNow = effectiveOrder(order, metadataAvailable);
    const QStringList words =
        foldMatch(query).split(QRegularExpression(QStringLiteral("\\s+")), Qt::SkipEmptyParts);
    QList<Term> matched;
    for (const Term &term : terms) {
        if (!matchesQuery(term, words) || !orderKeeps(term, orderNow))
            continue;
        matched.append(term);
    }

    Kept kept;
    kept.all = matched.size();
    for (const Term &term : matched) {
        for (const Category category : normalized(term.categories))
            ++kept.counts[static_cast<int>(category)];
    }
    if (!categories.isEmpty()) {
        QList<Term> selected;
        for (const Term &term : matched) {
            if (categorySelected(term, categories))
                selected.append(term);
        }
        matched = std::move(selected);
    }
    sortKept(matched, orderNow);
    kept.rows = std::move(matched);
    return kept;
}

QList<DictionaryFilter::Category> DictionaryFilter::normalized(const QList<Category> &raw) {
    QList<Category> stored;
    for (const Category category : raw) {
        if (category == Category::Other || stored.contains(category))
            continue;
        stored.append(category);
    }
    if (stored.isEmpty())
        stored.append(Category::Other);
    return stored;
}

std::optional<DictionaryFilter::Category> DictionaryFilter::categoryFromWire(const QString &wire) {
    if (wire == QLatin1String("people"))
        return Category::People;
    if (wire == QLatin1String("entities"))
        return Category::Entities;
    if (wire == QLatin1String("slang_and_acronyms"))
        return Category::Shorthand;
    if (wire == QLatin1String("technical_terms"))
        return Category::Specialist;
    if (wire == QLatin1String("places"))
        return Category::Places;
    if (wire == QLatin1String("contact_details"))
        return Category::Contact;
    if (wire == QLatin1String("other"))
        return Category::Other;
    return std::nullopt;
}

std::optional<DictionaryFilter::Order> DictionaryFilter::orderFromWire(const QString &wire) {
    if (wire == QLatin1String("recent"))
        return Order::Recent;
    if (wire == QLatin1String("alphabetical"))
        return Order::Alphabetical;
    if (wire == QLatin1String("frequent"))
        return Order::Frequent;
    if (wire == QLatin1String("taught"))
        return Order::Taught;
    if (wire == QLatin1String("learned"))
        return Order::Learned;
    return std::nullopt;
}

std::optional<DictionaryFilter::Origin> DictionaryFilter::originFromWire(const QString &wire) {
    if (wire == QLatin1String("manual"))
        return Origin::Taught;
    if (wire == QLatin1String("kivi"))
        return Origin::Learned;
    return std::nullopt;
}

Message DictionaryFilter::label(Category category) {
    switch (category) {
    case Category::People:
        return Message{QT_TRANSLATE_NOOP("Kivi", "People"), {}, {}};
    case Category::Entities:
        return Message{QT_TRANSLATE_NOOP("Kivi", "Entities"), {}, {}};
    case Category::Shorthand:
        return Message{QT_TRANSLATE_NOOP("Kivi", "Shorthand & phrases"), {}, {}};
    case Category::Specialist:
        return Message{QT_TRANSLATE_NOOP("Kivi", "Specialist terms"), {}, {}};
    case Category::Places:
        return Message{QT_TRANSLATE_NOOP("Kivi", "Places"), {}, {}};
    case Category::Contact:
        return Message{QT_TRANSLATE_NOOP("Kivi", "Contact details"), {}, {}};
    case Category::Other:
        return Message{QT_TRANSLATE_NOOP("Kivi", "Other"), {}, {}};
    }
    return {};
}

} // namespace kivi::ui
