#include "ui/models/text.h"

#include <QCoreApplication>
#include <QLocale>
#include <QTextBoundaryFinder>

using namespace Qt::StringLiterals;

namespace kivi::ui {

QString shown(const Message &message) {
    if (!message.source)
        return message.raw;
    QString text = QCoreApplication::translate("Kivi", message.source);
    for (const QString &arg : message.args)
        text = text.arg(arg);
    return text;
}

QString grouped(qint64 value) {
    return QLocale(QLocale::English, QLocale::India).toString(value);
}

QString counted(qint64 n, const char *one, const char *many) {
    return grouped(n) + u' ' + shown(Message{n == 1 ? one : many, {}, {}});
}

QString collapsed(const QString &text) {
    QString out;
    bool gap = false;
    for (const QChar ch : text) {
        const bool split = ch == u' ' || ch == u'\t' || ch == u'\r' || ch == u'\n' || ch == QChar(0x2028)
                           || ch == QChar(0x2029);
        if (split) {
            gap = !out.isEmpty();
            continue;
        }
        if (gap)
            out += u' ';
        gap = false;
        out += ch;
    }
    return out;
}

QString shortened(const QString &text, int graphemes) {
    if (graphemes <= 0)
        return {};
    if (text.isEmpty())
        return text;
    QTextBoundaryFinder finder(QTextBoundaryFinder::Grapheme, text);
    int seen = 0;
    while (finder.toNextBoundary() != -1) {
        ++seen;
        if (seen == graphemes)
            return text.left(finder.position());
    }
    return text;
}

} // namespace kivi::ui
