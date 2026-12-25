#include "account/signup/code_box.h"

#include <QChar>
#include <QStringList>

namespace Kivi::Account {

namespace {

QStringList codePoints(const QString &text) {
    QStringList points;
    for (const uint codePoint : text.toUcs4())
        points.append(QString::fromUcs4(&codePoint, 1));
    return points;
}

} // namespace

QString sanitizeCode(const QString &raw) {
    QStringList digits;
    for (const uint codePoint : raw.toUcs4()) {
        if (!QChar::isNumber(codePoint))
            continue;
        digits.append(QString::fromUcs4(&codePoint, 1));
        if (digits.size() == 6)
            break;
    }
    return digits.join(QString());
}

bool codeIsComplete(const QString &code) {
    return code == sanitizeCode(code) && codePoints(code).size() == 6;
}

} // namespace Kivi::Account
