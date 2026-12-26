#include "ui/models/rulemarks.h"

#include "ui/models/text.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>

#include <algorithm>

using namespace Qt::StringLiterals;

namespace kivi::ui {

namespace {

struct Verdict {
    RuleRefusal refusal = RuleRefusal::None;
    QStringList parts;
};

QStringList namedParts(const QJsonValue &value) {
    QStringList parts;
    for (const QJsonValue &part : value.toArray()) {
        const QString text = part.toObject().value(u"text"_s).toString();
        if (!text.trimmed().isEmpty())
            parts.append(text);
    }
    return parts;
}

Verdict verdict(const QString &serverDetail) {
    const QJsonObject body = QJsonDocument::fromJson(serverDetail.toUtf8()).object();
    const QString code = body.value(u"error"_s).toString();
    if (code != u"rule_unsafe"_s && code != u"rule_not_a_rule"_s)
        return {};
    const QStringList unsafe = namedParts(body.value(u"unsafe_parts"_s));
    if (code == u"rule_unsafe"_s || !unsafe.isEmpty())
        return {RuleRefusal::Unsafe, unsafe};
    return {RuleRefusal::NotARule, namedParts(body.value(u"not_rule_parts"_s))};
}

bool wordRune(uint code) {
    switch (QChar::category(code)) {
    case QChar::Letter_Uppercase:
    case QChar::Letter_Lowercase:
    case QChar::Letter_Titlecase:
    case QChar::Letter_Modifier:
    case QChar::Letter_Other:
    case QChar::Mark_NonSpacing:
    case QChar::Mark_SpacingCombining:
    case QChar::Mark_Enclosing:
    case QChar::Number_DecimalDigit:
    case QChar::Number_Letter:
    case QChar::Number_Other:
        return true;
    default:
        return false;
    }
}

// Whole words, whatever the case and however many spaces stand between them.
QVector<RuleRange> matches(const QString &part, const QString &rule) {
    static const QRegularExpression spaces(u"\\s+"_s, QRegularExpression::UseUnicodePropertiesOption);
    QStringList words = part.split(spaces, Qt::SkipEmptyParts);
    if (words.isEmpty())
        return {};
    for (QString &word : words)
        word = QRegularExpression::escape(word);
    QString pattern = words.join(u"\\s+"_s);
    const auto runes = part.toUcs4();
    if (wordRune(runes.front()))
        pattern.prepend(u"(?<![\\p{L}\\p{N}\\p{M}])"_s);
    if (wordRune(runes.back()))
        pattern.append(u"(?![\\p{L}\\p{N}\\p{M}])"_s);
    const QRegularExpression expression(
        pattern, QRegularExpression::CaseInsensitiveOption | QRegularExpression::UseUnicodePropertiesOption);
    QVector<RuleRange> found;
    for (auto it = expression.globalMatch(rule); it.hasNext();) {
        const QRegularExpressionMatch match = it.next();
        if (match.capturedLength() > 0)
            found.append({int(match.capturedStart()), int(match.capturedLength())});
    }
    return found;
}

QVector<RuleRange> rangesOf(const QString &part, const QString &rule) {
    const QString trimmed = part.trimmed();
    const QVector<RuleRange> direct = matches(trimmed, rule);
    if (!direct.isEmpty())
        return direct;
    const auto skipped = [](QChar ch) { return ch.isSpace() || ch.isPunct(); };
    qsizetype start = 0;
    qsizetype end = trimmed.size();
    while (start < end && skipped(trimmed.at(start)))
        ++start;
    while (end > start && skipped(trimmed.at(end - 1)))
        --end;
    return matches(trimmed.mid(start, end - start), rule);
}

QVector<RuleRange> wholeRule(const QString &rule) {
    const QString words = rule.trimmed();
    if (words.isEmpty())
        return {};
    return {{int(rule.indexOf(words)), int(words.size())}};
}

QVector<RuleRange> marked(const Verdict &verdict, const QString &rule) {
    if (verdict.refusal == RuleRefusal::None)
        return {};
    QVector<RuleRange> found;
    for (const QString &part : verdict.parts)
        found += rangesOf(part, rule);
    const auto order = [](const RuleRange &range) { return std::pair(range.start, range.length); };
    std::sort(found.begin(), found.end(),
              [order](const RuleRange &a, const RuleRange &b) { return order(a) < order(b); });
    found.erase(std::unique(found.begin(), found.end(),
                            [order](const RuleRange &a, const RuleRange &b) { return order(a) == order(b); }),
                found.end());
    return found.isEmpty() ? wholeRule(rule) : found;
}

} // namespace

RuleRefusal RuleMarks::refusal(const QString &serverDetail) {
    return verdict(serverDetail).refusal;
}

QVector<RuleRange> RuleMarks::refused(const QString &rule, const QString &serverDetail) {
    return marked(verdict(serverDetail), rule);
}

Message RuleMarks::help(const QString &rule, const QString &serverDetail) {
    const Verdict found = verdict(serverDetail);
    QStringList quoted;
    for (const RuleRange &range : marked(found, rule))
        quoted.append(u'"' + rule.mid(range.start, range.length) + u'"');
    if (quoted.isEmpty())
        return {};
    const char *sentence = found.refusal == RuleRefusal::Unsafe ? QT_TRANSLATE_NOOP("Kivi", "Kivi can't use %1.")
                                                                : QT_TRANSLATE_NOOP("Kivi", "Not a rule: %1.");
    return {sentence, {quoted.join(u", "_s)}};
}

} // namespace kivi::ui
