#include "desktop/a11y/reader.h"

#include "core/timings.h"
#include "desktop/loop.h"
#include "desktop/targets.h"

#include <QAtomicInt>
#include <QCoreApplication>
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusVariant>
#include <QElapsedTimer>
#include <QFile>
#include <QHash>
#include <QLocalSocket>
#include <QPair>
#include <QSet>
#include <QThread>
#include <QUrl>
#include <QVariant>

#include <atomic>
#include <memory>
#include <optional>

#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

namespace kivi::desktop {
namespace {

constexpr int kMaxNodes = 1500;
constexpr int kMaxDepth = 50;
constexpr int kMaxVisited = 4000;
constexpr int kMaxProbeVisited = 600;
constexpr int kMaxNodeValueChars = 10000;
constexpr int kMaxFocusedValueChars = 2000;
constexpr int kMaxCursorChars = 1500;
constexpr int kMaxSelectedChars = 40000;
constexpr int kMaxFieldChars = 40000;
constexpr int kMaxFieldSelectionChars = 20001;
constexpr int kStateFocused = 12;
constexpr int kStateEditable = 7;
constexpr int kStateActive = 1;
constexpr int kStateMultiLine = 17;
constexpr int kStateSelectable = 22;
constexpr int kStateSelected = 23;
constexpr int kStateShowing = 25;
constexpr int kStateVisible = 30;

const QString kAccessible = QStringLiteral("org.a11y.atspi.Accessible");
const QString kText = QStringLiteral("org.a11y.atspi.Text");
const QString kValue = QStringLiteral("org.a11y.atspi.Value");
const QString kComponent = QStringLiteral("org.a11y.atspi.Component");
const QString kProperties = QStringLiteral("org.freedesktop.DBus.Properties");
const QString kRegistry = QStringLiteral("org.a11y.atspi.Registry");
const QString kDesktop = QStringLiteral("/org/a11y/atspi/accessible/root");
const QString kNullPath = QStringLiteral("/org/a11y/atspi/null");

struct Ref {
    QString service;
    QString path;
    bool valid() const { return !path.isEmpty() && path != kNullPath; }
};

struct Reply {
    bool ok = false;
    bool timedOut = false;
    QVariantList args;
};

QString normalized(const QString &value) {
    QString out;
    out.reserve(value.size());
    for (const QChar ch : value.toLower()) {
        if (ch.isLetterOrNumber())
            out.append(ch);
    }
    return out;
}

QString trimmed(const QString &value) {
    return value.trimmed();
}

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
    return lower == QLatin1String("entry") || lower == QLatin1String("text")
           || lower == QLatin1String("search box") || lower == QLatin1String("document text")
           || lower == QLatin1String("document web") || lower == QLatin1String("document frame")
           || lower == QLatin1String("combo box") || lower == QLatin1String("spin button");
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

QString axRole(const QString &role, const QList<uint> &states) {
    const QString lower = role.trimmed().toLower();
    if (lower == QLatin1String("text"))
        return stateBit(states, kStateMultiLine) ? QStringLiteral("AXTextArea") : QStringLiteral("AXTextField");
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
        {QStringLiteral("terminal"), QStringLiteral("AXTextArea")},
    };
    const auto it = map.constFind(lower);
    if (it != map.constEnd())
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

QString unescape(const QString &value) {
    const QByteArray raw = value.toUtf8();
    QByteArray out;
    for (int i = 0; i < raw.size(); ++i) {
        if (raw.at(i) == '%' && i + 2 < raw.size()) {
            out.append(QByteArray::fromHex(raw.mid(i + 1, 2)));
            i += 2;
        } else {
            out.append(raw.at(i));
        }
    }
    return QString::fromUtf8(out);
}

QHash<QString, QString> addressFields(const QString &address) {
    QHash<QString, QString> fields;
    const int colon = address.indexOf(QLatin1Char(':'));
    if (colon < 0)
        return fields;
    fields.insert(QStringLiteral("transport"), address.left(colon));
    for (const QString &part : address.mid(colon + 1).split(QLatin1Char(','))) {
        const int eq = part.indexOf(QLatin1Char('='));
        if (eq > 0)
            fields.insert(part.left(eq), unescape(part.mid(eq + 1)));
    }
    return fields;
}

bool abstractListening(const QByteArray &name, int budgetMs) {
    if (name.isEmpty() || name.size() + 2 > int(sizeof(sockaddr_un{}.sun_path)))
        return true;
    const int fd = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0)
        return false;
    const int flags = ::fcntl(fd, F_GETFL, 0);
    ::fcntl(fd, F_SETFL, flags | O_NONBLOCK);
    sockaddr_un addr{};
    addr.sun_family = AF_UNIX;
    addr.sun_path[0] = '\0';
    memcpy(addr.sun_path + 1, name.constData(), size_t(name.size()));
    const socklen_t length = socklen_t(offsetof(sockaddr_un, sun_path) + 1 + name.size());
    const int rc = ::connect(fd, reinterpret_cast<sockaddr *>(&addr), length);
    bool ok = rc == 0;
    if (rc < 0 && errno == EINPROGRESS) {
        pollfd waiting{fd, POLLOUT, 0};
        if (::poll(&waiting, 1, budgetMs) > 0) {
            int error = 0;
            socklen_t size = sizeof(error);
            ::getsockopt(fd, SOL_SOCKET, SO_ERROR, &error, &size);
            ok = error == 0;
        }
    }
    ::close(fd);
    return ok;
}

bool peerListening(const QString &address, int budgetMs) {
    const QHash<QString, QString> fields = addressFields(address);
    const QString transport = fields.value(QStringLiteral("transport"));
    if (transport == QLatin1String("unix") && fields.contains(QStringLiteral("path"))) {
        const QString path = fields.value(QStringLiteral("path"));
        if (!QFile::exists(path))
            return false;
        QLocalSocket socket;
        socket.connectToServer(path);
        const bool ok = socket.waitForConnected(qMax(1, budgetMs));
        socket.disconnectFromServer();
        return ok;
    }
    if (transport == QLatin1String("unix") && fields.contains(QStringLiteral("abstract")))
        return abstractListening(fields.value(QStringLiteral("abstract")).toUtf8(), budgetMs);
    return true;
}

struct Attempt {
    QString name;
    std::atomic<bool> abandon{false};
    std::atomic<bool> ok{false};
    std::atomic<bool> done{false};
};

struct Link {
    QString name;
    QString address;
    std::optional<QDBusConnection> bus;
    std::shared_ptr<Attempt> attempt;
    QThread *thread = nullptr;

    void reap() {
        if (attempt && attempt->done.load() && attempt->abandon.load())
            QDBusConnection::disconnectFromBus(attempt->name);
        if (thread && thread->wait(0)) {
            delete thread;
            thread = nullptr;
            attempt.reset();
        } else if (attempt && attempt->done.load()) {
            attempt.reset();
        }
    }

    ~Link() {
        if (attempt)
            attempt->abandon.store(true);
        reap();
        if (thread) {
            QObject::connect(thread, &QThread::finished, thread, &QObject::deleteLater);
            thread = nullptr;
        }
        if (!name.isEmpty())
            QDBusConnection::disconnectFromBus(name);
    }
};

int leftMs(const QElapsedTimer &clock, int budgetMs) {
    return int(qMax<qint64>(0, qint64(budgetMs) - clock.elapsed()));
}

int callTimeout(int remaining) {
    if (remaining <= Kivi::kTimings.desktop.accessibilityCallSlack)
        return 0;
    return qMin(remaining - Kivi::kTimings.desktop.accessibilityCallSlack, Kivi::kTimings.desktop.accessibilityCall);
}

class Bus {
public:
    int remaining(int budgetMs) const {
        return m_clock.isValid() ? leftMs(m_clock, budgetMs) : budgetMs;
    }

    bool open(Link &link, const QString &address, int budgetMs) {
        if (address.isEmpty() || budgetMs <= 0)
            return false;
        link.reap();
        if (link.bus && link.address == address && link.bus->isConnected())
            return true;
        if (link.thread && link.thread->isRunning())
            return finish(link, address, budgetMs);
        const int remaining = this->remaining(budgetMs);
        if (remaining <= 0)
            return false;
        if (link.bus && link.address != address) {
            QDBusConnection::disconnectFromBus(link.name);
            link.bus.reset();
            link.name.clear();
            link.address.clear();
        }
        if (!peerListening(address, qMin(remaining, Kivi::kTimings.desktop.accessibilityPeer)))
            return false;
        static QAtomicInt serial;
        auto attempt = std::make_shared<Attempt>();
        attempt->name = QStringLiteral("kivi-atspi-%1-%2")
                            .arg(QCoreApplication::applicationPid())
                            .arg(serial.fetchAndAddRelaxed(1));
        const QString name = attempt->name;
        link.thread = QThread::create([attempt, address] {
            // Hello has no timeout in libdbus. Closing the socket is what unblocks it.
            QDBusConnection bus = QDBusConnection::connectToBus(address, attempt->name);
            const bool connected = bus.isConnected();
            attempt->ok.store(connected);
            if (attempt->abandon.load()) {
                if (connected)
                    QDBusConnection::disconnectFromBus(attempt->name);
                attempt->ok.store(false);
            }
            attempt->done.store(true);
        });
        link.attempt = attempt;
        link.thread->start();
        return finish(link, address, budgetMs) && link.name == name;
    }

    bool finish(Link &link, const QString &address, int budgetMs) {
        const int wait = leftMs(m_clock, budgetMs);
        if (!link.attempt)
            return false;
        const int patience = qMax(0, wait - Kivi::kTimings.desktop.accessibilityCallSlack);
        const bool done = waitUntil([attempt = link.attempt] { return attempt->done.load(); }, patience);
        if (!done || !link.attempt->ok.load()) {
            if (link.attempt)
                link.attempt->abandon.store(true);
            return false;
        }
        link.name = link.attempt->name;
        link.address = address;
        link.bus = QDBusConnection(link.name);
        link.reap();
        return link.bus && link.bus->isConnected();
    }

    void start(const QElapsedTimer &clock) { m_clock = clock; }

    Reply call(const Link &link, const QString &service, const QString &path, const QString &interface,
               const QString &method, const QVariantList &arguments, int remaining) {
        Reply reply;
        const int timeout = callTimeout(remaining);
        if (timeout <= 0 || !link.bus || !link.bus->isConnected()) {
            reply.timedOut = timeout <= 0;
            return reply;
        }
        QDBusMessage message = QDBusMessage::createMethodCall(service, path, interface, method);
        message.setArguments(arguments);
        const QDBusMessage returned = link.bus->call(message, QDBus::Block, timeout);
        if (returned.type() != QDBusMessage::ReplyMessage) {
            reply.timedOut = returned.errorName() == QLatin1String("org.freedesktop.DBus.Error.Timeout")
                             || returned.errorName().endsWith(QLatin1String("NoReply"));
            return reply;
        }
        reply.ok = true;
        reply.args = returned.arguments();
        return reply;
    }

private:
    QElapsedTimer m_clock;
};

QVariant unwrap(QVariant value) {
    if (value.userType() == qMetaTypeId<QDBusVariant>())
        value = value.value<QDBusVariant>().variant();
    return value;
}

QVariant first(const Reply &reply) {
    if (!reply.ok || reply.args.isEmpty())
        return {};
    return unwrap(reply.args.constFirst());
}

std::optional<int> integer(const Reply &reply) {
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

bool extentsOf(const Reply &reply, Kivi::ScreenFrame *frame) {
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

bool selectionOf(const Reply &reply, int *start, int *end) {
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

class Reader : public AccessibilityReader {
public:
    ~Reader() override = default;

    Kivi::SensitiveFocus sensitivity(const std::optional<FocusedWindow> &window, int budgetMs) override {
        Scope scope(this, budgetMs);
        if (!scope)
            return Kivi::SensitiveFocus::Unknown;
        const Target target = resolve(scope, window);
        if (!target.found)
            return Kivi::SensitiveFocus::Unknown;
        return probe(scope, target);
    }

    Selection selection(const std::optional<FocusedWindow> &window, int budgetMs) override {
        const Kivi::ScreenContext context = screenContext(window, budgetMs);
        Selection result;
        result.sensitive = context.sensitiveFocus;
        result.text = context.selectedText;
        return result;
    }

    Kivi::ScreenContext screenContext(const std::optional<FocusedWindow> &window, int budgetMs) override {
        Kivi::ScreenContext context;
        Scope scope(this, budgetMs);
        if (!scope)
            return context;
        const Target target = resolve(scope, window);
        if (!target.found)
            return context;
        Walk walk = makeWalk(scope, target, context);
        walkTree(walk, target.frame.valid() ? target.frame : target.app, true);
        if (!context.hasFocusedField && !walk.stopped())
            walkTree(walk, target.app, false);
        return context;
    }

    FieldState focusedField(const std::optional<FocusedWindow> &window, int budgetMs) override {
        budgetMs = qMin(budgetMs, Kivi::kTimings.desktop.screenContext);
        Scope scope(this, budgetMs);
        if (!scope)
            return {};
        const Target target = resolve(scope, window);
        if (!target.found)
            return {};
        const std::optional<Node> node = focusedNode(scope, target);
        if (!node || scope.timedOut)
            return {};
        return fieldFrom(scope, target, *node);
    }

    bool selectText(const std::optional<FocusedWindow> &window, const QString &fieldId, int start, int length,
                    int budgetMs) override {
        if (start < 0 || length < 0 || fieldId.isEmpty())
            return false;
        Scope scope(this, budgetMs);
        if (!scope)
            return false;
        const Target target = resolve(scope, window);
        if (!target.found)
            return false;
        const std::optional<Node> node = focusedNode(scope, target);
        if (!node || node->id() != fieldId || scope.timedOut)
            return false;
        const int remaining = scope.left();
        if (callTimeout(remaining) <= 0)
            return false;
        int startPoint = start;
        int endPoint = start + length;
        if (!node->secure && length > 0) {
            const QString text = readText(scope, node->ref, 0, qMax(endPoint, 1));
            if (!scope.timedOut && !text.isNull()) {
                startPoint = codePointAt(text, start);
                endPoint = codePointAt(text, start + length);
            }
        } else if (!node->secure && length == 0) {
            const QString text = readText(scope, node->ref, 0, qMax(start, 1));
            if (!scope.timedOut && !text.isNull())
                startPoint = codePointAt(text, start);
        }
        if (scope.timedOut || scope.left() <= Kivi::kTimings.desktop.accessibilityCallSlack)
            return false;
        if (!stateBit(states(scope, node->ref), kStateFocused) || scope.timedOut)
            return false;
        if (length == 0) {
            const Reply reply = scope.call(node->ref, kText, QStringLiteral("SetCaretOffset"), {startPoint});
            return reply.ok && !reply.args.isEmpty() && reply.args.constFirst().toBool();
        }
        const Reply reply = scope.call(node->ref, kText, QStringLiteral("SetSelection"), {0, startPoint, endPoint});
        return reply.ok && !reply.args.isEmpty() && reply.args.constFirst().toBool();
    }

    std::optional<FocusedWindow> activeWindow(int budgetMs) override {
        Scope scope(this, budgetMs);
        if (!scope)
            return std::nullopt;
        const Target target = active(scope);
        if (!target.found)
            return std::nullopt;
        FocusedWindow window;
        window.appId = target.appName;
        window.title = target.title;
        window.pid = target.pid;
        return window;
    }

private:
    struct Target {
        Ref app;
        Ref frame;
        QString appName;
        QString title;
        QString bundleId;
        qint64 pid = 0;
        bool found = false;
    };

    struct Node {
        Ref ref;
        QString role;
        QList<uint> states;
        QString title;
        QString description;
        QString identifier;
        bool secure = false;
        QString id() const { return ref.service + QLatin1Char('|') + ref.path; }
    };

    struct Scope {
        Reader *reader = nullptr;
        QElapsedTimer clock;
        int budgetMs = 0;
        bool open = false;
        bool timedOut = false;

        Scope(Reader *owner, int budget) : reader(owner), budgetMs(qMax(0, budget)) {
            clock.start();
            reader->m_bus.start(clock);
            open = reader->connectA11y(budgetMs);
        }
        explicit operator bool() const { return open; }
        int left() const { return leftMs(clock, budgetMs); }
        Reply call(const Ref &ref, const QString &interface, const QString &method,
            const QVariantList &arguments = {}) {
            if (timedOut || left() <= 0)
                return {};
            Reply reply = reader->m_bus.call(reader->m_a11y, ref.service, ref.path, interface, method, arguments,
                left());
            if (reply.timedOut)
                timedOut = true;
            return reply;
        }
        Reply call(const QString &service, const QString &path, const QString &interface, const QString &method,
                   const QVariantList &arguments = {}) {
            return call(Ref{service, path}, interface, method, arguments);
        }
    };

    struct Walk {
        Scope *scope = nullptr;
        Target target;
        Kivi::ScreenContext *context = nullptr;
        QSet<QString> visited;
        int visitedCount = 0;
        bool stopped() const { return !scope || scope->timedOut || scope->left() <= 0; }
    };

    bool connectA11y(int budgetMs) {
        const QString env = qEnvironmentVariable("AT_SPI_BUS_ADDRESS");
        const QString address = env.isEmpty() ? sessionAddress(budgetMs) : env;
        if (address.isEmpty())
            return false;
        return m_bus.open(m_a11y, address, budgetMs);
    }

    QString sessionAddress(int budgetMs) {
        QString session = qEnvironmentVariable("DBUS_SESSION_BUS_ADDRESS");
        if (session.isEmpty()) {
            const QString runtime = qEnvironmentVariable("XDG_RUNTIME_DIR");
            if (!runtime.isEmpty())
                session = QStringLiteral("unix:path=%1/bus").arg(runtime);
        }
        if (session.isEmpty() || !m_bus.open(m_session, session, budgetMs))
            return {};
        const Reply reply = m_bus.call(m_session, QStringLiteral("org.a11y.Bus"), QStringLiteral("/org/a11y/bus"),
                                       QStringLiteral("org.a11y.Bus"), QStringLiteral("GetAddress"), {},
                                       m_bus.remaining(budgetMs));
        if (!reply.ok || reply.args.isEmpty())
            return {};
        return reply.args.constFirst().toString();
    }

    QString property(Scope &scope, const Ref &ref, const QString &interface, const QString &name) {
        const Reply reply = scope.call(ref, kProperties, QStringLiteral("Get"), {interface, name});
        return first(reply).toString();
    }

    QList<Ref> children(Scope &scope, const Ref &ref) {
        const Reply countReply = scope.call(ref, kProperties, QStringLiteral("Get"), {kAccessible,
            QStringLiteral("ChildCount")});
        if (scope.timedOut)
            return {};
        bool countOk = false;
        const int count = first(countReply).toInt(&countOk);
        if (!countOk || count <= 0)
            return {};
        const Reply reply = scope.call(ref, kAccessible, QStringLiteral("GetChildren"));
        return childrenOf(first(reply), ref.service);
    }

    QList<uint> states(Scope &scope, const Ref &ref) {
        return statesOf(first(scope.call(ref, kAccessible, QStringLiteral("GetState"))));
    }

    QList<Ref> directChildren(Scope &scope, const Ref &ref) {
        const Reply reply = scope.call(ref, kAccessible, QStringLiteral("GetChildren"));
        return childrenOf(first(reply), ref.service);
    }

    qint64 processId(Scope &scope, const QString &service) {
        if (service.isEmpty() || scope.timedOut)
            return 0;
        const Reply reply = scope.call(QStringLiteral("org.freedesktop.DBus"), QStringLiteral("/org/freedesktop/DBus"),
                                       QStringLiteral("org.freedesktop.DBus"),
                                           QStringLiteral("GetConnectionUnixProcessID"),
                                       {service});
        if (!reply.ok || reply.args.isEmpty())
            return 0;
        return reply.args.constFirst().toLongLong();
    }

    bool appMatches(Scope &scope, const Ref &app, const FocusedWindow &window, QString *name, qint64 *pid) {
        *name = trimmed(property(scope, app, kAccessible, QStringLiteral("Name")));
        *pid = processId(scope, app.service);
        if (scope.timedOut)
            return false;
        return (window.pid > 0 && *pid == window.pid) || namesMatch(normalized(window.appId), normalized(*name));
    }

    Ref windowByTitle(Scope &scope, const Ref &app, const QString &title) {
        const QList<Ref> windows = directChildren(scope, app);
        if (windows.isEmpty())
            return app;
        const QString wanted = normalized(title);
        if (!wanted.isEmpty()) {
            for (const Ref &window : windows) {
                const QString have = normalized(property(scope, window, kAccessible, QStringLiteral("Name")));
                if (titleMatches(wanted, have))
                    return window;
            }
            return {};
        }
        return windows.first();
    }

    Target fromApp(Scope &scope, const Ref &app, const QString &name, qint64 pid, const QString &title,
                   const QString &bundle) {
        Target target;
        target.app = app;
        target.appName = name;
        target.pid = pid;
        target.bundleId = bundle.isEmpty() ? name : bundle;
        target.frame = windowByTitle(scope, app, title);
        target.found = target.frame.valid() && !scope.timedOut;
        if (target.found)
            target.title = trimmed(property(scope, target.frame, kAccessible, QStringLiteral("Name")));
        return target;
    }

    Target active(Scope &scope) {
        const QList<Ref> apps = directChildren(scope, Ref{kRegistry, kDesktop});
        for (const Ref &app : apps) {
            if (scope.timedOut)
                break;
            const QString name = trimmed(property(scope, app, kAccessible, QStringLiteral("Name")));
            const qint64 pid = processId(scope, app.service);
            const QList<Ref> windows = directChildren(scope, app);
            for (const Ref &window : windows) {
                if (stateBit(states(scope, window), kStateActive)) {
                    Target target;
                    target.app = app;
                    target.frame = window;
                    target.appName = name;
                    target.pid = pid;
                    target.bundleId = name;
                    target.title = trimmed(property(scope, window, kAccessible, QStringLiteral("Name")));
                    target.found = !scope.timedOut;
                    return target;
                }
            }
            if (stateBit(states(scope, app), kStateActive) && !windows.isEmpty()) {
                Target target;
                target.app = app;
                target.frame = windows.first();
                target.appName = name;
                target.pid = pid;
                target.bundleId = name;
                target.title = trimmed(property(scope, target.frame, kAccessible, QStringLiteral("Name")));
                target.found = !scope.timedOut;
                return target;
            }
        }
        return {};
    }

    Target resolve(Scope &scope, const std::optional<FocusedWindow> &window) {
        if (!window)
            return active(scope);
        const QList<Ref> apps = directChildren(scope, Ref{kRegistry, kDesktop});
        for (const Ref &app : apps) {
            if (scope.timedOut)
                break;
            QString name;
            qint64 pid = 0;
            if (!appMatches(scope, app, *window, &name, &pid))
                continue;
            Target target = fromApp(scope, app, name, window->pid > 0 ? window->pid : pid, window->title,
                window->appId);
            if (target.found)
                return target;
        }
        return {};
    }

    Kivi::SensitiveFocus probe(Scope &scope, const Target &target) {
        QList<Ref> queue;
        queue.append(target.frame.valid() ? target.frame : target.app);
        if (target.frame.path != target.app.path)
            queue.append(target.app);
        QSet<QString> seen;
        int visited = 0;
        int head = 0;
        while (head < queue.size() && visited < kMaxProbeVisited) {
            if (scope.timedOut || scope.left() <= 0)
                return Kivi::SensitiveFocus::Unknown;
            const Ref ref = queue.at(head++);
            const QString key = ref.service + QLatin1Char('|') + ref.path;
            if (seen.contains(key))
                continue;
            seen.insert(key);
            ++visited;
            const QString role = roleOf(scope, ref);
            if (role.isEmpty())
                continue;
            const QList<uint> bits = states(scope, ref);
            if (stateBit(bits, kStateFocused))
                return secureRole(role) ? Kivi::SensitiveFocus::Sensitive : Kivi::SensitiveFocus::Clear;
            if (secureRole(role))
                continue;
            for (const Ref &child : directChildren(scope, ref))
                queue.append(child);
        }
        return Kivi::SensitiveFocus::Unknown;
    }

    QString roleOf(Scope &scope, const Ref &ref) {
        const Reply reply = scope.call(ref, kAccessible, QStringLiteral("GetRoleName"));
        return reply.ok ? first(reply).toString().trimmed() : QString();
    }

    std::optional<Node> focusedNode(Scope &scope, const Target &target) {
        QList<Ref> queue;
        queue.append(target.frame.valid() ? target.frame : target.app);
        QSet<QString> seen;
        int head = 0;
        while (head < queue.size() && seen.size() < kMaxVisited) {
            if (scope.timedOut || scope.left() <= 0)
                return std::nullopt;
            const Ref ref = queue.at(head++);
            const QString key = ref.service + QLatin1Char('|') + ref.path;
            if (seen.contains(key))
                continue;
            seen.insert(key);
            const QString role = roleOf(scope, ref);
            if (role.isEmpty())
                continue;
            const QList<uint> bits = states(scope, ref);
            if (stateBit(bits, kStateFocused)) {
                Node node;
                node.ref = ref;
                node.role = role;
                node.states = bits;
                node.secure = secureRole(role);
                node.title = trimmed(property(scope, ref, kAccessible, QStringLiteral("Name")));
                node.description = trimmed(property(scope, ref, kAccessible, QStringLiteral("Description")));
                node.identifier = trimmed(property(scope, ref, kAccessible, QStringLiteral("AccessibleId")));
                if (scope.timedOut)
                    return std::nullopt;
                return node;
            }
            if (secureRole(role))
                continue;
            for (const Ref &child : directChildren(scope, ref))
                queue.append(child);
        }
        return std::nullopt;
    }

    QString readText(Scope &scope, const Ref &ref, int start, int end) {
        if (end <= start)
            return QString();
        const Reply reply = scope.call(ref, kText, QStringLiteral("GetText"), {start, end});
        if (!reply.ok)
            return QString();
        return first(reply).toString();
    }

    QString valueNumber(Scope &scope, const Ref &ref) {
        const Reply reply = scope.call(ref, kProperties, QStringLiteral("Get"), {kValue,
            QStringLiteral("CurrentValue")});
        if (!reply.ok)
            return {};
        bool ok = false;
        const double number = first(reply).toDouble(&ok);
        return ok ? QString::number(number, 'g', 15) : QString();
    }

    FieldState fieldFrom(Scope &scope, const Target &target, const Node &node) {
        FieldState field;
        field.answered = true;
        field.secure = node.secure;
        if (node.secure)
            field.value = QString();
        field.editable = stateBit(node.states, kStateEditable);
        field.terminal = terminalRole(node.role) || isTerminalApp(target.bundleId) || isTerminalApp(target.appName);
        field.id = node.id();
        Kivi::FocusedField wire;
        wire.appPid = target.pid;
        wire.appBundleId = target.bundleId;
        wire.appLocalizedName = target.appName.isEmpty() ? target.bundleId : target.appName;
        wire.role = axRole(node.role, node.states);
        wire.title = node.title;
        wire.description = node.description;
        wire.identifier = node.identifier;
        if (!node.secure) {
            const std::optional<int> count = integer(scope.call(node.ref, kText, QStringLiteral("GetCharacterCount")));
            if (scope.timedOut)
                return {};
            if (count && *count >= 0) {
                QString text;
                bool readable = *count == 0;
                if (!readable) {
                    const int wanted = qMin(*count, kMaxFieldChars + 8);
                    const Reply textReply = scope.call(node.ref, kText, QStringLiteral("GetText"), {0, wanted});
                    if (scope.timedOut)
                        return {};
                    if (textReply.ok) {
                        text = first(textReply).toString();
                        readable = true;
                    }
                }
                if (readable) {
                    field.value = cap(text, kMaxFieldChars);
                    const std::optional<int> caret = integer(scope.call(node.ref, kText,
                        QStringLiteral("GetCaretOffset")));
                    if (caret && *caret >= 0)
                        field.caret = utf16At(text, *caret);
                    const std::optional<int> selections = integer(scope.call(node.ref, kText,
                        QStringLiteral("GetNSelections")));
                    if (selections && *selections > 0) {
                        int start = 0;
                        int end = 0;
                        if (selectionOf(scope.call(node.ref, kText, QStringLiteral("GetSelection"), {0}), &start,
                                &end)) {
                            if (end < start)
                                std::swap(start, end);
                            field.selectionStart = utf16At(text, start);
                            const QString selected = readText(scope, node.ref, start,
                                qMin(end, start + kMaxFieldSelectionChars + 8));
                            field.selection = cap(selected, kMaxFieldSelectionChars);
                        }
                    }
                    wire.value = cap(*field.value, kMaxFocusedValueChars);
                }
            } else if (!count) {
                const QString number = valueNumber(scope, node.ref);
                if (!number.isEmpty()) {
                    field.value = number;
                    wire.value = number;
                }
            } else {
                field.value = QString();
            }
        }
        if (scope.timedOut)
            return {};
        Kivi::ScreenContext context;
        context.hasFocusedField = true;
        context.focusedField = wire;
        field.wire = Kivi::screenContextJson(context).value(QStringLiteral("focused_field")).toObject();
        return field;
    }

    Walk makeWalk(Scope &scope, const Target &target, Kivi::ScreenContext &context) {
        Walk walk;
        walk.scope = &scope;
        walk.target = target;
        walk.context = &context;
        return walk;
    }

    QString textRange(Walk &walk, const Ref &ref, int start, int end) {
        if (end <= start || walk.stopped())
            return {};
        return readText(*walk.scope, ref, start, end);
    }

    void captureCursor(Walk &walk, const Ref &ref, int count) {
        if (count <= 0 || walk.context->hasCursorContext || walk.stopped())
            return;
        int start = -1;
        int end = -1;
        bool haveSelection = false;
        const std::optional<int> selections = integer(walk.scope->call(ref, kText, QStringLiteral("GetNSelections")));
        if (selections && *selections > 0)
            haveSelection = selectionOf(walk.scope->call(ref, kText, QStringLiteral("GetSelection"), {0}), &start,
                &end);
        if (!haveSelection) {
            const std::optional<int> caret = integer(walk.scope->call(ref, kText, QStringLiteral("GetCaretOffset")));
            if (!caret)
                return;
            start = *caret;
            end = *caret;
        }
        start = qBound(0, start, count);
        end = qBound(0, end, count);
        if (end < start)
            std::swap(start, end);
        if (haveSelection && end > start)
            walk.context->selectedText = cap(textRange(walk, ref, start, end), kMaxSelectedChars);
        QString before = textRange(walk, ref, qMax(0, start - kMaxCursorChars), start);
        if (before.size() > kMaxCursorChars)
            before = before.right(kMaxCursorChars);
        if (!before.isEmpty() && before.front().isLowSurrogate())
            before.remove(0, 1);
        if (!before.isEmpty() && before.back().isHighSurrogate())
            before.chop(1);
        QString after = cap(textRange(walk, ref, end, qMin(count, end + kMaxCursorChars)), kMaxCursorChars);
        if (!before.isEmpty() || !after.isEmpty()) {
            walk.context->cursorContext.textBefore = before;
            walk.context->cursorContext.textAfter = after;
            walk.context->hasCursorContext = true;
        }
    }

    void captureField(Walk &walk, const Ref &ref, const QString &role, const QList<uint> &states, const QString &title,
                      const QString &description, const QString &identifier, const QString &text, int textCount) {
        if (walk.context->hasFocusedField)
            return;
        Kivi::FocusedField field;
        field.appPid = walk.target.pid;
        field.appBundleId = walk.target.bundleId;
        field.appLocalizedName = walk.target.appName.isEmpty() ? walk.target.bundleId : walk.target.appName;
        field.role = axRole(role, states);
        field.title = title;
        field.description = description;
        field.identifier = identifier;
        field.value = cap(text, kMaxFocusedValueChars);
        if (field.value.isEmpty() && !secureRole(role))
            field.value = cap(valueNumber(*walk.scope, ref), kMaxFocusedValueChars);
        walk.context->focusedField = field;
        walk.context->hasFocusedField = true;
        if (textCount > 0)
            captureCursor(walk, ref, textCount);
    }

    void walkTree(Walk &walk, const Ref &root, bool addNodes) {
        QList<QPair<Ref, int>> queue;
        queue.append({root, 0});
        int head = 0;
        while (head < queue.size() && !walk.stopped()) {
            const auto current = queue.at(head++);
            const Ref ref = current.first;
            const int depth = current.second;
            const QString key = ref.service + QLatin1Char('|') + ref.path;
            if (walk.visited.contains(key))
                continue;
            walk.visited.insert(key);
            if (++walk.visitedCount > kMaxVisited)
                return;
            const QString role = roleOf(*walk.scope, ref).toLower();
            if (role.isEmpty())
                continue;
            if (secureRole(role)) {
                if (stateBit(states(*walk.scope, ref), kStateFocused))
                    walk.context->sensitiveFocus = true;
                continue;
            }
            if (skipRole(role))
                continue;
            const QList<uint> bits = states(*walk.scope, ref);
            const bool focused = stateBit(bits, kStateFocused);
            const bool selected = stateBit(bits, kStateSelected);
            const bool visible = bits.isEmpty() || stateBit(bits, kStateShowing) || stateBit(bits, kStateVisible);
            const QString title = trimmed(property(*walk.scope, ref, kAccessible, QStringLiteral("Name")));
            const QString description = trimmed(property(*walk.scope, ref, kAccessible, QStringLiteral("Description")));
            const QString identifier = trimmed(property(*walk.scope, ref, kAccessible, QStringLiteral("AccessibleId")));
            int textCount = -1;
            QString text;
            if (textRole(role) || focused) {
                const std::optional<int> count = integer(walk.scope->call(ref, kText,
                    QStringLiteral("GetCharacterCount")));
                if (count && *count > 0) {
                    textCount = *count;
                    const int wanted = addNodes ? kMaxNodeValueChars : kMaxFocusedValueChars;
                    text = textRange(walk, ref, 0, qMin(textCount, wanted));
                }
            }
            if (focused)
                captureField(walk, ref, role, bits, title, description, identifier, text, textCount);
            if (addNodes && visible && walk.context->screenNodes.size() < kMaxNodes) {
                Kivi::ScreenNode node;
                node.bundleId = walk.target.bundleId;
                node.appName = walk.target.appName;
                node.role = axRole(role, bits);
                if (depth == 0 && node.role == QLatin1String("AXGroup"))
                    node.role = QStringLiteral("AXWindow");
                node.title = title;
                node.value = cap(text, kMaxNodeValueChars);
                node.description = description;
                node.identifier = identifier;
                node.depth = depth;
                const Reply extents = walk.scope->call(ref, kComponent, QStringLiteral("GetExtents"), {0});
                node.hasFrame = extentsOf(extents, &node.frame);
                node.hasIsFocused = true;
                node.isFocused = focused;
                node.hasIsSelected = stateBit(bits, kStateSelectable) || selectableRole(role);
                node.isSelected = node.hasIsSelected && selected;
                if (!node.title.isEmpty() || !node.value.isEmpty() || !node.description.isEmpty()
                    || !node.identifier.isEmpty())
                    walk.context->screenNodes.append(node);
            }
            if (depth >= kMaxDepth || walk.context->screenNodes.size() >= kMaxNodes)
                continue;
            for (const Ref &child : children(*walk.scope, ref))
                queue.append({child, depth + 1});
        }
    }

    Bus m_bus;
    Link m_a11y;
    Link m_session;
};

} // namespace

std::unique_ptr<AccessibilityReader> makeAtspiReader() {
    return std::make_unique<Reader>();
}

} // namespace kivi::desktop
