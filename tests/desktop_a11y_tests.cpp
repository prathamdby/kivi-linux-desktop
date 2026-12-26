// AT-SPI reader: roles, redaction, offsets, and hard time bounds.

#include <QCoreApplication>
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusVariant>
#include <QElapsedTimer>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalServer>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QMutex>
#include <QMutexLocker>
#include <QProcess>
#include <QThread>
#include <QtTest>

#include <atomic>
#include <memory>

#include <sys/stat.h>

#include "desktop/a11y/reader.h"
#include "desktop/desktop.h"

#include "support/atspi.h"
#include "support/files.h"
#include "support/private_bus.h"

using namespace support;

namespace {

struct Isolate {
    Isolate() {
        ::mkdir("/tmp/kivi-a11y-home", 0700);
        qputenv("HOME", "/tmp/kivi-a11y-home");
        qputenv("XDG_CONFIG_HOME", "/tmp/kivi-a11y-home");
        qputenv("XDG_DATA_HOME", "/tmp/kivi-a11y-home");
        qputenv("XDG_CACHE_HOME", "/tmp/kivi-a11y-home");
        qputenv("XDG_RUNTIME_DIR", "/tmp/kivi-a11y-home");
        qputenv("AT_SPI_BUS_ADDRESS", "unix:path=/tmp/kivi-a11y-no-bus");
        qputenv("DBUS_SESSION_BUS_ADDRESS", "unix:path=/tmp/kivi-a11y-no-session");
    }
};
const Isolate kIsolate;

struct Extents {
    int x = 0;
    int y = 0;
    int width = 0;
    int height = 0;
};

} // namespace

Q_DECLARE_METATYPE(Extents)

QDBusArgument &operator<<(QDBusArgument &argument, const Extents &value) {
    argument.beginStructure();
    argument << value.x << value.y << value.width << value.height;
    argument.endStructure();
    return argument;
}

const QDBusArgument &operator>>(const QDBusArgument &argument, Extents &value) {
    argument.beginStructure();
    argument >> value.x >> value.y >> value.width >> value.height;
    argument.endStructure();
    return argument;
}

namespace {

constexpr int kActive = 1;
constexpr int kEditable = 7;
constexpr int kFocused = 12;
constexpr int kMultiLine = 17;
constexpr int kSelectable = 22;
constexpr int kSelected = 23;
constexpr int kShowing = 25;
constexpr int kVisible = 30;

const QString kService = QStringLiteral("org.a11y.atspi.Registry");
const QString kRoot = QStringLiteral("/org/a11y/atspi/accessible/root");

uint stateBits(std::initializer_list<int> bits) {
    uint value = (1u << kShowing) | (1u << kVisible);
    for (int bit : bits)
        value |= 1u << bit;
    return value;
}

int codePoints(const QString &text) {
    return int(text.toUcs4().size());
}

QString sliceCodePoints(const QString &text, int start, int end) {
    if (start < 0)
        start = 0;
    if (end <= start)
        return {};
    int index = 0;
    int point = 0;
    int from = 0;
    while (index < text.size() && point < end) {
        const int next = text.at(index).isHighSurrogate() && index + 1 < text.size()
                                 && text.at(index + 1).isLowSurrogate()
                             ? index + 2
                             : index + 1;
        if (point == start)
            from = index;
        index = next;
        ++point;
        if (point == end)
            return text.mid(from, index - from);
    }
    return point > start ? text.mid(from) : QString();
}

struct Node {
    Node() = default;
    Node(QString role, QString name, QString description = {}, QString identifier = {}, uint states = 0,
         QStringList children = {}, QString text = {}, int caret = -1, bool hasSelection = false,
         int selectionStart = 0, int selectionEnd = 0, Extents extents = {}, bool hang = false,
         bool rejectSelection = false)
        : role(std::move(role)), name(std::move(name)), description(std::move(description)),
          identifier(std::move(identifier)), states(states == 0 ? stateBits({}) : states),
          children(std::move(children)), text(std::move(text)), caret(caret), hasSelection(hasSelection),
          selectionStart(selectionStart), selectionEnd(selectionEnd), extents(extents), hang(hang),
          rejectSelection(rejectSelection) {}

    QString role;
    QString name;
    QString description;
    QString identifier;
    uint states = 0;
    QStringList children;
    QString text;
    int caret = -1;
    bool hasSelection = false;
    int selectionStart = 0;
    int selectionEnd = 0;
    Extents extents;
    bool hang = false;
    bool rejectSelection = false;
    bool failText = false;
    bool dropFocusOnText = false;
    uint roleId = 0; // what GetRole answers
};

struct Call {
    QString path;
    QString interface;
    QString method;
    QVariantList arguments;
};

class Tree : public QDBusVirtualObject {
public:
    void setAddress(const QString &address) {
        QMutexLocker locker(&mutex);
        m_address = address;
    }

    void reset() {
        splitExtents = false;
        nodes.clear();
        calls.clear();
        add(kRoot, Node{QStringLiteral("desktop frame"), QStringLiteral("Desktop"), {}, {}, stateBits({}),
                        {QStringLiteral("/org/a11y/atspi/accessible/firefox"),
                         QStringLiteral("/org/a11y/atspi/accessible/kitty"),
                         QStringLiteral("/org/a11y/atspi/accessible/locker"),
                         QStringLiteral("/org/a11y/atspi/accessible/writer"),
                         QStringLiteral("/org/a11y/atspi/accessible/panelapp"),
                         QStringLiteral("/org/a11y/atspi/accessible/stuck")}});
        add(QStringLiteral("/org/a11y/atspi/accessible/firefox"),
            Node{QStringLiteral("application"), QStringLiteral("firefox"), {}, {}, stateBits({}),
                 {QStringLiteral("/org/a11y/atspi/accessible/chat")}});
        add(QStringLiteral("/org/a11y/atspi/accessible/chat"),
            Node{QStringLiteral("frame"), QStringLiteral("Chat"), {}, {}, stateBits({kActive}),
                 {QStringLiteral("/org/a11y/atspi/accessible/message"),
                  QStringLiteral("/org/a11y/atspi/accessible/send"),
                  QStringLiteral("/org/a11y/atspi/accessible/file"),
                  QStringLiteral("/org/a11y/atspi/accessible/row"),
                  QStringLiteral("/org/a11y/atspi/accessible/notes"),
                  QStringLiteral("/org/a11y/atspi/accessible/single")},
                 {}, -1, false, 0, 0, Extents{1, 2, 800, 600}});
        add(QStringLiteral("/org/a11y/atspi/accessible/message"),
            Node{QStringLiteral("entry"), QStringLiteral("Message"), QStringLiteral("Type a message"),
                 QStringLiteral("msg-input"), stateBits({kFocused, kEditable}), {}, QStringLiteral("hello world"), 6,
                 false, 0, 0, Extents{8, 16, 120, 24}});
        add(QStringLiteral("/org/a11y/atspi/accessible/send"),
            Node{QStringLiteral("push button"), QStringLiteral("Send"), {}, {}, stateBits({}), {}, {}, -1, false, 0, 0,
                 Extents{200, 16, 40, 24}});
        add(QStringLiteral("/org/a11y/atspi/accessible/file"),
            Node{QStringLiteral("menu item"), QStringLiteral("File"), {}, {}, stateBits({}),
                 {QStringLiteral("/org/a11y/atspi/accessible/hidden")}});
        add(QStringLiteral("/org/a11y/atspi/accessible/hidden"),
            Node{QStringLiteral("label"), QStringLiteral("HiddenLabel")});
        add(QStringLiteral("/org/a11y/atspi/accessible/row"),
            Node{QStringLiteral("list item"), QStringLiteral("Inbox"), {}, {}, stateBits({kSelectable, kSelected})});
        add(QStringLiteral("/org/a11y/atspi/accessible/notes"),
            Node{QStringLiteral("text"), QStringLiteral("Notes"), {}, {}, stateBits({kMultiLine}), {},
                 QStringLiteral("abc")});
        add(QStringLiteral("/org/a11y/atspi/accessible/single"),
            Node{QStringLiteral("text"), QStringLiteral("Single"), {}, {}, stateBits({}), {}, QStringLiteral("z")});
        add(QStringLiteral("/org/a11y/atspi/accessible/kitty"),
            Node{QStringLiteral("application"), QStringLiteral("kitty"), {}, {}, stateBits({}),
                 {QStringLiteral("/org/a11y/atspi/accessible/shell")}});
        add(QStringLiteral("/org/a11y/atspi/accessible/shell"),
            Node{QStringLiteral("frame"), QStringLiteral("Shell"), {}, {}, stateBits({}),
                 {QStringLiteral("/org/a11y/atspi/accessible/prompt")}});
        add(QStringLiteral("/org/a11y/atspi/accessible/prompt"),
            Node{QStringLiteral("terminal"), QStringLiteral("Prompt"), {}, {}, stateBits({kFocused, kEditable}), {},
                 QStringLiteral("user@host")});
        add(QStringLiteral("/org/a11y/atspi/accessible/locker"),
            Node{QStringLiteral("application"), QStringLiteral("locker"), {}, {}, stateBits({}),
                 {QStringLiteral("/org/a11y/atspi/accessible/unlock")}});
        add(QStringLiteral("/org/a11y/atspi/accessible/unlock"),
            Node{QStringLiteral("frame"), QStringLiteral("Unlock"), {}, {}, stateBits({}),
                 {QStringLiteral("/org/a11y/atspi/accessible/secret")}});
        add(QStringLiteral("/org/a11y/atspi/accessible/secret"),
            Node{QStringLiteral("password text"), QStringLiteral("Password"), {}, {}, stateBits({kFocused, kEditable}),
                 {}, QStringLiteral("secret")});
        add(QStringLiteral("/org/a11y/atspi/accessible/writer"),
            Node{QStringLiteral("application"), QStringLiteral("writer"), {}, {}, stateBits({}),
                 {QStringLiteral("/org/a11y/atspi/accessible/draft")}});
        add(QStringLiteral("/org/a11y/atspi/accessible/draft"),
            Node{QStringLiteral("frame"), QStringLiteral("Draft"), {}, {}, stateBits({}),
                 {QStringLiteral("/org/a11y/atspi/accessible/blank")}});
        add(QStringLiteral("/org/a11y/atspi/accessible/blank"),
            Node{QStringLiteral("entry"), QStringLiteral("Body"), {}, {}, stateBits({}), {}, QStringLiteral("draft")});
        add(QStringLiteral("/org/a11y/atspi/accessible/panelapp"),
            Node{QStringLiteral("application"), QStringLiteral("panelapp"), {}, {}, stateBits({}),
                 {QStringLiteral("/org/a11y/atspi/accessible/panel")}});
        add(QStringLiteral("/org/a11y/atspi/accessible/panel"),
            Node{QStringLiteral("filler"), QStringLiteral("Panel"), {}, {}, stateBits({}),
                 {QStringLiteral("/org/a11y/atspi/accessible/caption")}});
        add(QStringLiteral("/org/a11y/atspi/accessible/caption"),
            Node{QStringLiteral("label"), QStringLiteral("Caption")});
        add(QStringLiteral("/org/a11y/atspi/accessible/stuck"),
            Node{QStringLiteral("application"), QStringLiteral("stuck"), {}, {}, stateBits({}),
                 {QStringLiteral("/org/a11y/atspi/accessible/frozen")}});
        add(QStringLiteral("/org/a11y/atspi/accessible/frozen"),
            Node{QStringLiteral("frame"), QStringLiteral("Frozen"), {}, {}, stateBits({}),
                 {QStringLiteral("/org/a11y/atspi/accessible/void")}});
        add(QStringLiteral("/org/a11y/atspi/accessible/void"), Node{QStringLiteral("entry"), QStringLiteral("Void"), {},
                                                                   {}, stateBits({kFocused}), {}, {}, -1, false, 0, 0,
                                                                   {}, true});
    }

    Node *edit(const QString &path) {
        auto it = nodes.find(path);
        return it == nodes.end() ? nullptr : &it.value();
    }

    bool called(const QString &path, const QString &method) const {
        for (const Call &call : calls) {
            if (call.path == path && call.method == method)
                return true;
        }
        return false;
    }

    QList<QVariantList> arguments(const QString &path, const QString &method) const {
        QList<QVariantList> found;
        for (const Call &call : calls) {
            if (call.path == path && call.method == method)
                found.append(call.arguments);
        }
        return found;
    }

    void clearCalls() { calls.clear(); }

    QString introspect(const QString &) const override { return {}; }

    bool handleMessage(const QDBusMessage &message, const QDBusConnection &connection) override {
        QMutexLocker locker(&mutex);
        const QString path = message.path();
        const QString method = message.member();
        calls.append(Call{path, message.interface(), method, message.arguments()});
        if (message.interface() == QLatin1String("org.a11y.Bus") && method == QLatin1String("GetAddress")) {
            QDBusMessage reply = message.createReply();
            reply << m_address;
            connection.send(reply);
            return true;
        }
        const auto it = nodes.constFind(path);
        if (it == nodes.constEnd() || it->hang)
            return it != nodes.constEnd();
        const Node &node = it.value();
        if (message.interface() == QLatin1String("org.a11y.atspi.Accessible"))
            return accessible(message, connection, node);
        if (message.interface() == QLatin1String("org.a11y.atspi.Text"))
            return text(message, connection, nodes[path]);
        if (message.interface() == QLatin1String("org.a11y.atspi.Component")
            && method == QLatin1String("GetExtents")) {
            // at-spi takes the coordinate type as an unsigned number and rejects any other type.
            if (message.arguments().value(0).userType() != QMetaType::UInt)
                return false;
            QDBusMessage reply = message.createReply();
            if (splitExtents)
                reply << node.extents.x << node.extents.y << node.extents.width << node.extents.height;
            else
                reply << QVariant::fromValue(node.extents);
            connection.send(reply);
            return true;
        }
        if (message.interface() == QLatin1String("org.freedesktop.DBus.Properties")
            && method == QLatin1String("Get")) {
            const QString property = message.arguments().size() > 1 ? message.arguments().at(1).toString() : QString();
            QVariant value;
            if (property == QLatin1String("Name"))
                value = node.name;
            else if (property == QLatin1String("Description"))
                value = node.description;
            else if (property == QLatin1String("AccessibleId"))
                value = node.identifier;
            else if (property == QLatin1String("ChildCount"))
                value = int(node.children.size());
            else if (property == QLatin1String("CharacterCount"))
                value = codePoints(node.text);
            else if (property == QLatin1String("CaretOffset"))
                value = node.caret;
            else
                return false;
            QDBusMessage reply = message.createReply();
            reply << QVariant::fromValue(QDBusVariant(value));
            connection.send(reply);
            return true;
        }
        return false;
    }

    QMutex mutex;
    QHash<QString, Node> nodes;
    QList<Call> calls;
    bool splitExtents = false;

private:
    void add(const QString &path, const Node &node) { nodes.insert(path, node); }

    bool accessible(const QDBusMessage &message, const QDBusConnection &connection, const Node &node) {
        QDBusMessage reply = message.createReply();
        if (message.member() == QLatin1String("GetChildren")) {
            AtspiRefList refs;
            for (const QString &child : node.children)
                refs.refs.append(AtspiRef{kService, QDBusObjectPath(child)});
            reply << QVariant::fromValue(refs);
        } else if (message.member() == QLatin1String("GetRoleName")) {
            reply << node.role;
        } else if (message.member() == QLatin1String("GetRole")) {
            reply << node.roleId;
        } else if (message.member() == QLatin1String("GetState")) {
            AtspiStates states;
            states.values.append(node.states);
            reply << QVariant::fromValue(states);
        } else {
            return false;
        }
        connection.send(reply);
        return true;
    }

    bool text(const QDBusMessage &message, const QDBusConnection &connection, Node &node) {
        const QVariantList arguments = message.arguments();
        QDBusMessage reply = message.createReply();
        if (message.member() == QLatin1String("GetText")) {
            if (node.failText)
                return false;
            if (node.dropFocusOnText)
                node.states &= ~(1u << kFocused);
            const int start = arguments.value(0).toInt();
            const int end = arguments.value(1).toInt();
            reply << sliceCodePoints(node.text, start, end);
        } else if (message.member() == QLatin1String("GetNSelections")) {
            reply << (node.hasSelection ? 1 : 0);
        } else if (message.member() == QLatin1String("GetSelection")) {
            reply << node.selectionStart << node.selectionEnd;
        } else if (message.member() == QLatin1String("SetCaretOffset")) {
            reply << !node.rejectSelection;
        } else if (message.member() == QLatin1String("AddSelection")) {
            reply << !node.rejectSelection;
        } else if (message.member() == QLatin1String("SetSelection")) {
            reply << (node.hasSelection && !node.rejectSelection);
        } else {
            return false;
        }
        connection.send(reply);
        return true;
    }

    QString m_address;
};

class BusThread : public QThread {
public:
    void run() override {
        QDBusConnection bus = QDBusConnection::connectToBus(address, connectionName);
        const bool registered = bus.isConnected() && bus.registerService(QStringLiteral("org.a11y.Bus"))
                                && bus.registerService(kService)
                                && bus.registerVirtualObject(QStringLiteral("/"), tree, QDBusConnection::SubPath);
        {
            QMutexLocker locker(&mutex);
            ok = registered;
            ready = true;
            changed.wakeAll();
        }
        if (registered)
            exec();
        bus.unregisterObject(QStringLiteral("/"));
        QDBusConnection::disconnectFromBus(connectionName);
    }

    QString address;
    QString connectionName;
    Tree *tree = nullptr;
    QMutex mutex;
    QWaitCondition changed;
    bool ready = false;
    bool ok = false;
};

class PrivateBus {
public:
    bool start(QString *error) {
        daemon.start(QStringLiteral("dbus-daemon"),
                     support::privateBusArguments(config.path()) << QStringLiteral("--print-address=1"));
        if (!daemon.waitForStarted(2000)) {
            *error = QStringLiteral("dbus-daemon did not start");
            return false;
        }
        QElapsedTimer timer;
        timer.start();
        while (!daemon.canReadLine() && timer.elapsed() < 2000)
            daemon.waitForReadyRead(50);
        address = QString::fromUtf8(daemon.readLine()).trimmed();
        if (address.isEmpty()) {
            *error = QStringLiteral("dbus-daemon did not print an address");
            return false;
        }
        qDBusRegisterMetaType<AtspiRef>();
        qDBusRegisterMetaType<AtspiRefList>();
        qDBusRegisterMetaType<AtspiStates>();
        qDBusRegisterMetaType<Extents>();
        tree.setAddress(address);
        tree.reset();
        tree.moveToThread(&thread);
        thread.address = address;
        thread.connectionName = QStringLiteral("kivi-a11y-mock");
        thread.tree = &tree;
        thread.start();
        QMutexLocker locker(&thread.mutex);
        while (!thread.ready && timer.elapsed() < 3000)
            thread.changed.wait(&thread.mutex, 50);
        if (!thread.ok) {
            *error = QStringLiteral("mock AT-SPI objects did not register");
            return false;
        }
        return true;
    }

    ~PrivateBus() {
        if (thread.isRunning()) {
            thread.quit();
            if (!thread.wait(2000))
                thread.terminate();
        }
        if (daemon.state() != QProcess::NotRunning) {
            daemon.terminate();
            if (!daemon.waitForFinished(500))
                daemon.kill();
            daemon.waitForFinished(200);
        }
    }

    QString address;
    Tree tree;
    BusThread thread;
    QTemporaryDir config;
    QProcess daemon;
};

FocusedWindow windowFor(const QString &app, const QString &title) {
    FocusedWindow window;
    window.appId = app;
    window.title = title;
    return window;
}

QString nodeText(const Kivi::ScreenContext &context, const QString &title) {
    for (const Kivi::ScreenNode &node : context.screenNodes) {
        if (node.title == title)
            return node.value;
    }
    return {};
}

const Kivi::ScreenNode *nodeNamed(const Kivi::ScreenContext &context, const QString &title) {
    for (const Kivi::ScreenNode &node : context.screenNodes) {
        if (node.title == title)
            return &node;
    }
    return nullptr;
}

// The compositor still knows this window. copySelection only sends Ctrl+C when
// the tracker agrees, so the count is the key chord, not a refused probe.
class HeldWindow : public kivi::desktop::WindowTracker {
public:
    explicit HeldWindow(FocusedWindow window) : m_window(std::move(window)) {}
    std::optional<FocusedWindow> current() override { return m_window; }
    kivi::desktop::Identity identity() const override { return kivi::desktop::Identity::Full; }

private:
    FocusedWindow m_window;
};

class CountingKeys : public kivi::desktop::KeySender {
public:
    explicit CountingKeys(const std::shared_ptr<std::atomic<int>> &copies) : m_copies(copies) {}
    bool ready(Message *) override { return true; }
    bool paste(const std::optional<FocusedWindow> &, bool) override { return false; }
    bool copy(const FocusedWindow &, bool) override {
        m_copies->fetch_add(1);
        return false;
    }
    bool pressReturn(const FocusedWindow &) override { return false; }

private:
    std::shared_ptr<std::atomic<int>> m_copies;
};

} // namespace

class DesktopA11yTests : public QObject {
    Q_OBJECT

private slots:
    void initTestCase() {
        qunsetenv("WAYLAND_DISPLAY");
        qunsetenv("DISPLAY");
        if (QStandardPaths::findExecutable(QStringLiteral("dbus-daemon")).isEmpty()) {
            if (qEnvironmentVariableIsSet("KIVI_REQUIRE_SWAY"))
                QFAIL("missing dbus-daemon");
            QSKIP("missing dbus-daemon");
        }
        QString error;
        QVERIFY2(m_bus.start(&error), qPrintable(error));
    }

    void cleanup() {
        QMutexLocker locker(&m_bus.tree.mutex);
        m_bus.tree.reset();
    }

    void offAnswersUnknown() {
        ScopedEnv bus("AT_SPI_BUS_ADDRESS", "unix:path=/tmp/kivi-a11y-no-bus");
        auto reader = kivi::desktop::makeAtspiReader();
        QElapsedTimer clock;
        clock.start();
        QCOMPARE(reader->sensitivity(windowFor(QStringLiteral("firefox"), QStringLiteral("Chat")), 2000),
                 Kivi::SensitiveFocus::Unknown);
        QVERIFY2(clock.elapsed() < 200, qPrintable(QString::number(clock.elapsed())));
        QVERIFY(!reader->focusedField(std::nullopt, 2000).answered);
        QVERIFY(!reader->activeWindow(2000));
        QVERIFY(reader->screenContext(std::nullopt, 2000).screenNodes.isEmpty());
        QVERIFY(!reader->selectText(std::nullopt, QStringLiteral("any"), 0, 1, 2000));
    }

    void neverRepliesWithinBudget() {
        ScopedEnv bus("AT_SPI_BUS_ADDRESS", m_bus.address.toUtf8());
        auto reader = kivi::desktop::makeAtspiReader();
        QElapsedTimer clock;
        clock.start();
        const int budget = 350;
        QCOMPARE(reader->sensitivity(windowFor(QStringLiteral("stuck"), QStringLiteral("Frozen")), budget),
                 Kivi::SensitiveFocus::Unknown);
        const qint64 elapsed = clock.elapsed();
        QVERIFY2(elapsed < budget + 40, qPrintable(QString::number(elapsed)));
        QVERIFY2(elapsed > 80, qPrintable(QString::number(elapsed)));
        QVERIFY(!reader->focusedField(windowFor(QStringLiteral("stuck"), QStringLiteral("Frozen")), budget).answered);
    }

    void silentBusWithinBudget() {
        QLocalServer::removeServer(QStringLiteral("/tmp/kivi-a11y-blackhole"));
        QLocalServer server;
        QVERIFY(server.listen(QStringLiteral("/tmp/kivi-a11y-blackhole")));
        ScopedEnv bus("AT_SPI_BUS_ADDRESS", QByteArray("unix:path=") + server.fullServerName().toUtf8());
        auto reader = kivi::desktop::makeAtspiReader();
        QElapsedTimer clock;
        clock.start();
        const int budget = 300;
        QCOMPARE(reader->activeWindow(budget), std::nullopt);
        const qint64 elapsed = clock.elapsed();
        server.close();
        QLocalServer::removeServer(QStringLiteral("/tmp/kivi-a11y-blackhole"));
        QThread::msleep(100);
        QVERIFY2(elapsed < budget + 40, qPrintable(QString::number(elapsed)));
        QVERIFY2(elapsed > 50, qPrintable(QString::number(elapsed)));
        reader.reset();
    }

    void sensitivityMatchesRole() {
        ScopedEnv bus("AT_SPI_BUS_ADDRESS", m_bus.address.toUtf8());
        auto reader = kivi::desktop::makeAtspiReader();
        const auto chat = windowFor(QStringLiteral("firefox"), QStringLiteral("Chat"));
        QCOMPARE(reader->sensitivity(chat, 2000), Kivi::SensitiveFocus::Clear);
        QCOMPARE(reader->sensitivity(std::nullopt, 2000), Kivi::SensitiveFocus::Clear);
        QCOMPARE(reader->sensitivity(windowFor(QStringLiteral("locker"), QStringLiteral("Unlock")), 2000),
                 Kivi::SensitiveFocus::Sensitive);
        QCOMPARE(reader->sensitivity(windowFor(QStringLiteral("writer"), QStringLiteral("Draft")), 2000),
                 Kivi::SensitiveFocus::Unknown);
        QCOMPARE(reader->sensitivity(windowFor(QStringLiteral("firefox"), QStringLiteral("Missing")), 2000),
                 Kivi::SensitiveFocus::Unknown);
        QCOMPARE(reader->sensitivity(windowFor(QStringLiteral("chrome"), QStringLiteral("Chat")), 2000),
                 Kivi::SensitiveFocus::Unknown);
        QMutexLocker locker(&m_bus.tree.mutex);
        QVERIFY(!m_bus.tree.called(QStringLiteral("/org/a11y/atspi/accessible/secret"), QStringLiteral("GetText")));
    }

    void aPasswordFieldIsKnownByItsRoleNotItsRoleName_data() {
        QTest::addColumn<QString>("roleName");
        QTest::newRow("GTK 4") << "text box";
        QTest::newRow("Qt") << "text";
    }

    void aPasswordFieldIsKnownByItsRoleNotItsRoleName() {
        QFETCH(QString, roleName);
        ScopedEnv bus("AT_SPI_BUS_ADDRESS", m_bus.address.toUtf8());
        const QString secret = QStringLiteral("/org/a11y/atspi/accessible/secret");
        {
            QMutexLocker locker(&m_bus.tree.mutex);
            m_bus.tree.edit(secret)->role = roleName;
            m_bus.tree.edit(secret)->roleId = 40; // ATSPI_ROLE_PASSWORD_TEXT
        }
        auto reader = kivi::desktop::makeAtspiReader();
        const auto locker = windowFor(QStringLiteral("locker"), QStringLiteral("Unlock"));
        QCOMPARE(reader->sensitivity(locker, 2000), Kivi::SensitiveFocus::Sensitive);
        QVERIFY(reader->focusedField(locker, 2000).secure);
        const Kivi::ScreenContext screen = reader->screenContext(locker, 2000);
        QVERIFY(screen.sensitiveFocus);
        QVERIFY(!screen.hasFocusedField);
        QMutexLocker guard(&m_bus.tree.mutex);
        QVERIFY(!m_bus.tree.called(secret, QStringLiteral("GetText")));
    }

    void anEmptyEntryForTheSameProcessDoesNotHideTheField() {
        ScopedEnv bus("AT_SPI_BUS_ADDRESS", m_bus.address.toUtf8());
        {
            // A Qt app with GNOME's GTK theme is listed twice, the theme's empty entry first.
            QMutexLocker locker(&m_bus.tree.mutex);
            const QString twin = QStringLiteral("/org/a11y/atspi/accessible/twin");
            Node entry;
            entry.role = QStringLiteral("application");
            entry.name = QStringLiteral("python3");
            m_bus.tree.nodes.insert(twin, entry);
            m_bus.tree.edit(kRoot)->children.prepend(twin);
        }
        auto reader = kivi::desktop::makeAtspiReader();
        auto locker = windowFor(QStringLiteral("locker"), QStringLiteral("Unlock"));
        locker.pid = QCoreApplication::applicationPid(); // the pid of every app on this bus
        QCOMPARE(reader->sensitivity(locker, 2000), Kivi::SensitiveFocus::Sensitive);
        QVERIFY(reader->focusedField(locker, 2000).secure);
    }

    void focusedFieldReadsText() {
        ScopedEnv bus("AT_SPI_BUS_ADDRESS", m_bus.address.toUtf8());
        auto reader = kivi::desktop::makeAtspiReader();
        const auto chat = windowFor(QStringLiteral("firefox"), QStringLiteral("Chat"));
        const FieldState first = reader->focusedField(chat, 2000);
        const FieldState second = reader->focusedField(std::nullopt, 2000);
        QVERIFY(first.answered);
        QCOMPARE(first.id, second.id);
        QVERIFY(first.id.contains(QStringLiteral("/org/a11y/atspi/accessible/message")));
        QVERIFY(first.editable);
        QVERIFY(!first.secure);
        QVERIFY(!first.terminal);
        QCOMPARE(first.value, QStringLiteral("hello world"));
        QCOMPARE(first.caret, 6);
        QCOMPARE(first.selection, QString());
        QCOMPARE(first.wire.value(QStringLiteral("role")).toString(), QStringLiteral("AXTextField"));
        QCOMPARE(first.wire.value(QStringLiteral("title")).toString(), QStringLiteral("Message"));
        QCOMPARE(first.wire.value(QStringLiteral("value")).toString(), QStringLiteral("hello world"));
        QCOMPARE(first.wire.value(QStringLiteral("description")).toString(), QStringLiteral("Type a message"));
        QCOMPARE(first.wire.value(QStringLiteral("identifier")).toString(), QStringLiteral("msg-input"));
        QCOMPARE(first.wire.value(QStringLiteral("app_bundle_id")).toString(), QStringLiteral("firefox"));
        QVERIFY(!first.wire.contains(QStringLiteral("selected_text")));

        const FieldState terminal = reader->focusedField(windowFor(QStringLiteral("kitty"), QStringLiteral("Shell")), 2000);
        QVERIFY(terminal.answered);
        QVERIFY(terminal.terminal);
        QCOMPARE(terminal.value, QStringLiteral("user@host"));

        const FieldState secret = reader->focusedField(windowFor(QStringLiteral("locker"), QStringLiteral("Unlock")), 2000);
        QVERIFY(secret.answered);
        QVERIFY(secret.secure);
        QCOMPARE(secret.value, QString());
        QCOMPARE(secret.selection, QString());
        QVERIFY(!secret.wire.contains(QStringLiteral("value")));
        {
            QMutexLocker locker(&m_bus.tree.mutex);
            QVERIFY(!m_bus.tree.called(QStringLiteral("/org/a11y/atspi/accessible/secret"), QStringLiteral("GetText")));
        }

        QVERIFY(!reader->focusedField(windowFor(QStringLiteral("writer"), QStringLiteral("Draft")), 2000).answered);

        {
            QMutexLocker locker(&m_bus.tree.mutex);
            Node *message = m_bus.tree.edit(QStringLiteral("/org/a11y/atspi/accessible/message"));
            QVERIFY(message);
            message->text = QStringLiteral("a") + QString(QChar(0xD83D)) + QString(QChar(0xDE00)) + QStringLiteral("b");
            message->caret = 2;
            message->hasSelection = true;
            message->selectionStart = 1;
            message->selectionEnd = 2;
        }
        const FieldState emoji = reader->focusedField(chat, 2000);
        QCOMPARE(emoji.caret, 3);
        QCOMPARE(emoji.selectionStart, 1);
        QCOMPARE(emoji.selection, QString(QChar(0xD83D)) + QString(QChar(0xDE00)));

        const QString longText(45000, QLatin1Char('x'));
        {
            QMutexLocker locker(&m_bus.tree.mutex);
            Node *message = m_bus.tree.edit(QStringLiteral("/org/a11y/atspi/accessible/message"));
            message->text = longText;
            message->caret = 10;
            message->hasSelection = true;
            message->selectionStart = 0;
            message->selectionEnd = 30000;
        }
        const FieldState capped = reader->focusedField(chat, 2000);
        QCOMPARE(capped.value->size(), 40000);
        QCOMPARE(capped.selection.size(), 20001);
        QCOMPARE(capped.wire.value(QStringLiteral("value")).toString().size(), 2000);
    }

    void selectTextUsesAtspiOffsets() {
        ScopedEnv bus("AT_SPI_BUS_ADDRESS", m_bus.address.toUtf8());
        auto reader = kivi::desktop::makeAtspiReader();
        const auto chat = windowFor(QStringLiteral("firefox"), QStringLiteral("Chat"));
        const FieldState field = reader->focusedField(chat, 2000);
        QVERIFY(field.answered);
        {
            QMutexLocker locker(&m_bus.tree.mutex);
            m_bus.tree.edit(QStringLiteral("/org/a11y/atspi/accessible/message"))->hasSelection = true;
            m_bus.tree.clearCalls();
        }
        QVERIFY(reader->selectText(chat, field.id, 1, 3, 2000));
        {
            QMutexLocker locker(&m_bus.tree.mutex);
            const QList<QVariantList> calls =
                m_bus.tree.arguments(QStringLiteral("/org/a11y/atspi/accessible/message"), QStringLiteral("SetSelection"));
            QCOMPARE(calls.size(), 1);
            QCOMPARE(calls.first().at(0).toInt(), 0);
            QCOMPARE(calls.first().at(1).toInt(), 1);
            QCOMPARE(calls.first().at(2).toInt(), 4);
            QVERIFY(m_bus.tree.arguments(QStringLiteral("/org/a11y/atspi/accessible/message"),
                                         QStringLiteral("SetCaretOffset")).isEmpty());
            m_bus.tree.clearCalls();
        }
        QVERIFY(reader->selectText(chat, field.id, 2, 0, 2000));
        {
            QMutexLocker locker(&m_bus.tree.mutex);
            const QList<QVariantList> calls =
                m_bus.tree.arguments(QStringLiteral("/org/a11y/atspi/accessible/message"), QStringLiteral("SetCaretOffset"));
            QCOMPARE(calls.size(), 1);
            QCOMPARE(calls.first().at(0).toInt(), 2);
            QVERIFY(m_bus.tree.arguments(QStringLiteral("/org/a11y/atspi/accessible/message"),
                                         QStringLiteral("SetSelection")).isEmpty());
            m_bus.tree.clearCalls();
        }
        QVERIFY(!reader->selectText(chat, QStringLiteral("other-field"), 0, 1, 2000));
        QVERIFY(!reader->selectText(windowFor(QStringLiteral("writer"), QStringLiteral("Draft")), field.id, 0, 1, 2000));
        {
            QMutexLocker locker(&m_bus.tree.mutex);
            QVERIFY(m_bus.tree.arguments(QStringLiteral("/org/a11y/atspi/accessible/message"),
                                         QStringLiteral("SetSelection")).isEmpty());
            QVERIFY(m_bus.tree.arguments(QStringLiteral("/org/a11y/atspi/accessible/message"),
                                         QStringLiteral("SetCaretOffset")).isEmpty());
            Node *message = m_bus.tree.edit(QStringLiteral("/org/a11y/atspi/accessible/message"));
            message->rejectSelection = true;
            message->text = QStringLiteral("a") + QString(QChar(0xD83D)) + QString(QChar(0xDE00)) + QStringLiteral("b");
        }
        QVERIFY(!reader->selectText(chat, field.id, 0, 1, 2000));
        QVERIFY(reader->selectText(chat, field.id, 1, 2, 2000) == false);
        {
            QMutexLocker locker(&m_bus.tree.mutex);
            Node *message = m_bus.tree.edit(QStringLiteral("/org/a11y/atspi/accessible/message"));
            message->rejectSelection = false;
            const QList<QVariantList> calls =
                m_bus.tree.arguments(QStringLiteral("/org/a11y/atspi/accessible/message"), QStringLiteral("SetSelection"));
            QVERIFY(!calls.isEmpty());
            QCOMPARE(calls.last().at(1).toInt(), 1);
            QCOMPARE(calls.last().at(2).toInt(), 2);
        }
    }

    void selectTextAddsASelectionWhereThereIsNone() {
        ScopedEnv bus("AT_SPI_BUS_ADDRESS", m_bus.address.toUtf8());
        auto reader = kivi::desktop::makeAtspiReader();
        const auto chat = windowFor(QStringLiteral("firefox"), QStringLiteral("Chat"));
        const FieldState field = reader->focusedField(chat, 2000);
        QVERIFY(reader->selectText(chat, field.id, 1, 3, 2000));
        QMutexLocker locker(&m_bus.tree.mutex);
        const QList<QVariantList> calls =
            m_bus.tree.arguments(QStringLiteral("/org/a11y/atspi/accessible/message"), QStringLiteral("AddSelection"));
        QCOMPARE(calls.size(), 1);
        QCOMPARE(calls.first().at(0).toInt(), 1);
        QCOMPARE(calls.first().at(1).toInt(), 4);
        QVERIFY(!m_bus.tree.called(QStringLiteral("/org/a11y/atspi/accessible/message"), QStringLiteral("SetSelection")));
    }

    void screenContextMatchesToday() {
        ScopedEnv bus("AT_SPI_BUS_ADDRESS", m_bus.address.toUtf8());
        auto reader = kivi::desktop::makeAtspiReader();
        const auto chat = windowFor(QStringLiteral("firefox"), QStringLiteral("Chat"));
        {
            QMutexLocker locker(&m_bus.tree.mutex);
            Node *message = m_bus.tree.edit(QStringLiteral("/org/a11y/atspi/accessible/message"));
            message->hasSelection = true;
            message->selectionStart = 0;
            message->selectionEnd = 5;
        }
        const Kivi::ScreenContext context = reader->screenContext(chat, 2000);
        QVERIFY(context.hasFocusedField);
        QCOMPARE(context.focusedField.role, QStringLiteral("AXTextField"));
        QCOMPARE(context.focusedField.title, QStringLiteral("Message"));
        QCOMPARE(context.focusedField.value, QStringLiteral("hello world"));
        QCOMPARE(context.focusedField.appBundleId, QStringLiteral("firefox"));
        QCOMPARE(context.selectedText, QStringLiteral("hello"));
        QVERIFY(context.hasCursorContext);
        QCOMPARE(context.cursorContext.textBefore, QString());
        QCOMPARE(context.cursorContext.textAfter, QStringLiteral(" world"));
        QVERIFY(!context.sensitiveFocus);
        const Kivi::ScreenNode *message = nodeNamed(context, QStringLiteral("Message"));
        const Kivi::ScreenNode *send = nodeNamed(context, QStringLiteral("Send"));
        const Kivi::ScreenNode *row = nodeNamed(context, QStringLiteral("Inbox"));
        const Kivi::ScreenNode *notes = nodeNamed(context, QStringLiteral("Notes"));
        const Kivi::ScreenNode *single = nodeNamed(context, QStringLiteral("Single"));
        QVERIFY(message);
        QVERIFY(send);
        QVERIFY(row);
        QVERIFY(notes);
        QVERIFY(single);
        QCOMPARE(message->role, QStringLiteral("AXTextField"));
        QVERIFY(message->hasFrame);
        QCOMPARE(message->frame.width, 120.0);
        QVERIFY(message->isFocused);
        QCOMPARE(send->role, QStringLiteral("AXButton"));
        QVERIFY(!send->isFocused);
        QVERIFY(row->hasIsSelected);
        QVERIFY(row->isSelected);
        QCOMPARE(notes->role, QStringLiteral("AXTextArea"));
        QCOMPARE(single->role, QStringLiteral("AXTextField"));
        QVERIFY(!nodeNamed(context, QStringLiteral("File")));
        QVERIFY(!nodeNamed(context, QStringLiteral("HiddenLabel")));
        QCOMPARE(reader->selection(chat, 2000).text, QStringLiteral("hello"));
        QVERIFY(!reader->selection(chat, 2000).sensitive);

        const Kivi::ScreenContext panel =
            reader->screenContext(windowFor(QStringLiteral("panelapp"), QStringLiteral("Panel")), 2000);
        const Kivi::ScreenNode *panelNode = nodeNamed(panel, QStringLiteral("Panel"));
        QVERIFY(panelNode);
        QCOMPARE(panelNode->role, QStringLiteral("AXWindow"));
        QCOMPARE(panelNode->depth, 0);
        QVERIFY(nodeNamed(panel, QStringLiteral("Caption")));

        const Kivi::ScreenContext locked =
            reader->screenContext(windowFor(QStringLiteral("locker"), QStringLiteral("Unlock")), 2000);
        QVERIFY(locked.sensitiveFocus);
        QVERIFY(!locked.hasFocusedField);
        QVERIFY(!Kivi::screenContextJson(locked).value(QStringLiteral("focused_field")).toObject().contains(
            QStringLiteral("value")));
        const QString dumped = QString::fromUtf8(QJsonDocument(Kivi::screenContextJson(locked)).toJson());
        QVERIFY(!dumped.contains(QStringLiteral("secret")));
        QVERIFY(reader->selection(windowFor(QStringLiteral("locker"), QStringLiteral("Unlock")), 2000).sensitive);

        const QString longText(45000, QLatin1Char('y'));
        {
            QMutexLocker locker(&m_bus.tree.mutex);
            Node *field = m_bus.tree.edit(QStringLiteral("/org/a11y/atspi/accessible/message"));
            field->text = longText;
            field->hasSelection = true;
            field->selectionStart = 0;
            field->selectionEnd = 45000;
        }
        const Kivi::ScreenContext capped = reader->screenContext(chat, 2000);
        QCOMPARE(capped.focusedField.value.size(), 2000);
        QCOMPARE(nodeText(capped, QStringLiteral("Message")).size(), 10000);
        QCOMPARE(capped.selectedText.size(), 40000);
        const QJsonObject wire = Kivi::screenContextJson(capped).value(QStringLiteral("focused_field")).toObject();
        QCOMPARE(wire.value(QStringLiteral("value")).toString().size(), 2000);
    }

    void activeWindowAndSessionBus() {
        ScopedEnv bus("AT_SPI_BUS_ADDRESS", m_bus.address.toUtf8());
        auto reader = kivi::desktop::makeAtspiReader();
        const std::optional<FocusedWindow> active = reader->activeWindow(2000);
        QVERIFY(active);
        QCOMPARE(active->appId, QStringLiteral("firefox"));
        QCOMPARE(active->title, QStringLiteral("Chat"));
        QVERIFY(active->pid > 0);
        reader.reset();

        const QByteArray saved = qgetenv("AT_SPI_BUS_ADDRESS");
        qunsetenv("AT_SPI_BUS_ADDRESS");
        ScopedEnv session("DBUS_SESSION_BUS_ADDRESS", m_bus.address.toUtf8());
        auto lookedUp = kivi::desktop::makeAtspiReader();
        const FieldState field = lookedUp->focusedField(windowFor(QStringLiteral("firefox"), QStringLiteral("Chat")), 2000);
        qputenv("AT_SPI_BUS_ADDRESS", saved);
        QVERIFY(field.answered);
        QCOMPARE(field.value, QStringLiteral("hello world"));
    }

    void unreadableFieldHasNoValue() {
        ScopedEnv bus("AT_SPI_BUS_ADDRESS", m_bus.address.toUtf8());
        auto reader = kivi::desktop::makeAtspiReader();
        const auto chat = windowFor(QStringLiteral("firefox"), QStringLiteral("Chat"));
        {
            QMutexLocker locker(&m_bus.tree.mutex);
            Node *message = m_bus.tree.edit(QStringLiteral("/org/a11y/atspi/accessible/message"));
            QVERIFY(message);
            message->failText = true;
            message->hasSelection = true;
            message->selectionStart = 0;
            message->selectionEnd = 5;
        }
        const FieldState field = reader->focusedField(chat, 2000);
        QVERIFY(field.answered);
        QVERIFY(!field.value.has_value());
        QCOMPARE(field.caret, -1);
        QCOMPARE(field.selectionStart, -1);
        QCOMPARE(field.selection, QString());
    }

    void frameUsesExtentArguments() {
        ScopedEnv bus("AT_SPI_BUS_ADDRESS", m_bus.address.toUtf8());
        auto reader = kivi::desktop::makeAtspiReader();
        {
            QMutexLocker locker(&m_bus.tree.mutex);
            m_bus.tree.splitExtents = true;
        }
        const Kivi::ScreenContext context =
            reader->screenContext(windowFor(QStringLiteral("firefox"), QStringLiteral("Chat")), 2000);
        const Kivi::ScreenNode *message = nodeNamed(context, QStringLiteral("Message"));
        QVERIFY(message);
        QVERIFY(message->hasFrame);
        QCOMPARE(message->frame.x, 8.0);
        QCOMPARE(message->frame.y, 16.0);
        QCOMPARE(message->frame.width, 120.0);
        QCOMPARE(message->frame.height, 24.0);
    }

    void selectTextRequiresTheFieldStayFocused() {
        ScopedEnv bus("AT_SPI_BUS_ADDRESS", m_bus.address.toUtf8());
        auto reader = kivi::desktop::makeAtspiReader();
        const auto chat = windowFor(QStringLiteral("firefox"), QStringLiteral("Chat"));
        const FieldState field = reader->focusedField(chat, 2000);
        QVERIFY(field.answered);
        {
            QMutexLocker locker(&m_bus.tree.mutex);
            Node *message = m_bus.tree.edit(QStringLiteral("/org/a11y/atspi/accessible/message"));
            QVERIFY(message);
            message->dropFocusOnText = true;
            m_bus.tree.clearCalls();
        }
        QVERIFY(!reader->selectText(chat, field.id, 1, 3, 2000));
        {
            QMutexLocker locker(&m_bus.tree.mutex);
            QVERIFY(!m_bus.tree.called(QStringLiteral("/org/a11y/atspi/accessible/message"),
                                       QStringLiteral("AddSelection")));
            QVERIFY(m_bus.tree.arguments(QStringLiteral("/org/a11y/atspi/accessible/message"),
                                         QStringLiteral("SetSelection"))
                        .isEmpty());
            QVERIFY(m_bus.tree.arguments(QStringLiteral("/org/a11y/atspi/accessible/message"),
                                         QStringLiteral("SetCaretOffset"))
                        .isEmpty());
        }
    }

    void terminalWindowClassMarksTheField() {
        ScopedEnv bus("AT_SPI_BUS_ADDRESS", m_bus.address.toUtf8());
        auto reader = kivi::desktop::makeAtspiReader();
        {
            QMutexLocker locker(&m_bus.tree.mutex);
            Node *prompt = m_bus.tree.edit(QStringLiteral("/org/a11y/atspi/accessible/prompt"));
            QVERIFY(prompt);
            prompt->role = QStringLiteral("entry");
        }
        const FieldState field =
            reader->focusedField(windowFor(QStringLiteral("kitty"), QStringLiteral("Shell")), 2000);
        QVERIFY(field.answered);
        QVERIFY(field.terminal);
        QCOMPARE(field.wire.value(QStringLiteral("role")).toString(), QStringLiteral("AXTextField"));
    }

    void focusedFieldHonorsEditable() {
        ScopedEnv bus("AT_SPI_BUS_ADDRESS", m_bus.address.toUtf8());
        auto reader = kivi::desktop::makeAtspiReader();
        {
            QMutexLocker locker(&m_bus.tree.mutex);
            Node *message = m_bus.tree.edit(QStringLiteral("/org/a11y/atspi/accessible/message"));
            QVERIFY(message);
            message->states = stateBits({kFocused});
        }
        const FieldState field =
            reader->focusedField(windowFor(QStringLiteral("firefox"), QStringLiteral("Chat")), 2000);
        QVERIFY(field.answered);
        QVERIFY(!field.editable);
    }

    void cursorContextKeepsWholeCharacters() {
        ScopedEnv bus("AT_SPI_BUS_ADDRESS", m_bus.address.toUtf8());
        auto reader = kivi::desktop::makeAtspiReader();
        const QString emoji = QString(QChar(0xD83D)) + QString(QChar(0xDE00));
        QString text = QStringLiteral("A");
        for (int i = 0; i < 800; ++i)
            text += emoji;
        text += QStringLiteral("Z");
        {
            QMutexLocker locker(&m_bus.tree.mutex);
            Node *message = m_bus.tree.edit(QStringLiteral("/org/a11y/atspi/accessible/message"));
            QVERIFY(message);
            message->text = text;
            message->caret = 802;
            message->hasSelection = false;
        }
        const Kivi::ScreenContext context =
            reader->screenContext(windowFor(QStringLiteral("firefox"), QStringLiteral("Chat")), 2000);
        QVERIFY(context.hasCursorContext);
        QVERIFY(!context.cursorContext.textBefore.isEmpty());
        QVERIFY(!context.cursorContext.textBefore.front().isLowSurrogate());
        QVERIFY(!context.cursorContext.textBefore.back().isHighSurrogate());
    }

    void selectTextDoesNotReadASecureField() {
        ScopedEnv bus("AT_SPI_BUS_ADDRESS", m_bus.address.toUtf8());
        auto reader = kivi::desktop::makeAtspiReader();
        const auto locker = windowFor(QStringLiteral("locker"), QStringLiteral("Unlock"));
        const FieldState field = reader->focusedField(locker, 2000);
        QVERIFY(field.answered);
        QVERIFY(field.secure);
        {
            QMutexLocker lockerGuard(&m_bus.tree.mutex);
            m_bus.tree.clearCalls();
        }
        reader->selectText(locker, field.id, 0, 0, 2000);
        {
            QMutexLocker lockerGuard(&m_bus.tree.mutex);
            QVERIFY(!m_bus.tree.called(QStringLiteral("/org/a11y/atspi/accessible/secret"),
                                       QStringLiteral("GetText")));
        }
    }

    void focusedFieldStopsAtScreenBudget() {
        QLocalServer::removeServer(QStringLiteral("/tmp/kivi-a11y-blackhole"));
        QLocalServer server;
        QVERIFY(server.listen(QStringLiteral("/tmp/kivi-a11y-blackhole")));
        ScopedEnv bus("AT_SPI_BUS_ADDRESS", QByteArray("unix:path=") + server.fullServerName().toUtf8());
        auto reader = kivi::desktop::makeAtspiReader();
        QElapsedTimer clock;
        clock.start();
        QVERIFY(!reader->focusedField(std::nullopt, 5000).answered);
        const qint64 elapsed = clock.elapsed();
        server.close();
        QLocalServer::removeServer(QStringLiteral("/tmp/kivi-a11y-blackhole"));
        QThread::msleep(100);
        QVERIFY2(elapsed < 2000, qPrintable(QString::number(elapsed)));
        QVERIFY2(elapsed > 1400, qPrintable(QString::number(elapsed)));
        reader.reset();
    }

    // A compositor title that matches no AT-SPI window name, with a password
    // field focused. Hey Kivi must refuse, and must not send Ctrl+C into it.
    void titleMissOnAPasswordFieldDoesNotCopy() {
        ScopedEnv bus("AT_SPI_BUS_ADDRESS", m_bus.address.toUtf8());
        const auto missed = windowFor(QStringLiteral("firefox"), QStringLiteral("Sign in"));
        {
            QMutexLocker locker(&m_bus.tree.mutex);
            Node *secret = m_bus.tree.edit(QStringLiteral("/org/a11y/atspi/accessible/message"));
            QVERIFY(secret);
            secret->role = QStringLiteral("password text");
            secret->text = QStringLiteral("hunter2");
        }
        auto copies = std::make_shared<std::atomic<int>>(0);
        auto desk = kivi::desktop::Desktop::create([missed, copies] {
            kivi::desktop::Backends parts;
            parts.windows = std::make_unique<HeldWindow>(missed);
            parts.keys = std::make_unique<CountingKeys>(copies);
            parts.reader = kivi::desktop::makeAtspiReader();
            return parts;
        });
        QObject context;
        Selection got;
        bool answered = false;
        desk->selection(missed, &context, [&](const Selection &selection) {
            got = selection;
            answered = true;
        });
        QTRY_VERIFY(answered);
        QVERIFY2(got.sensitive && copies->load() == 0,
                 qPrintable(QStringLiteral("sensitive=%1 copies=%2 text=%3")
                                .arg(got.sensitive)
                                .arg(copies->load())
                                .arg(got.text)));
    }

    // Pid matches the focused app, its AT-SPI title does not, and a later app
    // matches the class and the title. Sensitivity must stay on the password.
    void titleMissDoesNotAdoptAnotherApp() {
        ScopedEnv bus("AT_SPI_BUS_ADDRESS", m_bus.address.toUtf8());
        auto reader = kivi::desktop::makeAtspiReader();
        FocusedWindow window;
        window.appId = QStringLiteral("firefox");
        window.title = QStringLiteral("Sign in");
        window.pid = QCoreApplication::applicationPid();
        {
            QMutexLocker locker(&m_bus.tree.mutex);
            Node *app = m_bus.tree.edit(QStringLiteral("/org/a11y/atspi/accessible/firefox"));
            Node *frame = m_bus.tree.edit(QStringLiteral("/org/a11y/atspi/accessible/chat"));
            Node *secret = m_bus.tree.edit(QStringLiteral("/org/a11y/atspi/accessible/message"));
            Node *other = m_bus.tree.edit(QStringLiteral("/org/a11y/atspi/accessible/writer"));
            Node *otherFrame = m_bus.tree.edit(QStringLiteral("/org/a11y/atspi/accessible/draft"));
            Node *otherField = m_bus.tree.edit(QStringLiteral("/org/a11y/atspi/accessible/blank"));
            QVERIFY(app && frame && secret && other && otherFrame && otherField);
            app->name = QStringLiteral("Navigator");
            frame->name = QStringLiteral("Inbox");
            secret->role = QStringLiteral("password text");
            other->name = QStringLiteral("firefox");
            otherFrame->name = QStringLiteral("Sign in");
            otherField->states = stateBits({kFocused, kEditable});
            otherField->text = QStringLiteral("wrong app");
        }
        const auto focus = reader->sensitivity(window, 2000);
        const Kivi::ScreenContext context = reader->screenContext(window, 2000);
        {
            QMutexLocker locker(&m_bus.tree.mutex);
            QVERIFY2(m_bus.tree.called(QStringLiteral("/org/a11y/atspi/accessible/firefox"),
                                       QStringLiteral("GetChildren")),
                     "the pid-matched app was not opened");
        }
        QVERIFY2(focus == Kivi::SensitiveFocus::Sensitive && context.sensitiveFocus,
                 qPrintable(QStringLiteral("focus=%1 sensitiveFlag=%2 value=%3")
                                .arg(int(focus))
                                .arg(context.sensitiveFocus)
                                .arg(context.hasFocusedField ? context.focusedField.value : QStringLiteral("<none>"))));
    }

    // No compositor window. Screen context must stay empty. Selection may still
    // read the AT-SPI active app.
    void noWindowDoesNotReadTheActiveApp() {
        ScopedEnv bus("AT_SPI_BUS_ADDRESS", m_bus.address.toUtf8());
        auto reader = kivi::desktop::makeAtspiReader();
        {
            QMutexLocker locker(&m_bus.tree.mutex);
            Node *message = m_bus.tree.edit(QStringLiteral("/org/a11y/atspi/accessible/message"));
            QVERIFY(message);
            message->hasSelection = true;
            message->selectionStart = 0;
            message->selectionEnd = 5;
        }
        const Kivi::ScreenContext context = reader->screenContext(std::nullopt, 2000);
        const Selection selected = reader->selection(std::nullopt, 2000);
        QVERIFY2(context.screenNodes.isEmpty() && context.selectedText.isEmpty() && !context.hasFocusedField,
                 qPrintable(QStringLiteral("nodes=%1 selected=%2 field=%3")
                                .arg(context.screenNodes.size())
                                .arg(context.selectedText)
                                .arg(context.hasFocusedField ? context.focusedField.value : QStringLiteral("<none>"))));
        QCOMPARE(selected.text, QStringLiteral("hello"));
    }

    void screenJsonUsesTheCompositorClass() {
        ScopedEnv bus("AT_SPI_BUS_ADDRESS", m_bus.address.toUtf8());
        auto reader = kivi::desktop::makeAtspiReader();
        {
            QMutexLocker locker(&m_bus.tree.mutex);
            Node *app = m_bus.tree.edit(QStringLiteral("/org/a11y/atspi/accessible/firefox"));
            QVERIFY(app);
            app->name = QStringLiteral("Firefox Web Content");
        }
        const Kivi::ScreenContext context =
            reader->screenContext(windowFor(QStringLiteral("firefox"), QStringLiteral("Chat")), 2000);
        const QJsonObject json = Kivi::screenContextJson(context);
        QString appName;
        for (const QJsonValue &value : json.value(QStringLiteral("screen_nodes")).toArray()) {
            const QString name = value.toObject().value(QStringLiteral("app_name")).toString();
            if (!name.isEmpty()) {
                appName = name;
                break;
            }
        }
        QCOMPARE(appName, QStringLiteral("firefox"));
        QCOMPARE(json.value(QStringLiteral("focused_field")).toObject().value(QStringLiteral("app_localized_name")).toString(),
                 QStringLiteral("firefox"));
    }

    void terminalRoleIsPassedThrough() {
        ScopedEnv bus("AT_SPI_BUS_ADDRESS", m_bus.address.toUtf8());
        auto reader = kivi::desktop::makeAtspiReader();
        const Kivi::ScreenContext context =
            reader->screenContext(windowFor(QStringLiteral("kitty"), QStringLiteral("Shell")), 2000);
        const Kivi::ScreenNode *prompt = nodeNamed(context, QStringLiteral("Prompt"));
        QVERIFY(prompt);
        QCOMPARE(prompt->role, QStringLiteral("terminal"));
        QCOMPARE(context.focusedField.role, QStringLiteral("terminal"));
    }

private:
    PrivateBus m_bus;
};

QTEST_GUILESS_MAIN(DesktopA11yTests)
#include "desktop_a11y_tests.moc"
