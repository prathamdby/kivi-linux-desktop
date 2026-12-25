#include "ui/models/dictionaryfilter.h"

#include "ui/models/text.h"

#include <QCollator>
#include <QLocale>
#include <QRegularExpression>

#include <algorithm>
#include <limits>

using namespace Qt::StringLiterals;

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

// A marked letter counts as the plain one unless the language makes it a letter of its own, as Danish does å.
QChar unmarked(QChar ch, const QCollator &collator) {
    const QString parts = QString(ch).normalized(QString::NormalizationForm_D);
    const auto isMark = [](QChar part) { return part.category() == QChar::Mark_NonSpacing; };
    if (parts.size() < 2 || !std::all_of(parts.begin() + 1, parts.end(), isMark))
        return ch;
    // Only letters the language holds equal leave the digits to decide. The C locale has no letters of its own.
    const bool equal = collator.locale().language() == QLocale::C
                       || collator.compare(QString(ch) + u'1', QString(parts.front()) + u'2') < 0;
    return equal ? parts.front() : ch;
}

// Sorting keeps compatibility forms apart, so only width, nonspacing marks and case go.
QString foldSort(const QString &text, const QCollator &collator) {
    const QString composed = foldWidth(text).normalized(QString::NormalizationForm_C);
    QString base;
    base.reserve(composed.size());
    for (const QChar ch : composed) {
        if (ch.category() != QChar::Mark_NonSpacing)
            base.append(unmarked(ch, collator));
    }
    return QLocale().toLower(base);
}

// Search also takes compatibility forms and curly apostrophes as their plain ones, the same in every locale.
QString foldSearch(const QString &text) {
    QString base;
    for (const QChar ch : text.normalized(QString::NormalizationForm_KD)) {
        if (ch.category() == QChar::Mark_NonSpacing)
            continue;
        base.append(ch == QChar(0x2018) || ch == QChar(0x2019) ? QChar(u'\'') : ch);
    }
    return base.normalized(QString::NormalizationForm_C).toLower();
}

bool asciiDigit(QChar ch) {
    return ch.unicode() < 128 && ch.isDigit();
}

QString trimLeadingZeros(const QString &digits) {
    int index = 0;
    while (index < digits.size() && digits.at(index) == u'0')
        ++index;
    return digits.mid(index);
}

int naturalCompare(const QString &left, const QString &right, const QCollator &collator) {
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
        const int compared = collator.compare(foldSort(left.mid(i, leftEnd - i), collator),
                                              foldSort(right.mid(j, rightEnd - j), collator));
        if (compared != 0)
            return compared;
        i = leftEnd;
        j = rightEnd;
    }
    return (left.size() - i) - (right.size() - j);
}

QString searchKey(const DictionaryFilter::Term &term) {
    QStringList parts{term.term, term.note};
    parts += term.forms;
    for (const DictionaryFilter::Category category : DictionaryFilter::normalized(term.categories)) {
        const Message label = DictionaryFilter::label(category);
        parts << shown(label) << label.english();
    }
    return foldSearch(parts.join(u'\n'));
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
        const QCollator collator;
        std::stable_sort(rows.begin(), rows.end(), [&collator](const DictionaryFilter::Term &left,
                                                               const DictionaryFilter::Term &right) {
            const int compared = naturalCompare(left.term, right.term, collator);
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
    const QCollator collator;
    return collator.compare(foldSort(left, collator), foldSort(right, collator));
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
        foldSearch(query).split(QRegularExpression(u"\\s+"_s), Qt::SkipEmptyParts);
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
    if (wire == u"people"_s)
        return Category::People;
    if (wire == u"entities"_s)
        return Category::Entities;
    if (wire == u"slang_and_acronyms"_s)
        return Category::Shorthand;
    if (wire == u"technical_terms"_s)
        return Category::Specialist;
    if (wire == u"places"_s)
        return Category::Places;
    if (wire == u"contact_details"_s)
        return Category::Contact;
    if (wire == u"other"_s)
        return Category::Other;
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

Message DictionaryFilter::about(Category category) {
    switch (category) {
    case Category::People:
        return Message{
            QT_TRANSLATE_NOOP("Kivi", "Names of people, fictional characters, bots, and AI assistants."), {}, {}};
    case Category::Entities:
        return Message{QT_TRANSLATE_NOOP("Kivi",
                                         "Organizations, products, projects, and named works such as documents and "
                                         "courses."),
                       {},
                       {}};
    case Category::Shorthand:
        return Message{QT_TRANSLATE_NOOP("Kivi",
                                         "Expressions, greetings, conversational shorthand, and preferred Roman "
                                         "spellings."),
                       {},
                       {}};
    case Category::Specialist:
        return Message{
            QT_TRANSLATE_NOOP("Kivi", "Specialist vocabulary from your work, studies, or interests."), {}, {}};
    case Category::Places:
        return Message{QT_TRANSLATE_NOOP("Kivi", "Cities, neighborhoods, landmarks, and other locations."), {}, {}};
    case Category::Contact:
        return Message{
            QT_TRANSLATE_NOOP("Kivi", "Emails, phone numbers, usernames, handles, URLs, and postal addresses."),
            {},
            {}};
    case Category::Other:
        return Message{QT_TRANSLATE_NOOP("Kivi", "Terms that don’t fit in any particular category."), {}, {}};
    }
    return {};
}

Message DictionaryFilter::title(Order order) {
    switch (order) {
    case Order::Recent:
        return Message{QT_TRANSLATE_NOOP("Kivi", "Recently added"), {}, {}};
    case Order::Alphabetical:
        return Message{QT_TRANSLATE_NOOP("Kivi", "A–Z"), {}, {}};
    case Order::Frequent:
        return Message{QT_TRANSLATE_NOOP("Kivi", "Frequently used"), {}, {}};
    case Order::Taught:
        return Message{QT_TRANSLATE_NOOP("Kivi", "Taught by you"), {}, {}};
    case Order::Learned:
        return Message{QT_TRANSLATE_NOOP("Kivi", "Learned by Kivi"), {}, {}};
    }
    return {};
}

bool DictionaryFilter::needsMetadata(Order order) {
    return order == Order::Frequent || order == Order::Taught || order == Order::Learned;
}

DictionaryFilter::Order DictionaryFilter::effectiveOrder(Order chosen, bool metadataAvailable) {
    return !metadataAvailable && needsMetadata(chosen) ? Order::Recent : chosen;
}

} // namespace kivi::ui
