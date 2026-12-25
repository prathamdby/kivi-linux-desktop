#include "core/message.h"

#include <QCoreApplication>

#include <algorithm>

namespace {

struct Mark {
    int at = 0;
    int length = 0;
    int number = 0;
};

int digit(QChar c) {
    const char16_t value = c.unicode();
    if (value < u'0' || value > u'9')
        return -1;
    return value - u'0';
}

// Same marks as QString::arg: '%' , optional 'L', then one or two digits.
QList<Mark> marksOf(const QString &text) {
    QList<Mark> marks;
    const int size = text.size();
    for (int i = 0; i + 1 < size; ++i) {
        if (text.at(i) != u'%')
            continue;
        int cursor = i + 1;
        if (text.at(cursor) == u'L') {
            ++cursor;
            if (cursor >= size)
                break;
        }
        const int first = digit(text.at(cursor));
        if (first < 0)
            continue;
        ++cursor;
        int number = first;
        if (cursor < size) {
            const int second = digit(text.at(cursor));
            if (second >= 0) {
                number = number * 10 + second;
                ++cursor;
            }
        }
        marks.append(Mark{i, cursor - i, number});
        i = cursor - 1;
    }
    return marks;
}

} // namespace

namespace kivi::core {

QString fill(const QString &text, const QStringList &args) {
    if (args.isEmpty() || text.isEmpty())
        return text;
    const QList<Mark> marks = marksOf(text);
    if (marks.isEmpty())
        return text;

    QList<int> numbers;
    numbers.reserve(marks.size());
    for (const Mark &mark : marks)
        numbers.append(mark.number);
    std::sort(numbers.begin(), numbers.end());
    numbers.erase(std::unique(numbers.begin(), numbers.end()), numbers.end());
    if (numbers.size() > args.size())
        numbers.resize(args.size());

    QString out;
    int cursor = 0;
    for (const Mark &mark : marks) {
        out.append(text.mid(cursor, mark.at - cursor));
        const int index = numbers.indexOf(mark.number);
        out.append(index >= 0 ? args.at(index) : text.mid(mark.at, mark.length));
        cursor = mark.at + mark.length;
    }
    out.append(text.mid(cursor));
    return out;
}

QString shown(const Message &message) {
    if (message.source.isEmpty())
        return message.raw;
    return fill(QCoreApplication::translate("Kivi", message.source.constData()), message.args);
}

} // namespace kivi::core

QString Message::english() const {
    if (source.isEmpty())
        return raw;
    return kivi::core::fill(QString::fromUtf8(source), args);
}
