#include "support/portal_rig.h"

#include "core/types.h"
#include "desktop/portal/keycodes.h"
#include "desktop/targets.h"

#include <QApplication>
#include <QTest>

#include <linux/input-event-codes.h>
#include <sys/stat.h>
#include <xkbcommon/xkbcommon-keysyms.h>

using namespace Qt::StringLiterals;

static_assert(KEY_LEFTCTRL == 29);
static_assert(KEY_LEFTSHIFT == 42);
static_assert(KEY_C == 46);
static_assert(KEY_V == 47);
static_assert(KEY_ENTER == 28);
static_assert(KEY_DOT == 52);

namespace {

const char *kRefused = "Kivi isn't allowed to control the keyboard, so it can't paste.";

class Umask {
public:
    explicit Umask(mode_t mode) : previous(umask(mode)) {}
    ~Umask() { umask(previous); }
    mode_t previous;
};

// KDE's own service, which says which layout is typing.
class KdeLayouts : public QObject {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.kde.KeyboardLayouts")

public:
    uint active = 0;

public slots:
    uint getLayout() { return active; }
};

class PortalPasteTests : public QObject {
    Q_OBJECT

private slots:
    void initTestCase() {
        QString error;
        QVERIFY2(rig.start(&error), qPrintable(error));
    }
    void cleanupTestCase() { rig.stop(); }
    void init() {
        qunsetenv("XDG_CURRENT_DESKTOP");
        QVERIFY(support::waitUntil([this] { return rig.portal.readersDone(); },
                                   Kivi::kTimings.desktop.ownClipboardWrite));
        QVERIFY(rig.portal.prepare());
    }

    void registersBeforeAnyOtherCall();
    void startsKeyboardSession();
    void acceptsObjectPathSession();
    void versionOneDoesNotAskToPersist();
    void missingPortalHasNoBackends();
    void savesRestoreTokenOwnerOnlyAndReusesIt();
    void doesNotAskAgainAfterRefusal();
    void doesNotAskAgainAfterTimeout();
    void pasteDoesNotOpenTheDialog();
    void sendsKeycodesInOrderAndReleasesAfterFailure();
    void keycodesFollowTheCompositorLayout();
    void ctrlComesFromTheKeymap();
    void layoutsThatDisagreeGoByKeysymOnGnome();
    void layoutsThatDisagreeAskKdeWhichIsActive();
    void typingWaitsForFocusAfterTheDialog();

private:
    support::PortalRig rig;
};

void PortalPasteTests::registersBeforeAnyOtherCall() {
    auto backends = rig.openBackends();
    QVERIFY(backends.keys);
    QVERIFY(backends.clipboard);
    QVERIFY2(!rig.portal.calls.isEmpty(), "the portal was never called");
    const support::FakePortal::Call &first = rig.portal.calls.first();
    QCOMPARE(first.interface, support::kRegistry);
    QCOMPARE(first.member, u"Register"_s);
    QCOMPARE(first.signature, u"sa{sv}"_s);
    QCOMPARE(first.arguments.value(0).toString(), QString::fromLatin1(kivi::desktop::kAppId));
    QCOMPARE(rig.portal.callAt(u"Get"_s).interface, support::kProperties);
    QCOMPARE(rig.portal.callAt(u"Get"_s).signature, u"ss"_s);
    QCOMPARE(rig.portal.callAt(u"Get"_s).arguments.value(0).toString(), support::kRemoteDesktop);
    QVERIFY(rig.portal.calls.at(1).member == u"Get"_s);
    QCOMPARE(rig.portal.count(u"CreateSession"_s), 0);
}

void PortalPasteTests::startsKeyboardSession() {
    auto backends = rig.openBackends();
    QVERIFY(backends.keys->ready(nullptr));
    QCOMPARE(rig.portal.callAt(u"CreateSession"_s).signature, u"a{sv}"_s);
    const QVariantMap created = support::mapAt(rig.portal.callAt(u"CreateSession"_s).arguments, 0);
    QVERIFY(!created.value(u"handle_token"_s).toString().isEmpty());
    QVERIFY(!created.value(u"session_handle_token"_s).toString().isEmpty());
    const QString sessionToken = created.value(u"session_handle_token"_s).toString();
    QVERIFY(rig.portal.sessionPath.endsWith(QLatin1Char('/') + sessionToken));
    const QStringList sessionParts = rig.portal.sessionPath.split(QLatin1Char('/'));
    QVERIFY(sessionParts.size() >= 2);
    QVERIFY(!sessionParts.at(sessionParts.size() - 2).contains(QLatin1Char(':')));
    QVERIFY(!sessionParts.at(sessionParts.size() - 2).contains(QLatin1Char('.')));

    const support::FakePortal::Call selected = rig.portal.callAt(u"SelectDevices"_s);
    QCOMPARE(selected.signature, u"oa{sv}"_s);
    QCOMPARE(support::pathOf(selected.arguments.value(0)), rig.portal.sessionPath);
    const QVariantMap devices = support::mapAt(selected.arguments, 1);
    QCOMPARE(devices.value(u"types"_s).toUInt(), support::kKeyboardDevice);
    QCOMPARE(devices.value(u"persist_mode"_s).toUInt(), support::kPersistUntilRevoked);
    QVERIFY(!devices.contains(u"restore_token"_s));

    int clipboardAt = -1;
    int startAt = -1;
    for (int i = 0; i < rig.portal.calls.size(); ++i) {
        if (clipboardAt < 0 && rig.portal.calls.at(i).member == u"RequestClipboard"_s)
            clipboardAt = i;
        if (startAt < 0 && rig.portal.calls.at(i).member == u"Start"_s)
            startAt = i;
    }
    QVERIFY(clipboardAt >= 0);
    QVERIFY(startAt > clipboardAt);
    QCOMPARE(rig.portal.callAt(u"RequestClipboard"_s).signature, u"oa{sv}"_s);
    QVERIFY(support::mapAt(rig.portal.callAt(u"RequestClipboard"_s).arguments, 1).isEmpty());

    const support::FakePortal::Call started = rig.portal.callAt(u"Start"_s);
    QCOMPARE(started.signature, u"osa{sv}"_s);
    QCOMPARE(started.arguments.value(1).toString(), QString());
    QCOMPARE(support::pathOf(started.arguments.value(0)), rig.portal.sessionPath);
}

void PortalPasteTests::acceptsObjectPathSession() {
    rig.portal.sessionHandleIsObjectPath = true;
    rig.portal.calls.clear();
    auto backends = rig.openBackends(false);
    QVERIFY(backends.keys->ready(nullptr));
    QCOMPARE(rig.portal.count(u"RequestClipboard"_s), 0);
    QCOMPARE(rig.portal.callAt(u"SelectDevices"_s).signature, u"oa{sv}"_s);
}

void PortalPasteTests::versionOneDoesNotAskToPersist() {
    QDir().mkpath(KiviPaths::dataDir());
    QFile seeded(support::tokenFile());
    QVERIFY(seeded.open(QIODevice::WriteOnly));
    QVERIFY(seeded.write("already-saved") == 13);
    seeded.close();
    rig.portal.remoteDesktopVersion = 1;
    auto backends = rig.openBackends();
    QVERIFY(backends.keys->ready(nullptr));
    const QVariantMap devices = support::mapAt(rig.portal.callAt(u"SelectDevices"_s).arguments, 1);
    QCOMPARE(devices.value(u"types"_s).toUInt(), support::kKeyboardDevice);
    QVERIFY(!devices.contains(u"persist_mode"_s));
    QVERIFY(!devices.contains(u"restore_token"_s));
}

void PortalPasteTests::missingPortalHasNoBackends() {
    rig.portal.offerRemoteDesktop = false;
    auto backends = rig.openBackends();
    QVERIFY(!backends.keys);
    QVERIFY(!backends.clipboard);
    QCOMPARE(rig.portal.count(u"CreateSession"_s), 0);
}

void PortalPasteTests::savesRestoreTokenOwnerOnlyAndReusesIt() {
    const Umask loose(022);
    auto backends = rig.openBackends();
    rig.portal.restoreToken = u"token-1"_s;
    QVERIFY(backends.keys->ready(nullptr));
    QVERIFY2(support::tokenFile().startsWith(qEnvironmentVariable("XDG_DATA_HOME") + QLatin1Char('/')),
             qPrintable(support::tokenFile()));
    QVERIFY(!support::tokenFile().startsWith(QDir::homePath() + u"/.local"_s));
    struct stat status {};
    QVERIFY(stat(support::tokenFile().toUtf8().constData(), &status) == 0);
    QCOMPARE(status.st_mode & 0777, mode_t(0600));
    QFile saved(support::tokenFile());
    QVERIFY(saved.open(QIODevice::ReadOnly));
    QCOMPARE(QString::fromUtf8(saved.readAll()), u"token-1"_s);
    saved.close();
    backends = {};

    rig.portal.restoreToken = u"token-2"_s;
    rig.portal.calls.clear();
    backends = rig.openBackends();
    QVERIFY(backends.keys->ready(nullptr));
    const QVariantMap devices = support::mapAt(rig.portal.callAt(u"SelectDevices"_s).arguments, 1);
    QCOMPARE(devices.value(u"restore_token"_s).toString(), u"token-1"_s);
    QVERIFY(saved.open(QIODevice::ReadOnly));
    QCOMPARE(QString::fromUtf8(saved.readAll()), u"token-2"_s);
}

void PortalPasteTests::doesNotAskAgainAfterRefusal() {
    auto backends = rig.openBackends();
    rig.portal.startResponse = 1;
    Message why;
    QVERIFY(!backends.keys->ready(&why));
    QCOMPARE(why.source, kRefused);
    QCOMPARE(rig.portal.count(u"CreateSession"_s), 1);
    why = {};
    QVERIFY(!backends.keys->available(&why));
    QCOMPARE(why.source, kRefused);
    QCOMPARE(rig.portal.count(u"CreateSession"_s), 1);
    QVERIFY(!backends.keys->ready(nullptr));
    QCOMPARE(rig.portal.count(u"CreateSession"_s), 1);

    rig.portal.startResponse = 0;
    rig.portal.devices = 0;
    backends.keys->requestAccess();
    QCOMPARE(rig.portal.count(u"CreateSession"_s), 2);
    QVERIFY(!backends.keys->available(nullptr));
    QCOMPARE(rig.portal.count(u"CreateSession"_s), 2);

    rig.portal.devices = support::kKeyboardDevice;
    backends.keys->requestAccess();
    QVERIFY(backends.keys->ready(nullptr));
    QCOMPARE(rig.portal.count(u"CreateSession"_s), 3);
}

void PortalPasteTests::doesNotAskAgainAfterTimeout() {
    auto backends = rig.openBackends();
    rig.portal.startResponse = -1;
    QElapsedTimer clock;
    clock.start();
    Message why;
    QVERIFY(!backends.keys->ready(&why));
    QVERIFY2(clock.elapsed() >= support::kPortalDialogMs,
             qPrintable(QString::number(clock.elapsed())));
    QCOMPARE(why.source, kRefused);
    QCOMPARE(rig.portal.count(u"CreateSession"_s), 1);
    const auto closed = [this] {
        bool closedRequest = false;
        bool closedSession = false;
        for (const support::FakePortal::Call &call : rig.portal.calls) {
            if (call.member != u"Close"_s)
                continue;
            closedRequest = closedRequest || call.path.contains(u"/request/"_s);
            closedSession = closedSession || call.path.contains(u"/session/"_s);
        }
        return closedRequest && closedSession;
    };
    QTRY_VERIFY_WITH_TIMEOUT(closed(), Kivi::kTimings.desktop.pasteSettleMax);
    QVERIFY(!backends.keys->available(&why));
    QVERIFY(!backends.keys->ready(nullptr));
    QCOMPARE(rig.portal.count(u"CreateSession"_s), 1);

    rig.portal.startResponse = 0;
    backends.keys->requestAccess();
    QVERIFY(backends.keys->ready(nullptr));
    QCOMPARE(rig.portal.count(u"CreateSession"_s), 2);
}

void PortalPasteTests::pasteDoesNotOpenTheDialog() {
    auto backends = rig.openBackends();
    const FocusedWindow window;
    QVERIFY(!backends.keys->paste(std::nullopt, false));
    QVERIFY(!backends.keys->copy(window, true));
    QVERIFY(!backends.keys->pressReturn(window));
    QCOMPARE(rig.portal.count(u"CreateSession"_s), 0);
    QCOMPARE(rig.portal.count(u"NotifyKeyboardKeycode"_s), 0);
}

void PortalPasteTests::sendsKeycodesInOrderAndReleasesAfterFailure() {
    rig.useLayout("us");
    auto backends = rig.openBackends();
    QVERIFY(backends.keys->ready(nullptr));
    rig.portal.calls.clear();
    const FocusedWindow window;
    QVERIFY(backends.keys->paste(std::nullopt, false));
    QVERIFY(backends.keys->paste(std::nullopt, true));
    QVERIFY(backends.keys->copy(window, false));
    QVERIFY(backends.keys->pressReturn(window));

    QList<QPair<int, uint>> sent;
    for (const support::FakePortal::Call &call : rig.portal.calls) {
        if (call.member != u"NotifyKeyboardKeycode"_s)
            continue;
        QCOMPARE(call.signature, u"oa{sv}iu"_s);
        sent.append({call.arguments.value(2).toInt(), call.arguments.value(3).toUInt()});
    }
    const QList<QPair<int, uint>> expected{{KEY_LEFTCTRL, 1}, {KEY_V, 1},        {KEY_V, 0},
                                           {KEY_LEFTCTRL, 0}, {KEY_LEFTCTRL, 1}, {KEY_LEFTSHIFT, 1},
                                           {KEY_V, 1},        {KEY_V, 0},        {KEY_LEFTSHIFT, 0},
                                           {KEY_LEFTCTRL, 0}, {KEY_LEFTCTRL, 1}, {KEY_C, 1},
                                           {KEY_C, 0},        {KEY_LEFTCTRL, 0}, {KEY_ENTER, 1},
                                           {KEY_ENTER, 0}};
    QCOMPARE(sent, expected);

    rig.portal.failNotify = rig.portal.count(u"NotifyKeyboardKeycode"_s) + 1;
    QVERIFY(!backends.keys->paste(std::nullopt, false));
    sent.clear();
    int seen = 0;
    for (const support::FakePortal::Call &call : rig.portal.calls) {
        if (call.member != u"NotifyKeyboardKeycode"_s)
            continue;
        if (seen++ < rig.portal.failNotify - 1)
            continue;
        sent.append({call.arguments.value(2).toInt(), call.arguments.value(3).toUInt()});
    }
    const QList<QPair<int, uint>> released{{KEY_LEFTCTRL, 1}, {KEY_V, 1}, {KEY_V, 0}, {KEY_LEFTCTRL, 0}};
    QCOMPARE(sent, released);
}

void PortalPasteTests::keycodesFollowTheCompositorLayout() {
    QVERIFY(!kivi::desktop::portal::keycodeFor({}, XKB_KEY_v));
    rig.useLayout("us");
    QCOMPARE(kivi::desktop::portal::keycodeFor(rig.keymap, XKB_KEY_v).value_or(-1), KEY_V);

    rig.useLayout("ru,us");
    QCOMPARE(kivi::desktop::portal::keycodeFor(rig.keymap, XKB_KEY_v).value_or(-1), KEY_V);

    rig.useLayout("us", "dvorak");
    QCOMPARE(kivi::desktop::portal::keycodeFor(rig.keymap, XKB_KEY_v).value_or(-1), KEY_DOT);

    rig.useLayout("ru");
    QVERIFY(!kivi::desktop::portal::keycodeFor(rig.keymap, XKB_KEY_v));

    auto backends = rig.openBackends();
    QVERIFY(backends.keys->ready(nullptr));
    qputenv("XDG_CURRENT_DESKTOP", "GNOME");
    rig.portal.calls.clear();
    QVERIFY(backends.keys->paste(std::nullopt, false));
    QCOMPARE(rig.portal.callAt(u"NotifyKeyboardKeycode"_s, 1).arguments.value(2).toInt(), KEY_V);

    qputenv("XDG_CURRENT_DESKTOP", "KDE");
    rig.portal.calls.clear();
    QVERIFY(!backends.keys->paste(std::nullopt, false));
    QCOMPARE(rig.portal.count(u"NotifyKeyboardKeycode"_s), 0);
    qunsetenv("XDG_CURRENT_DESKTOP");
    rig.useLayout("us");
}

// The keys sent, as pressed or let go.
QList<QPair<int, uint>> keysSent(const support::FakePortal &portal, const QString &method) {
    QList<QPair<int, uint>> sent;
    for (const support::FakePortal::Call &call : portal.calls) {
        if (call.member == method)
            sent.append({call.arguments.value(2).toInt(), call.arguments.value(3).toUInt()});
    }
    return sent;
}

void PortalPasteTests::ctrlComesFromTheKeymap() {
    rig.useLayout("us", "", "ctrl:swapcaps");
    auto backends = rig.openBackends();
    QVERIFY(backends.keys->ready(nullptr));
    rig.portal.calls.clear();
    QVERIFY(backends.keys->paste(std::nullopt, false));
    const QList<QPair<int, uint>> expected{{KEY_CAPSLOCK, 1}, {KEY_V, 1}, {KEY_V, 0}, {KEY_CAPSLOCK, 0}};
    QCOMPARE(keysSent(rig.portal, u"NotifyKeyboardKeycode"_s), expected);
    rig.useLayout("us");
}

void PortalPasteTests::layoutsThatDisagreeGoByKeysymOnGnome() {
    rig.useLayout("us,us", ",dvorak");
    qputenv("XDG_CURRENT_DESKTOP", "GNOME");
    auto backends = rig.openBackends();
    QVERIFY(backends.keys->ready(nullptr));
    rig.portal.calls.clear();
    QVERIFY(backends.keys->paste(std::nullopt, false));
    const QList<QPair<int, uint>> expected{
        {XKB_KEY_Control_L, 1}, {XKB_KEY_v, 1}, {XKB_KEY_v, 0}, {XKB_KEY_Control_L, 0}};
    QCOMPARE(keysSent(rig.portal, u"NotifyKeyboardKeysym"_s), expected);
    QCOMPARE(rig.portal.count(u"NotifyKeyboardKeycode"_s), 0);
    rig.useLayout("us");
}

void PortalPasteTests::layoutsThatDisagreeAskKdeWhichIsActive() {
    rig.useLayout("us,us", ",dvorak");
    qputenv("XDG_CURRENT_DESKTOP", "KDE");
    auto backends = rig.openBackends();
    QVERIFY(backends.keys->ready(nullptr));
    rig.portal.calls.clear();
    // Nothing to ask: typing blind could type another letter.
    QVERIFY(!backends.keys->paste(std::nullopt, false));
    QVERIFY(keysSent(rig.portal, u"NotifyKeyboardKeycode"_s).isEmpty());

    KdeLayouts layouts;
    layouts.active = 1;
    QDBusConnection bus = QDBusConnection::sessionBus();
    QVERIFY(bus.registerService(u"org.kde.keyboard"_s));
    QVERIFY(bus.registerObject(u"/Layouts"_s, &layouts, QDBusConnection::ExportAllSlots));
    QVERIFY(backends.keys->paste(std::nullopt, false));
    QCOMPARE(keysSent(rig.portal, u"NotifyKeyboardKeycode"_s).value(1).first, KEY_DOT);
    bus.unregisterObject(u"/Layouts"_s);
    bus.unregisterService(u"org.kde.keyboard"_s);
    rig.useLayout("us");
}

void PortalPasteTests::typingWaitsForFocusAfterTheDialog() {
    constexpr int kSettle = 700;
    const auto open = [this] {
        return kivi::desktop::makePortalBackends([this] { return rig.keymap; }, false,
                                                 {support::kPortalDialogMs, support::kPortalIdleMs, 500, kSettle});
    };
    QFile::remove(support::tokenFile());
    rig.portal.restoreToken = u"remembered"_s;
    QElapsedTimer clock;
    clock.start();
    auto first = open();
    QVERIFY(first.keys->ready(nullptr));
    QVERIFY2(clock.elapsed() >= kSettle, qPrintable(QString::number(clock.elapsed())));
    first = {};
    // A remembered grant shows no dialog, so there is no focus to wait for.
    clock.restart();
    auto second = open();
    QVERIFY(second.keys->ready(nullptr));
    QVERIFY2(clock.elapsed() < kSettle, qPrintable(QString::number(clock.elapsed())));
}

} // namespace

int main(int argc, char **argv) {
    QTemporaryDir home;
    if (!support::preparePrivateHome(home))
        return 2;
    QApplication app(argc, argv);
    support::nameTheApplication();
    PortalPasteTests tests;
    return QTest::qExec(&tests, argc, argv);
}

#include "desktop_portal_tests.moc"
