#include "account/signup/password_rules.h"

#include <QChar>
#include <QList>
#include <QTextBoundaryFinder>

namespace Kivi::Account {

namespace {

int graphemeCount(const QString &text) {
    if (text.isEmpty())
        return 0;
    QTextBoundaryFinder finder(QTextBoundaryFinder::Grapheme, text);
    int count = 0;
    while (finder.toNextBoundary() != -1)
        ++count;
    return count;
}

} // namespace

PasswordRules::Problem PasswordRules::problem() const {
    if (!longEnough)
        return Problem::TooShort;
    if (!hasNumber)
        return Problem::NoNumber;
    if (!hasMixedCase)
        return Problem::NoMixedCase;
    return Problem::None;
}

PasswordRules PasswordRules::evaluate(const QString &password) {
    PasswordRules rules;
    rules.longEnough = graphemeCount(password) >= 8;
    bool upper = false;
    bool lower = false;
    for (const uint codePoint : password.toUcs4()) {
        if (QChar::isNumber(codePoint))
            rules.hasNumber = true;
        if (QChar::isUpper(codePoint))
            upper = true;
        if (QChar::isLower(codePoint))
            lower = true;
    }
    rules.hasMixedCase = upper && lower;
    return rules;
}

} // namespace Kivi::Account
