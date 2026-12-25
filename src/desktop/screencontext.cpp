#include "desktop/screencontext.h"

#include <QAtomicInt>
#include <QCoreApplication>
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusVariant>
#include <QElapsedTimer>
#include <QHash>
#include <QJsonArray>
#include <QJsonValue>
#include <QSet>
#include <QUrl>
#include <QVariant>

#include <utility>

namespace Kivi {

namespace {

constexpr int kMaxNodes = 1500;
constexpr int kMaxDepth = 50;
constexpr int kMaxVisited = 4000;
constexpr int kMaxNodeValueChars = 10000;
constexpr int kMaxFocusedValueChars = 2000;
constexpr int kMaxCursorChars = 1500;

const QString kAccessibleInterface = QStringLiteral("org.a11y.atspi.Accessible");
const QString kTextInterface = QStringLiteral("org.a11y.atspi.Text");
const QString kValueInterface = QStringLiteral("org.a11y.atspi.Value");
const QString kRegistryService = QStringLiteral("org.a11y.atspi.Registry");
const QString kDesktopPath = QStringLiteral("/org/a11y/atspi/accessible/root");

struct AccessibleRef {
    QString service;
    QString path;
};

QString normalizedName(const QString &value) {
    QString out;
    out.reserve(value.size());
    for (const QChar ch : value.toLower()) {
        if (ch.isLetterOrNumber())
            out.append(ch);
    }
    return out;
}

QString trimmedText(const QString &value) {
    return value.trimmed();
}

QString capText(const QString &value, int maxChars) {
    if (value.isEmpty())
        return QString();
    return value.size() > maxChars ? value.left(maxChars) : value;
}

bool isSecureRole(const QString &role) {
    const QString lower = role.toLower();
    return lower.contains(QStringLiteral("password")) || lower.contains(QStringLiteral("passwd"));
}

bool isSkipRole(const QString &role) {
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

bool roleHasTextValue(const QString &role) {
    const QString lower = role.toLower();
    return lower == QLatin1String("entry") || lower == QLatin1String("text")
           || lower == QLatin1String("search box") || lower == QLatin1String("document text")
           || lower == QLatin1String("document web") || lower == QLatin1String("document frame")
           || lower == QLatin1String("combo box") || lower == QLatin1String("spin button");
}

bool roleCanBeSelected(const QString &role) {
    const QString lower = role.toLower();
    return lower == QLatin1String("list item") || lower == QLatin1String("tree item")
           || lower == QLatin1String("table cell") || lower == QLatin1String("page tab")
           || lower == QLatin1String("radio button") || lower == QLatin1String("link");
}

bool stateBit(const QList<uint> &states, int bit) {
    const int word = bit / 32;
    const int offset = bit % 32;
    return word >= 0 && word < states.size() && ((states.at(word) >> offset) & 1u) != 0;
}

QString axRoleFor(const QString &role, const QList<uint> &states) {
    const QString lower = role.trimmed().toLower();
    if (lower == QLatin1String("text"))
        return stateBit(states, 17) ? QStringLiteral("AXTextArea") : QStringLiteral("AXTextField");
    return atspiRoleToAx(lower);
}

QString accessibilityBusAddress(int timeoutMs = Kivi::kTimings.desktop.accessibilityAddress) {
    const QString envAddress = qEnvironmentVariable("AT_SPI_BUS_ADDRESS");
    if (!envAddress.isEmpty())
        return envAddress;
    const QDBusMessage message = QDBusMessage::createMethodCall(
        QStringLiteral("org.a11y.Bus"), QStringLiteral("/org/a11y/bus"), QStringLiteral("org.a11y.Bus"),
        QStringLiteral("GetAddress"));
    const QDBusMessage reply =
        QDBusConnection::sessionBus().call(message, QDBus::Block, qBound(Kivi::kTimings.desktop.accessibilityCallMin, timeoutMs, Kivi::kTimings.desktop.accessibilityAddress));
    if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().isEmpty())
        return QString();
    return reply.arguments().constFirst().toString();
}

QVariant callReply(const QDBusConnection &bus, const QString &service, const QString &path,
                   const QString &interface, const QString &method, const QVariantList &arguments, int timeoutMs) {
    if (timeoutMs <= 0)
        return QVariant();
    QDBusMessage message = QDBusMessage::createMethodCall(service, path, interface, method);
    message.setArguments(arguments);
    const QDBusMessage reply = bus.call(message, QDBus::Block, qBound(Kivi::kTimings.desktop.accessibilityCallMin, timeoutMs, Kivi::kTimings.desktop.accessibilityCall));
    if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().isEmpty())
        return QVariant();
    QVariant value = reply.arguments().constFirst();
    if (value.userType() == qMetaTypeId<QDBusVariant>())
        value = value.value<QDBusVariant>().variant();
    return value;
}

QString accessibleProperty(const QDBusConnection &bus, const QString &service, const QString &path,
                           const QString &name, int timeoutMs) {
    const QVariant value = callReply(bus, service, path, QStringLiteral("org.freedesktop.DBus.Properties"),
                                     QStringLiteral("Get"), {kAccessibleInterface, name}, timeoutMs);
    return value.toString();
}

QList<AccessibleRef> parseChildren(const QVariant &value, const QString &fallbackService) {
    QList<AccessibleRef> refs;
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
        if (!path.path().isEmpty())
            refs.append(AccessibleRef{service.isEmpty() ? fallbackService : service, path.path()});
    }
    argument.endArray();
    return refs;
}

QList<uint> parseStates(const QVariant &value) {
    QList<uint> states;
    if (value.userType() == QMetaType::QVariantList) {
        const QVariantList list = value.toList();
        for (const QVariant &item : list)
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

bool parseExtents(const QVariant &value, ScreenFrame *frame) {
    if (!frame || !value.canConvert<QDBusArgument>())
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
    if (width <= 0 || height <= 0)
        return false;
    frame->x = x;
    frame->y = y;
    frame->width = width;
    frame->height = height;
    return true;
}

bool parseSelection(const QVariant &value, int *start, int *end) {
    if (!start || !end)
        return false;
    if (value.userType() == QMetaType::QVariantList) {
        const QVariantList list = value.toList();
        if (list.size() < 2)
            return false;
        *start = list.at(0).toInt();
        *end = list.at(1).toInt();
        return true;
    }
    if (!value.canConvert<QDBusArgument>())
        return false;
    const QDBusArgument argument = value.value<QDBusArgument>();
    if (argument.currentType() != QDBusArgument::StructureType)
        return false;
    argument.beginStructure();
    argument >> *start >> *end;
    argument.endStructure();
    return true;
}

QList<AccessibleRef> getChildren(const QDBusConnection &bus, const QString &service, const QString &path,
                                 int timeoutMs) {
    const QVariant value = callReply(bus, service, path, kAccessibleInterface, QStringLiteral("GetChildren"), {},
                                     timeoutMs);
    return parseChildren(value, service);
}

int remainingMs(const QElapsedTimer &clock, int budgetMs) {
    return qMax(0, budgetMs - static_cast<int>(clock.elapsed()));
}

struct Walk {
    const QDBusConnection &bus;
    const ScreenTarget &target;
    QString bundleId;
    QString appName;
    ScreenContext &context;
    QElapsedTimer clock;
    int budgetMs = Kivi::kTimings.desktop.screenContext;
    QSet<QString> visited;
    int visitedCount = 0;

    int timeout() const { return qMax(0, remainingMs(clock, budgetMs)); }
    bool stopped() const { return remainingMs(clock, budgetMs) <= 0; }
};

int readTextCount(Walk &walk, const QString &service, const QString &path) {
    const QVariant value = callReply(walk.bus, service, path, kTextInterface, QStringLiteral("GetCharacterCount"),
                                     {}, walk.timeout());
    bool ok = false;
    const int count = value.toInt(&ok);
    return ok ? count : -1;
}

QString readTextRange(Walk &walk, const QString &service, const QString &path, int start, int end) {
    if (end <= start)
        return QString();
    const QVariant value = callReply(walk.bus, service, path, kTextInterface, QStringLiteral("GetText"),
                                     {start, end}, walk.timeout());
    return value.toString();
}

void captureCursorContext(Walk &walk, const QString &service, const QString &path, int count) {
    if (count <= 0 || walk.context.hasCursorContext)
        return;
    int start = -1;
    int end = -1;
    bool haveSelection = false;
    const QVariant selectionCountValue = callReply(walk.bus, service, path, kTextInterface,
                                                   QStringLiteral("GetNSelections"), {}, walk.timeout());
    bool ok = false;
    const int selectionCount = selectionCountValue.toInt(&ok);
    if (ok && selectionCount > 0) {
        const QVariant selection = callReply(walk.bus, service, path, kTextInterface,
                                             QStringLiteral("GetSelection"), {0}, walk.timeout());
        haveSelection = parseSelection(selection, &start, &end);
    }
    if (!haveSelection) {
        const QVariant caret = callReply(walk.bus, service, path, kTextInterface,
                                         QStringLiteral("GetCaretOffset"), {}, walk.timeout());
        bool caretOk = false;
        const int offset = caret.toInt(&caretOk);
        if (!caretOk)
            return;
        start = offset;
        end = offset;
    }
    start = qBound(0, start, count);
    end = qBound(0, end, count);
    if (end < start)
        std::swap(start, end);
    if (haveSelection && end > start)
        walk.context.selectedText = capText(readTextRange(walk, service, path, start, end), 40000);

    QString before = readTextRange(walk, service, path, qMax(0, start - kMaxCursorChars), start);
    if (before.size() > kMaxCursorChars)
        before = before.right(kMaxCursorChars);
    QString after = readTextRange(walk, service, path, end, qMin(count, end + kMaxCursorChars));
    after = capText(after, kMaxCursorChars);
    if (!before.isEmpty() || !after.isEmpty()) {
        walk.context.cursorContext.textBefore = before;
        walk.context.cursorContext.textAfter = after;
        walk.context.hasCursorContext = true;
    }
}

QString readValueProperty(Walk &walk, const QString &service, const QString &path) {
    const QVariant value = callReply(walk.bus, service, path, QStringLiteral("org.freedesktop.DBus.Properties"),
                                     QStringLiteral("Get"), {kValueInterface, QStringLiteral("CurrentValue")},
                                     walk.timeout());
    if (!value.isValid())
        return QString();
    bool ok = false;
    const double number = value.toDouble(&ok);
    if (!ok)
        return QString();
    return QString::number(number, 'g', 15);
}

void captureFocusedField(Walk &walk, const QString &service, const QString &path, const QString &role,
                         const QList<uint> &states, const QString &title, const QString &description,
                         const QString &identifier, const QString &textValue, int textCount) {
    if (walk.context.hasFocusedField)
        return;
    FocusedField field;
    field.appPid = walk.target.pid;
    field.appBundleId = walk.bundleId;
    field.appLocalizedName = walk.appName;
    field.role = axRoleFor(role, states);
    field.title = title;
    field.description = description;
    field.identifier = identifier;
    field.value = capText(textValue, kMaxFocusedValueChars);
    if (field.value.isEmpty() && !isSecureRole(role))
        field.value = capText(readValueProperty(walk, service, path), kMaxFocusedValueChars);
    walk.context.focusedField = field;
    walk.context.hasFocusedField = true;
    if (textCount > 0)
        captureCursorContext(walk, service, path, textCount);
}

void walkAccessibleTree(Walk &walk, const AccessibleRef &root, bool addNodes) {
    QList<QPair<AccessibleRef, int>> queue;
    queue.append({root, 0});
    int head = 0;

    while (head < queue.size() && !walk.stopped()) {
        const auto current = queue.at(head++);
        const AccessibleRef ref = current.first;
        const int depth = current.second;
        const QString visitKey = ref.service + QLatin1Char('|') + ref.path;
        if (walk.visited.contains(visitKey))
            continue;
        walk.visited.insert(visitKey);
        if (++walk.visitedCount > kMaxVisited)
            return;

        const QString role = callReply(walk.bus, ref.service, ref.path, kAccessibleInterface,
                                       QStringLiteral("GetRoleName"), {}, walk.timeout())
                                 .toString()
                                 .trimmed()
                                 .toLower();
        if (role.isEmpty())
            continue;
        if (isSecureRole(role)) {
            const QVariant secureStates = callReply(walk.bus, ref.service, ref.path, kAccessibleInterface,
                                                    QStringLiteral("GetState"), {}, walk.timeout());
            if (stateBit(parseStates(secureStates), 12))
                walk.context.sensitiveFocus = true;
            continue;
        }
        if (isSkipRole(role))
            continue;

        const QVariant statesValue = callReply(walk.bus, ref.service, ref.path, kAccessibleInterface,
                                               QStringLiteral("GetState"), {}, walk.timeout());
        const QList<uint> states = parseStates(statesValue);
        const bool focused = stateBit(states, 12);
        const bool selectable = stateBit(states, 22);
        const bool selected = stateBit(states, 23);
        const bool visible = states.isEmpty() || stateBit(states, 25) || stateBit(states, 30);

        const QString title = trimmedText(accessibleProperty(walk.bus, ref.service, ref.path,
                                                             QStringLiteral("Name"), walk.timeout()));
        const QString description = trimmedText(accessibleProperty(walk.bus, ref.service, ref.path,
                                                                   QStringLiteral("Description"), walk.timeout()));
        const QString identifier = trimmedText(accessibleProperty(walk.bus, ref.service, ref.path,
                                                                  QStringLiteral("AccessibleId"), walk.timeout()));

        const bool wantsText = roleHasTextValue(role) || focused;
        int textCount = -1;
        QString textValue;
        if (wantsText) {
            textCount = readTextCount(walk, ref.service, ref.path);
            if (textCount > 0) {
                const int wanted = addNodes ? kMaxNodeValueChars : kMaxFocusedValueChars;
                textValue = readTextRange(walk, ref.service, ref.path, 0, qMin(textCount, wanted));
            }
        }

        if (focused)
            captureFocusedField(walk, ref.service, ref.path, role, states, title, description, identifier,
                                textValue, textCount);

        if (addNodes && visible && walk.context.screenNodes.size() < kMaxNodes) {
            ScreenNode node;
            node.bundleId = walk.bundleId;
            node.appName = walk.appName;
            node.role = axRoleFor(role, states);
            if (depth == 0 && node.role == QLatin1String("AXGroup"))
                node.role = QStringLiteral("AXWindow");
            node.title = title;
            node.value = capText(textValue, kMaxNodeValueChars);
            node.description = description;
            node.identifier = identifier;
            node.depth = depth;
            node.usedVisibleChildren = false;
            const QVariant extents = callReply(walk.bus, ref.service, ref.path,
                                               QStringLiteral("org.a11y.atspi.Component"),
                                               QStringLiteral("GetExtents"), {0}, walk.timeout());
            node.hasFrame = parseExtents(extents, &node.frame);
            node.hasIsFocused = true;
            node.isFocused = focused;
            node.hasIsSelected = selectable || roleCanBeSelected(role);
            node.isSelected = node.hasIsSelected && selected;
            if (!node.title.isEmpty() || !node.value.isEmpty() || !node.description.isEmpty()
                || !node.identifier.isEmpty()) {
                walk.context.screenNodes.append(node);
            }
        }

        if (depth >= kMaxDepth || walk.context.screenNodes.size() >= kMaxNodes)
            continue;
        const QVariant childCountValue = callReply(walk.bus, ref.service, ref.path,
                                                   QStringLiteral("org.freedesktop.DBus.Properties"),
                                                   QStringLiteral("Get"),
                                                   {kAccessibleInterface, QStringLiteral("ChildCount")},
                                                   walk.timeout());
        bool childCountOk = false;
        const int childCount = childCountValue.toInt(&childCountOk);
        if (!childCountOk || childCount <= 0)
            continue;
        const QList<AccessibleRef> children = getChildren(walk.bus, ref.service, ref.path, walk.timeout());
        for (const AccessibleRef &child : children)
            queue.append({child, depth + 1});
    }
}

QList<AccessibleRef> selectAppRoots(Walk &walk, const QList<AccessibleRef> &apps) {
    QList<AccessibleRef> candidates;
    const QString wantedClass = normalizedName(walk.target.appClass);
    const QString wantedName = normalizedName(walk.target.appName);
    for (const AccessibleRef &app : apps) {
        if (walk.stopped())
            break;
        const QString appName = normalizedName(accessibleProperty(walk.bus, app.service, app.path,
                                                                QStringLiteral("Name"), walk.timeout()));
        if (appName.isEmpty())
            continue;
        bool match = (!wantedClass.isEmpty() && appName == wantedClass)
                     || (!wantedName.isEmpty() && appName == wantedName);
        if (!match) {
            const QString wanted = wantedClass.isEmpty() ? wantedName : wantedClass;
            if (wanted.size() >= 3 && appName.size() >= 3
                && (wanted.startsWith(appName) || appName.startsWith(wanted)))
                match = true;
        }
        if (match)
            candidates.append(app);
    }
    return candidates;
}

AccessibleRef selectWindow(Walk &walk, const AccessibleRef &app) {
    const QList<AccessibleRef> windows = getChildren(walk.bus, app.service, app.path, walk.timeout());
    if (windows.isEmpty())
        return app;
    const QString wantedTitle = normalizedName(walk.target.windowTitle);
    if (!wantedTitle.isEmpty()) {
        for (const AccessibleRef &window : windows) {
            const QString title = normalizedName(accessibleProperty(walk.bus, window.service, window.path,
                                                                    QStringLiteral("Name"), walk.timeout()));
            if (!title.isEmpty() && (title == wantedTitle || title.contains(wantedTitle)
                                     || wantedTitle.contains(title)))
                return window;
        }
    }
    return windows.first();
}

} // namespace

QString captureSelectedText(const ScreenTarget &target, int budgetMs, bool *sensitive) {
    const ScreenContext context = captureScreenContext(target, budgetMs);
    if (sensitive)
        *sensitive = context.sensitiveFocus;
    return context.selectedText;
}

SensitiveFocus probeSensitiveFocus(const ScreenTarget &target, int budgetMs) {
    const QString appClass = target.appClass.trimmed();
    const QString appName = target.appName.trimmed();
    if (budgetMs <= 0 || (appClass.isEmpty() && appName.isEmpty()))
        return SensitiveFocus::Unknown;

    QElapsedTimer clock;
    clock.start();
    const QString address = accessibilityBusAddress(qMin(remainingMs(clock, budgetMs), Kivi::kTimings.desktop.accessibilityAddressDuringProbe));
    if (address.isEmpty())
        return SensitiveFocus::Unknown;

    static QAtomicInt serial;
    const QString connectionName = QStringLiteral("kivi-atspi-probe-%1-%2")
                                       .arg(QCoreApplication::applicationPid())
                                       .arg(serial.fetchAndAddRelaxed(1));
    QDBusConnection bus = QDBusConnection::connectToBus(address, connectionName);
    if (!bus.isConnected())
        return SensitiveFocus::Unknown;
    struct Disconnect {
        QString name;
        ~Disconnect() { QDBusConnection::disconnectFromBus(name); }
    } disconnect{connectionName};

    ScreenContext context;
    Walk walk{bus, target, appClass.isEmpty() ? appName : appClass,
              appName.isEmpty() ? appClass : appName, context, clock, budgetMs, {}, 0};
    const QList<AccessibleRef> desktop =
        getChildren(bus, kRegistryService, kDesktopPath, qMin(remainingMs(clock, budgetMs), 300));
    if (desktop.isEmpty())
        return SensitiveFocus::Unknown;
    const QList<AccessibleRef> apps = selectAppRoots(walk, desktop);
    if (apps.isEmpty())
        return SensitiveFocus::Unknown;

    constexpr int kMaxProbeVisited = 600;
    for (const AccessibleRef &app : apps) {
        if (walk.stopped())
            return SensitiveFocus::Unknown;
        const AccessibleRef window = selectWindow(walk, app);
        QList<AccessibleRef> queue;
        queue.append(window);
        if (window.path != app.path)
            queue.append(app);
        QSet<QString> visited;
        int head = 0;
        int visitedCount = 0;
        while (head < queue.size() && visitedCount < kMaxProbeVisited) {
            if (walk.stopped())
                return SensitiveFocus::Unknown;
            const AccessibleRef ref = queue.at(head++);
            const QString key = ref.service + QLatin1Char('|') + ref.path;
            if (visited.contains(key))
                continue;
            visited.insert(key);
            ++visitedCount;
            const QString role = callReply(bus, ref.service, ref.path, kAccessibleInterface,
                                           QStringLiteral("GetRoleName"), {}, walk.timeout())
                                     .toString()
                                     .trimmed()
                                     .toLower();
            if (role.isEmpty())
                continue;
            const QVariant statesValue = callReply(bus, ref.service, ref.path, kAccessibleInterface,
                                                   QStringLiteral("GetState"), {}, walk.timeout());
            const QList<uint> states = parseStates(statesValue);
            if (stateBit(states, 12))
                return isSecureRole(role) ? SensitiveFocus::Sensitive : SensitiveFocus::Clear;
            if (isSecureRole(role))
                continue;
            const QList<AccessibleRef> children = getChildren(bus, ref.service, ref.path, walk.timeout());
            for (const AccessibleRef &child : children)
                queue.append(child);
        }
    }
    return SensitiveFocus::Unknown;
}

QString atspiRoleToAx(const QString &role) {
    static const QHash<QString, QString> map{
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
    };
    const QString key = role.trimmed().toLower();
    const auto it = map.constFind(key);
    if (it != map.constEnd())
        return it.value();
    return key.isEmpty() ? QStringLiteral("AXUnknown") : role.trimmed();
}

ScreenContext captureScreenContext(const ScreenTarget &target, int budgetMs) {
    ScreenContext context;
    const QString appClass = target.appClass.trimmed();
    const QString appName = target.appName.trimmed();
    if (appClass.isEmpty() && appName.isEmpty())
        return context;
    const QString address = accessibilityBusAddress();
    if (address.isEmpty())
        return context;

    static QAtomicInt serial;
    const QString connectionName = QStringLiteral("kivi-atspi-%1-%2")
                                       .arg(QCoreApplication::applicationPid())
                                       .arg(serial.fetchAndAddRelaxed(1));
    QDBusConnection bus = QDBusConnection::connectToBus(address, connectionName);
    if (!bus.isConnected())
        return context;
    struct Disconnect {
        QString name;
        ~Disconnect() { QDBusConnection::disconnectFromBus(name); }
    } disconnect{connectionName};

    QElapsedTimer clock;
    clock.start();
    const QList<AccessibleRef> desktop = getChildren(bus, kRegistryService, kDesktopPath,
                                                     qMin(budgetMs, Kivi::kTimings.desktop.accessibilityAddress));
    if (desktop.isEmpty())
        return context;

    Walk walk{bus, target, appClass.isEmpty() ? appName : appClass,
              appName.isEmpty() ? appClass : appName, context, clock, budgetMs, {}, 0};
    const QList<AccessibleRef> apps = selectAppRoots(walk, desktop);
    for (const AccessibleRef &app : apps) {
        if (walk.stopped())
            break;
        const AccessibleRef window = selectWindow(walk, app);
        walkAccessibleTree(walk, window, true);
        if (!walk.context.hasFocusedField && !walk.stopped())
            walkAccessibleTree(walk, app, false);
        if (walk.context.hasFocusedField || walk.stopped())
            break;
    }
    return context;
}

QJsonObject screenContextJson(const ScreenContext &context) {
    QJsonObject out;
    if (context.hasFocusedField) {
        const FocusedField &field = context.focusedField;
        QJsonObject object{{QStringLiteral("app_pid"), field.appPid}};
        if (!field.appBundleId.isEmpty())
            object.insert(QStringLiteral("app_bundle_id"), field.appBundleId);
        if (!field.appLocalizedName.isEmpty())
            object.insert(QStringLiteral("app_localized_name"), field.appLocalizedName);
        if (!field.role.isEmpty())
            object.insert(QStringLiteral("role"), field.role);
        if (!field.subrole.isEmpty())
            object.insert(QStringLiteral("subrole"), field.subrole);
        if (!field.title.isEmpty())
            object.insert(QStringLiteral("title"), field.title);
        if (!field.value.isEmpty())
            object.insert(QStringLiteral("value"), field.value);
        if (!field.description.isEmpty())
            object.insert(QStringLiteral("description"), field.description);
        if (!field.identifier.isEmpty())
            object.insert(QStringLiteral("identifier"), field.identifier);
        out.insert(QStringLiteral("focused_field"), object);
    }
    if (context.hasCursorContext
        && (!context.cursorContext.textBefore.isEmpty() || !context.cursorContext.textAfter.isEmpty())) {
        QJsonObject object;
        if (!context.cursorContext.textBefore.isEmpty())
            object.insert(QStringLiteral("text_before"), context.cursorContext.textBefore);
        if (!context.cursorContext.textAfter.isEmpty())
            object.insert(QStringLiteral("text_after"), context.cursorContext.textAfter);
        out.insert(QStringLiteral("cursor_context"), object);
    }
    if (!context.screenNodes.isEmpty()) {
        QJsonArray nodes;
        for (const ScreenNode &node : context.screenNodes) {
            QJsonObject object{
                {QStringLiteral("bundle_id"), node.bundleId},
                {QStringLiteral("role"), node.role},
                {QStringLiteral("depth"), node.depth},
                {QStringLiteral("used_visible_children"), node.usedVisibleChildren},
            };
            if (!node.appName.isEmpty())
                object.insert(QStringLiteral("app_name"), node.appName);
            if (!node.subrole.isEmpty())
                object.insert(QStringLiteral("subrole"), node.subrole);
            if (!node.title.isEmpty())
                object.insert(QStringLiteral("title"), node.title);
            if (!node.value.isEmpty())
                object.insert(QStringLiteral("value"), node.value);
            if (!node.description.isEmpty())
                object.insert(QStringLiteral("description"), node.description);
            if (!node.identifier.isEmpty())
                object.insert(QStringLiteral("identifier"), node.identifier);
            if (node.hasFrame) {
                object.insert(QStringLiteral("frame"), QJsonObject{
                    {QStringLiteral("x"), node.frame.x},
                    {QStringLiteral("y"), node.frame.y},
                    {QStringLiteral("width"), node.frame.width},
                    {QStringLiteral("height"), node.frame.height},
                });
            }
            if (node.hasIsFocused)
                object.insert(QStringLiteral("is_focused"), node.isFocused);
            if (node.hasIsSelected)
                object.insert(QStringLiteral("is_selected"), node.isSelected);
            nodes.append(object);
        }
        out.insert(QStringLiteral("screen_nodes"), nodes);
    }
    return out;
}

} // namespace Kivi
