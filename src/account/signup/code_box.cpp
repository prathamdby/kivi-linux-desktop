#include "account/signup/code_box.h"

#include <QChar>
#include <QStringList>

namespace kivi::account {

namespace {

QString character(uint codePoint) {
    const char32_t point = codePoint;
    return QString::fromUcs4(&point, 1);
}

QStringList codePoints(const QString &text) {
    QStringList points;
    for (const uint codePoint : text.toUcs4())
        points.append(character(codePoint));
    return points;
}

} // namespace

QString sanitizeCode(const QString &raw) {
    QStringList digits;
    for (const uint codePoint : raw.toUcs4()) {
        if (!QChar::isNumber(codePoint))
            continue;
        digits.append(character(codePoint));
        if (digits.size() == 6)
            break;
    }
    return digits.join(QString());
}

bool codeIsComplete(const QString &code) {
    return code == sanitizeCode(code) && codePoints(code).size() == 6;
}

} // namespace kivi::account
