#include "desktop/a11y/decode.h"

#include <QDBusArgument>
#include <QDBusObjectPath>
#include <QDBusVariant>
#include <QHash>
#include <QSet>

namespace kivi::desktop {
namespace {

QVariant unwrap(QVariant value) {
    if (value.userType() == qMetaTypeId<QDBusVariant>())
        value = value.value<QDBusVariant>().variant();
    return value;
}

} // namespace

QString normalized(const QString &value) {
    QString out;
    out.reserve(value.size());
    for (const QChar ch : value.toLower()) {
        if (ch.isLetterOrNumber())
            out.append(ch);
    }
    return out;
}

QString trimmed(const QString &value) { return value.trimmed(); }

QString cap(const QString &value, int maxChars) {
    if (value.size() <= maxChars)
        return value;
    QString out = value.left(maxChars);
    if (!out.isEmpty() && out.back().isHighSurrogate())
        out.chop(1);
    return out;
}

bool secureRole(const QString &role) {
    const QString lower = role.toLower();
    return lower.contains(QStringLiteral("password")) || lower.contains(QStringLiteral("passwd"));
}

bool skipRole(const QString &role) {
    static const QSet<QString> skip{
        QStringLiteral("menu bar"), QStringLiteral("menu"), QStringLiteral("menu item"),
        QStringLiteral("popup menu"), QStringLiteral("check menu item"), QStringLiteral("radio menu item"),
        QStringLiteral("scroll bar"), QStringLiteral("splitter"), QStringLiteral("progress bar"),
        QStringLiteral("spinner"), QStringLiteral("tooltip"), QStringLiteral("tool tip"),
        QStringLiteral("slider"), QStringLiteral("separator"), QStringLiteral("title bar"),
        QStringLiteral("check box"),
    };
    return skip.contains(role.toLower());
}

bool textRole(const QString &role) {
    const QString lower = role.toLower();
    return lower == QLatin1String("entry") || lower == QLatin1String("text") || lower == QLatin1String("search box")
           || lower == QLatin1String("document text") || lower == QLatin1String("document web")
           || lower == QLatin1String("document frame") || lower == QLatin1String("combo box")
           || lower == QLatin1String("spin button");
}

bool selectableRole(const QString &role) {
    const QString lower = role.toLower();
    return lower == QLatin1String("list item") || lower == QLatin1String("tree item")
           || lower == QLatin1String("table cell") || lower == QLatin1String("page tab")
           || lower == QLatin1String("radio button") || lower == QLatin1String("link");
}

bool terminalRole(const QString &role) {
    return role.trimmed().compare(QStringLiteral("terminal"), Qt::CaseInsensitive) == 0;
}

bool stateBit(const QList<uint> &states, int bit) {
    const int word = bit / 32;
    return word >= 0 && word < states.size() && ((states.at(word) >> (bit % 32)) & 1u) != 0;
}

namespace {

const QHash<QString, QString> kAxRoles{
    {QStringLiteral("push button"), QStringLiteral("AXButton")},
    {QStringLiteral("button"), QStringLiteral("AXButton")},
    {QStringLiteral("toggle button"), QStringLiteral("AXButton")},
    {QStringLiteral("check box"), QStringLiteral("AXCheckBox")},
    {QStringLiteral("radio button"), QStringLiteral("AXRadioButton")},
    {QStringLiteral("combo box"), QStringLiteral("AXComboBox")},
    {QStringLiteral("entry"), QStringLiteral("AXTextField")},
    {QStringLiteral("search box"), QStringLiteral("AXTextField")},
    {QStringLiteral("text"), QStringLiteral("AXTextArea")},
    {QStringLiteral("label"), QStringLiteral("AXStaticText")},
    {QStringLiteral("heading"), QStringLiteral("AXStaticText")},
    {QStringLiteral("paragraph"), QStringLiteral("AXStaticText")},
    {QStringLiteral("link"), QStringLiteral("AXLink")},
    {QStringLiteral("image"), QStringLiteral("AXImage")},
    {QStringLiteral("list"), QStringLiteral("AXList")},
    {QStringLiteral("list item"), QStringLiteral("AXRow")},
    {QStringLiteral("table"), QStringLiteral("AXTable")},
    {QStringLiteral("table cell"), QStringLiteral("AXCell")},
    {QStringLiteral("table column header"), QStringLiteral("AXCell")},
    {QStringLiteral("table row header"), QStringLiteral("AXCell")},
    {QStringLiteral("tree"), QStringLiteral("AXOutline")},
    {QStringLiteral("tree item"), QStringLiteral("AXRow")},
    {QStringLiteral("tool bar"), QStringLiteral("AXToolbar")},
    {QStringLiteral("frame"), QStringLiteral("AXWindow")},
    {QStringLiteral("window"), QStringLiteral("AXWindow")},
    {QStringLiteral("dialog"), QStringLiteral("AXWindow")},
    {QStringLiteral("panel"), QStringLiteral("AXGroup")},
    {QStringLiteral("filler"), QStringLiteral("AXGroup")},
    {QStringLiteral("grouping"), QStringLiteral("AXGroup")},
    {QStringLiteral("scroll pane"), QStringLiteral("AXGroup")},
    {QStringLiteral("viewport"), QStringLiteral("AXGroup")},
    {QStringLiteral("section"), QStringLiteral("AXGroup")},
    {QStringLiteral("article"), QStringLiteral("AXGroup")},
    {QStringLiteral("document frame"), QStringLiteral("AXTextArea")},
    {QStringLiteral("document web"), QStringLiteral("AXTextArea")},
    {QStringLiteral("document text"), QStringLiteral("AXTextArea")},
    {QStringLiteral("document spreadsheet"), QStringLiteral("AXTable")},
    {QStringLiteral("page tab"), QStringLiteral("AXRadioButton")},
    {QStringLiteral("page tab list"), QStringLiteral("AXGroup")},
    {QStringLiteral("spin button"), QStringLiteral("AXTextField")},
    {QStringLiteral("status bar"), QStringLiteral("AXGroup")},
    {QStringLiteral("terminal"), QStringLiteral("AXTextArea")},
};

} // namespace

QString axRole(const QString &role, const QList<uint> &states) {
    const QString lower = role.trimmed().toLower();
    if (lower == QLatin1String("text"))
        return stateBit(states, kStateMultiLine) ? QStringLiteral("AXTextArea") : QStringLiteral("AXTextField");
    const auto it = kAxRoles.constFind(lower);
    if (it != kAxRoles.constEnd())
        return it.value();
    return lower.isEmpty() ? QStringLiteral("AXUnknown") : role.trimmed();
}

bool namesMatch(const QString &wanted, const QString &have) {
    if (wanted.isEmpty() || have.isEmpty())
        return false;
    if (wanted == have)
        return true;
    return wanted.size() >= 3 && have.size() >= 3 && (wanted.startsWith(have) || have.startsWith(wanted));
}

bool titleMatches(const QString &wanted, const QString &have) {
    if (wanted.isEmpty() || have.isEmpty())
        return false;
    return have == wanted || have.contains(wanted) || wanted.contains(have);
}

int utf16At(const QString &text, int codePoint) {
    int index = 0;
    int seen = 0;
    while (index < text.size() && seen < codePoint) {
        if (text.at(index).isHighSurrogate() && index + 1 < text.size() && text.at(index + 1).isLowSurrogate())
            index += 2;
        else
            ++index;
        ++seen;
    }
    if (seen < codePoint)
        index += codePoint - seen;
    return index;
}

int codePointAt(const QString &text, int utf16) {
    int index = 0;
    int seen = 0;
    const int end = qBound(0, utf16, int(text.size()));
    while (index < end) {
        if (text.at(index).isHighSurrogate() && index + 1 < text.size() && text.at(index + 1).isLowSurrogate()) {
            if (index + 1 >= end)
                break;
            index += 2;
        } else {
            ++index;
        }
        ++seen;
    }
    if (index < utf16)
        seen += utf16 - index;
    return seen;
}

QVariant first(const CallReply &reply) {
    if (!reply.ok || reply.args.isEmpty())
        return {};
    return unwrap(reply.args.constFirst());
}

std::optional<int> integer(const CallReply &reply) {
    if (!reply.ok || reply.args.isEmpty())
        return std::nullopt;
    bool ok = false;
    const int value = reply.args.constFirst().toInt(&ok);
    return ok ? std::optional<int>(value) : std::nullopt;
}

QList<Ref> childrenOf(const QVariant &value, const QString &fallback) {
    QList<Ref> refs;
    const auto add = [&](const QString &service, const QString &path) {
        if (!path.isEmpty() && path != kNullPath)
            refs.append(Ref{service.isEmpty() ? fallback : service, path});
    };
    if (value.userType() == QMetaType::QVariantList) {
        for (const QVariant &item : value.toList()) {
            if (!item.canConvert<QDBusArgument>())
                continue;
            const QDBusArgument argument = item.value<QDBusArgument>();
            argument.beginStructure();
            QString service;
            QDBusObjectPath path;
            argument >> service >> path;
            argument.endStructure();
            add(service, path.path());
        }
        return refs;
    }
    if (!value.canConvert<QDBusArgument>())
        return refs;
    const QDBusArgument argument = value.value<QDBusArgument>();
    if (argument.currentType() != QDBusArgument::ArrayType)
        return refs;
    argument.beginArray();
    while (!argument.atEnd()) {
        argument.beginStructure();
        QString service;
        QDBusObjectPath path;
        argument >> service >> path;
        argument.endStructure();
        add(service, path.path());
    }
    argument.endArray();
    return refs;
}

QList<uint> statesOf(const QVariant &value) {
    QList<uint> states;
    if (value.userType() == QMetaType::QVariantList) {
        for (const QVariant &item : value.toList())
            states.append(item.toUInt());
        return states;
    }
    if (!value.canConvert<QDBusArgument>())
        return states;
    const QDBusArgument argument = value.value<QDBusArgument>();
    if (argument.currentType() != QDBusArgument::ArrayType)
        return states;
    argument.beginArray();
    while (!argument.atEnd()) {
        uint item = 0;
        argument >> item;
        states.append(item);
    }
    argument.endArray();
    return states;
}

bool extentsOf(const QVariant &value, Kivi::ScreenFrame *frame) {
    auto apply = [&](int x, int y, int width, int height) {
        if (width <= 0 || height <= 0)
            return false;
        frame->x = x;
        frame->y = y;
        frame->width = width;
        frame->height = height;
        return true;
    };
    if (value.userType() == QMetaType::QVariantList) {
        const QVariantList list = value.toList();
        if (list.size() < 4)
            return false;
        return apply(list.at(0).toInt(), list.at(1).toInt(), list.at(2).toInt(), list.at(3).toInt());
    }
    if (!value.canConvert<QDBusArgument>())
        return false;
    const QDBusArgument argument = value.value<QDBusArgument>();
    if (argument.currentType() != QDBusArgument::StructureType)
        return false;
    int x = 0;
    int y = 0;
    int width = 0;
    int height = 0;
    argument.beginStructure();
    argument >> x >> y >> width >> height;
    argument.endStructure();
    return apply(x, y, width, height);
}

bool extentsOf(const CallReply &reply, Kivi::ScreenFrame *frame) {
    if (reply.args.size() >= 4 && reply.args.at(0).userType() != qMetaTypeId<QDBusArgument>()) {
        bool xOk = false;
        bool yOk = false;
        bool widthOk = false;
        bool heightOk = false;
        const int x = reply.args.at(0).toInt(&xOk);
        const int y = reply.args.at(1).toInt(&yOk);
        const int width = reply.args.at(2).toInt(&widthOk);
        const int height = reply.args.at(3).toInt(&heightOk);
        if (xOk && yOk && widthOk && heightOk)
            return extentsOf(QVariant::fromValue(QVariantList{x, y, width, height}), frame);
    }
    return extentsOf(first(reply), frame);
}

bool selectionOf(const CallReply &reply, int *start, int *end) {
    if (!reply.ok)
        return false;
    if (reply.args.size() >= 2) {
        bool startOk = false;
        bool endOk = false;
        const int a = reply.args.at(0).toInt(&startOk);
        const int b = reply.args.at(1).toInt(&endOk);
        if (startOk && endOk && reply.args.at(0).userType() != qMetaTypeId<QDBusArgument>()) {
            *start = a;
            *end = b;
            return true;
        }
    }
    if (reply.args.isEmpty() || !reply.args.constFirst().canConvert<QDBusArgument>())
        return false;
    const QDBusArgument argument = reply.args.constFirst().value<QDBusArgument>();
    if (argument.currentType() != QDBusArgument::StructureType)
        return false;
    argument.beginStructure();
    argument >> *start >> *end;
    argument.endStructure();
    return true;
}

} // namespace kivi::desktop
