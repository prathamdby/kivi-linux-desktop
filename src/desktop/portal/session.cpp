#include "desktop/portal/session.h"

#include "core/paths.h"
#include "core/timings.h"
#include "desktop/loop.h"
#include "desktop/portal/request.h"
#include "desktop/portal/restore_token.h"
#include "desktop/session.h"

#include <QDBusArgument>
#include <QDBusPendingCall>
#include <QElapsedTimer>

namespace kivi::desktop::portal {

namespace {

constexpr uint kKeyboard = 1;
constexpr uint kUntilRevoked = 2;

QStringList stringList(const QVariant &value) {
    if (value.metaType() != QMetaType::fromType<QDBusArgument>())
        return value.toStringList();
    // GNOME's portal wraps the list in a structure.
    const auto argument = value.value<QDBusArgument>();
    QStringList list;
    if (argument.currentType() == QDBusArgument::StructureType) {
        argument.beginStructure();
        argument >> list;
        argument.endStructure();
    } else {
        argument >> list;
    }
    return list;
}

QDBusMessage closeCall(const QString &path) {
    return QDBusMessage::createMethodCall(QLatin1String(kService), path,
                                          QStringLiteral("org.freedesktop.portal.Session"), QStringLiteral("Close"));
}

} // namespace

Session::Session(bool wantClipboard, uint version, PortalTimings timings)
    : m_wantClipboard(wantClipboard), m_version(version), m_timings(timings) {
    m_idle.setSingleShot(true);
    m_idle.setInterval(m_timings.idle);
    connect(&m_idle, &QTimer::timeout, this, &Session::closeIfIdle);
    bus().connect(QLatin1String(kService), QLatin1String(kPath), QLatin1String(kClipboard),
                  QStringLiteral("SelectionOwnerChanged"), this, SLOT(ownerChanged(QDBusObjectPath, QVariantMap)));
    bus().connect(QLatin1String(kService), QLatin1String(kPath), QLatin1String(kClipboard),
                  QStringLiteral("SelectionTransfer"), this, SLOT(transfer(QDBusObjectPath, QString, uint)));
}

Session::~Session() {
    close();
}

bool Session::ensure() {
    if (active()) {
        used();
        return true;
    }
    if (m_refused || m_starting)
        return false;
    m_starting = true;
    const bool started = start();
    m_starting = false;
    if (started)
        used();
    return started;
}

bool Session::start() {
    const QString remoteDesktop = QLatin1String(kRemoteDesktop);
    const auto created = call(remoteDesktop, QStringLiteral("CreateSession"), {},
                              {{QStringLiteral("session_handle_token"), token()}}, Kivi::kTimings.desktop.portalStep);
    if (!created || !created->granted)
        return false;
    const QVariant handle = created->results.value(QStringLiteral("session_handle"));
    const QString path = handle.metaType() == QMetaType::fromType<QDBusObjectPath>()
                             ? handle.value<QDBusObjectPath>().path()
                             : handle.toString();
    if (path.isEmpty())
        return false;
    const QVariant object = QVariant::fromValue(QDBusObjectPath(path));

    QVariantMap devices{{QStringLiteral("types"), kKeyboard}};
    bool remembered = false;
    if (m_version >= 2) {
        devices.insert(QStringLiteral("persist_mode"), kUntilRevoked);
        if (const QString saved = savedRestoreToken(); !saved.isEmpty()) {
            devices.insert(QStringLiteral("restore_token"), saved);
            remembered = true;
        }
    }
    const auto selected = call(remoteDesktop, QStringLiteral("SelectDevices"), {object}, devices,
                               Kivi::kTimings.desktop.portalStep);
    if (!selected || !selected->granted) {
        bus().asyncCall(closeCall(path));
        return false;
    }
    if (m_wantClipboard)
        invoke(QLatin1String(kClipboard), QStringLiteral("RequestClipboard"), {object, QVariantMap{}});

    m_path = path;
    bus().connect(QLatin1String(kService), m_path, QStringLiteral("org.freedesktop.portal.Session"),
                  QStringLiteral("Closed"), this, SLOT(closed()));
    QElapsedTimer asked;
    asked.start();
    const auto started = call(remoteDesktop, QStringLiteral("Start"), {object, QString()}, {},
                              m_timings.dialog);
    if (!started || !started->granted
        || !(started->results.value(QStringLiteral("devices")).toUInt() & kKeyboard)) {
        m_refused = true;
        close();
        return false;
    }
    const bool prompted = !remembered || asked.elapsed() >= m_timings.silentStart;
    m_clipboardEnabled = m_wantClipboard && started->results.value(QStringLiteral("clipboard_enabled")).toBool();
    m_restorable = saveRestoreToken(started->results.value(QStringLiteral("restore_token")).toString());
    if (m_clipboardEnabled)
        serveFor(Kivi::kTimings.desktop.portalOwner);
    // The dialog took the focus; typing now would land nowhere.
    if (prompted)
        serveFor(m_timings.focusSettle);
    return active();
}

void Session::close() {
    m_idle.stop();
    if (!active())
        return;
    bus().asyncCall(closeCall(m_path));
    forget();
}

// KDE announces every session, and without a saved grant a new one would ask
// again, so both keep theirs. Closing also drops what Kivi put on the clipboard.
void Session::closeIfIdle() {
    if (!m_restorable || currentSession().kde() || (holdsClipboard && holdsClipboard()))
        return;
    close();
}

void Session::forget() {
    if (!m_path.isEmpty())
        bus().disconnect(QLatin1String(kService), m_path, QStringLiteral("org.freedesktop.portal.Session"),
                         QStringLiteral("Closed"), this, SLOT(closed()));
    m_path.clear();
    m_clipboardEnabled = false;
    if (onClosed)
        onClosed();
}

void Session::closed() {
    m_idle.stop();
    forget();
}

void Session::ownerChanged(const QDBusObjectPath &session, const QVariantMap &options) {
    if (session.path() == m_path && onOwner)
        onOwner(stringList(options.value(QStringLiteral("mime_types"))),
                options.value(QStringLiteral("session_is_owner")).toBool());
}

void Session::transfer(const QDBusObjectPath &session, const QString &mime, uint serial) {
    if (session.path() == m_path && onTransfer)
        onTransfer(mime, serial);
}

} // namespace kivi::desktop::portal
