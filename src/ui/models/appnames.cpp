#include "ui/models/appnames.h"

#include <QRegularExpression>

using namespace Qt::StringLiterals;

namespace kivi::ui {
namespace {

bool blank(const QString &text) {
    return text.trimmed().isEmpty();
}

QString readableId(QString id) {
    id = id.trimmed();
    if (id.isEmpty())
        return u"kivi"_s;
    id.replace(u'\\', u'/');
    const qsizetype slash = id.lastIndexOf(u'/');
    if (slash >= 0)
        id = id.mid(slash + 1);
    if (id.endsWith(u".desktop"_s, Qt::CaseInsensitive))
        id.chop(8);
    if (id.endsWith(u".exe"_s, Qt::CaseInsensitive)) {
        id.chop(4);
    } else if (id.contains(u'.')) {
        const QStringList parts = id.split(u'.', Qt::SkipEmptyParts);
        if (!parts.isEmpty()) {
            const QString last = parts.constLast();
            const bool qualifier = last.compare(u"app"_s, Qt::CaseInsensitive) == 0
                                   || last.compare(u"id"_s, Qt::CaseInsensitive) == 0;
            id = parts.size() > 1 && qualifier ? parts.at(parts.size() - 2) : last;
        }
    }
    static const QRegularExpression wordBreak(u"([a-z])([A-Z])|([A-Za-z])([0-9])|([0-9])([A-Za-z])"_s);
    id.replace(wordBreak, u"\\1\\3\\5 \\2\\4\\6"_s);
    id.replace(u'-', u' ');
    id.replace(u'_', u' ');
    id = id.trimmed();
    return id.isEmpty() ? u"kivi"_s : id;
}

} // namespace

QString appName(const AppName &app) {
    if (!blank(app.saved))
        return app.saved.trimmed();
    if (!blank(app.installed))
        return app.installed.trimmed();
    return readableId(app.id);
}

} // namespace kivi::ui
