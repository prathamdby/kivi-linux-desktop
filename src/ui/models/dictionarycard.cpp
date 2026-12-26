#include "ui/models/dictionarycard.h"

#include "ui/models/memoryrows.h"
#include "ui/models/text.h"

#include <QSet>
#include <QTimeZone>

#include <algorithm>

using namespace Qt::StringLiterals;

namespace kivi::ui {
namespace {

constexpr int kFixes = 3;
constexpr int kChips = 2;
constexpr int kSeededWords = 3;
constexpr int kNewDays = 7;
constexpr int kHeardForms = 2;

Message message(const char *source, const QStringList &args = {}) {
    return {source, args, {}};
}

std::optional<QDateTime> createdAt(const QString &saved) {
    if (!saved.contains(u'T'))
        return std::nullopt;
    QDateTime at = QDateTime::fromString(saved, Qt::ISODate);
    if (!at.isValid())
        return std::nullopt;
    if (at.timeSpec() == Qt::LocalTime)
        at.setTimeZone(QTimeZone::UTC);
    return at.toUTC();
}

// The first wrong forms that differ from the word and from each other.
QString heardForms(const QVariantList &wrongForms, const QString &word) {
    QStringList forms;
    QSet<QString> seen{word.toLower()};
    for (const QVariant &value : wrongForms) {
        const QString form = value.toMap().value(u"heardForm"_s).toString();
        if (seen.contains(form.toLower()) || forms.size() == kHeardForms)
            continue;
        seen.insert(form.toLower());
        forms.append(form);
    }
    return forms.join(u", "_s);
}

// Words with a date that is not ahead of now, newest first.
QVector<DictionaryWord> dated(const QVector<DictionaryWord> &words, const QDateTime &nowUtc) {
    QVector<DictionaryWord> found;
    for (const DictionaryWord &word : words) {
        if (word.createdAtUtc && *word.createdAtUtc <= nowUtc)
            found.append(word);
    }
    std::stable_sort(found.begin(), found.end(), [](const DictionaryWord &a, const DictionaryWord &b) {
        return *a.createdAtUtc > *b.createdAtUtc;
    });
    return found;
}

QVector<DictionaryFix> fixesOf(const QVector<DictionaryWord> &words) {
    QVector<DictionaryFix> fixes;
    for (const DictionaryWord &word : words.mid(0, kFixes)) {
        const QString heard = word.heard.section(u',', 0, 0).trimmed();
        const Message tip =
            heard.isEmpty()
                ? message(QT_TRANSLATE_NOOP("Kivi", "Kivi learned %1 from your takes"), {word.text})
                : message(QT_TRANSLATE_NOOP("Kivi", "Kivi heard “%1” and now writes %2"), {heard, word.text});
        fixes.append({heard, word.text, tip});
    }
    return fixes;
}

void addsWords(DictionaryCardCopy &card) {
    card.foot = message(QT_TRANSLATE_NOOP("Kivi", "Add word"));
    card.adds = true;
}

void showExamples(DictionaryCardCopy &card) {
    card.headline = message(QT_TRANSLATE_NOOP("Kivi", "Your words"));
    card.line = message(QT_TRANSLATE_NOOP("Kivi", "Kivi spells names and phrases your way"));
    card.fixes = {{u"nama metro"_s, u"Namma Metro"_s, {}}, {u"Riya"_s, u"Rhea"_s, {}}};
    addsWords(card);
}

void showSeeded(DictionaryCardCopy &card, const QVector<DictionaryWord> &recent) {
    card.mode = DictionaryCardMode::Seeded;
    card.headline = message(QT_TRANSLATE_NOOP("Kivi", "Your words"));
    card.line = message(QT_TRANSLATE_NOOP("Kivi", "Names Kivi spells your way"));
    for (const DictionaryWord &word : recent.mid(0, kChips))
        card.chips.append(word.text);
    addsWords(card);
}

void showNew(DictionaryCardCopy &card, const QVector<DictionaryWord> &fresh) {
    card.mode = DictionaryCardMode::New;
    card.headline = Message::text(grouped(fresh.size()));
    card.unit = message(fresh.size() == 1 ? QT_TRANSLATE_NOOP("Kivi", "new word")
                                          : QT_TRANSLATE_NOOP("Kivi", "new words"));
    card.line = message(QT_TRANSLATE_NOOP("Kivi", "Learned from your takes"));
    card.fixes = fixesOf(fresh);
    card.foot = message(QT_TRANSLATE_NOOP("Kivi", "Review"));
}

void showRecent(DictionaryCardCopy &card, qsizetype total, const QVector<DictionaryWord> &recent) {
    card.mode = DictionaryCardMode::Recent;
    card.headline = Message::text(grouped(total));
    card.unit = message(total == 1 ? QT_TRANSLATE_NOOP("Kivi", "word") : QT_TRANSLATE_NOOP("Kivi", "words"));
    card.line = message(QT_TRANSLATE_NOOP("Kivi", "Recently added"));
    card.fixes = fixesOf(recent);
}

Message labelOf(qsizetype total, qsizetype fresh) {
    if (total == 0)
        return message(QT_TRANSLATE_NOOP("Kivi", "Dictionary. Your words"));
    const QString count =
        fresh > 0 ? counted(fresh, QT_TRANSLATE_NOOP("Kivi", "new word"), QT_TRANSLATE_NOOP("Kivi", "new words"))
                  : counted(total, QT_TRANSLATE_NOOP("Kivi", "word"), QT_TRANSLATE_NOOP("Kivi", "words"));
    return message(QT_TRANSLATE_NOOP("Kivi", "Dictionary. %1"), {count});
}

QString modeName(DictionaryCardMode mode) {
    switch (mode) {
    case DictionaryCardMode::Empty:
        return u"empty"_s;
    case DictionaryCardMode::Seeded:
        return u"seeded"_s;
    case DictionaryCardMode::New:
        return u"new"_s;
    case DictionaryCardMode::Recent:
        return u"recent"_s;
    }
    return {};
}

QVariantMap fixMap(const DictionaryFix &fix) {
    const Message spoken =
        message(QT_TRANSLATE_NOOP("Kivi", "Kivi heard %1 and writes %2"), {fix.heard, fix.word});
    return {{u"heard"_s, fix.heard},
            {u"word"_s, fix.word},
            {u"tip"_s, shown(fix.tip)},
            {u"accessibleName"_s, fix.heard.isEmpty() ? fix.word : shown(spoken)}};
}

} // namespace

QVector<DictionaryWord> DictionaryCard::words(const QJsonObject &forest) {
    QVector<DictionaryWord> words;
    QSet<QString> seen;
    for (const QVariant &value : dictionaryRows(forest)) {
        const QVariantMap row = value.toMap();
        const QString id = row.value(u"id"_s).toString();
        const QString text = row.value(u"canonicalWords"_s).toString().trimmed();
        if (text.isEmpty() || seen.contains(id))
            continue;
        seen.insert(id);
        words.append({id.isEmpty() ? text : id, text, heardForms(row.value(u"wrongForms"_s).toList(), text),
                      row.value(u"origin"_s).toString().compare(u"kivi"_s, Qt::CaseInsensitive) == 0,
                      createdAt(row.value(u"createdAt"_s).toString())});
    }
    return words;
}

DictionaryCardCopy DictionaryCard::copy(const QVector<DictionaryWord> &words, const QDateTime &nowLocal,
                                        bool firstDay) {
    const QDateTime now = nowLocal.toUTC();
    const QVector<DictionaryWord> newest = dated(words, now);
    QVector<DictionaryWord> fresh;
    for (const DictionaryWord &word : newest) {
        if (word.learned && *word.createdAtUtc >= now.addDays(-kNewDays))
            fresh.append(word);
    }
    // With no dates to go by, the words are taken as they came.
    const QVector<DictionaryWord> recent = (newest.isEmpty() ? words : newest).mid(0, kFixes);
    const bool listed = !firstDay && !words.isEmpty();

    DictionaryCardCopy card;
    card.label = labelOf(listed ? words.size() : 0, fresh.size());
    if (!words.isEmpty() && words.size() <= kSeededWords && fresh.isEmpty())
        showSeeded(card, recent);
    else if (!listed)
        showExamples(card);
    else if (!fresh.isEmpty())
        showNew(card, fresh);
    else
        showRecent(card, words.size(), recent);
    return card;
}

QVariantMap dictionaryCardMap(const DictionaryCardCopy &card) {
    QVariantList fixes;
    for (const DictionaryFix &fix : card.fixes)
        fixes.append(fixMap(fix));
    return {{u"mode"_s, modeName(card.mode)},
            {u"label"_s, shown(card.label)},
            {u"headline"_s, shown(card.headline)},
            {u"unit"_s, shown(card.unit)},
            {u"line"_s, shown(card.line)},
            {u"fixes"_s, fixes},
            {u"chips"_s, card.chips},
            {u"foot"_s, shown(card.foot)},
            {u"adds"_s, card.adds}};
}

} // namespace kivi::ui
