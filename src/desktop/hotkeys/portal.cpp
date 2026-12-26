#include "desktop/hotkeys/hotkeys.h"
#include "desktop/hotkeys/status.h"

#include "core/timings.h"
#include "desktop/portal/request.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QPointer>
#include <QTimer>

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMetaType>
#include <QDBusObjectPath>
#include <QDBusVariant>

using namespace Qt::StringLiterals;

namespace kivi::desktop {

struct ShortcutSpec {
    QString id;
    QVariantMap fields;
};

QDBusArgument &operator<<(QDBusArgument &argument, const ShortcutSpec &shortcut) {
    argument.beginStructure();
    argument << shortcut.id << shortcut.fields;
    argument.endStructure();
    return argument;
}

const QDBusArgument &operator>>(const QDBusArgument &argument, ShortcutSpec &shortcut) {
    argument.beginStructure();
    argument >> shortcut.id >> shortcut.fields;
    argument.endStructure();
    return argument;
}

namespace {

const QString kInterface = u"org.freedesktop.portal.GlobalShortcuts"_s;
const QString kSessionInterface = u"org.freedesktop.portal.Session"_s;
const QString kShortcutId = u"dictation"_s;
const QString kTrigger = u"CTRL+ALT+space"_s;
const char *kNoKey = QT_TRANSLATE_NOOP("Kivi", "The desktop gave this shortcut no key. Choose another, or ask again.");
const char *kClosed = QT_TRANSLATE_NOOP("Kivi", "The desktop closed the shortcut. Ask again.");
const char *kConfirm = QT_TRANSLATE_NOOP("Kivi", "Confirm the dictation shortcut.");
const char *kAllow = QT_TRANSLATE_NOOP("Kivi", "Allow the dictation shortcut, or ask again.");
const char *kMissing = QT_TRANSLATE_NOOP("Kivi", "This desktop has no global shortcut portal. Bind a shortcut "
                                                 "that runs kivi --dictation toggle.");
const char *kFailed = QT_TRANSLATE_NOOP("Kivi", "Kivi could not register its shortcut.");

QString pathOf(const QVariant &value) {
    if (value.userType() == qMetaTypeId<QDBusObjectPath>())
        return value.value<QDBusObjectPath>().path();
    if (value.userType() == qMetaTypeId<QDBusVariant>())
        return pathOf(value.value<QDBusVariant>().variant());
    return value.toString();
}

QString triggerOf(const QVariantMap &results) {
    QVariant value = results.value(u"shortcuts"_s);
    if (value.userType() == qMetaTypeId<QDBusVariant>())
        value = value.value<QDBusVariant>().variant();
    if (value.userType() != qMetaTypeId<QDBusArgument>())
        return {};
    QDBusArgument argument = value.value<QDBusArgument>();
    if (argument.currentType() != QDBusArgument::ArrayType)
        return {};
    QString trigger;
    argument.beginArray();
    while (!argument.atEnd()) {
        ShortcutSpec shortcut;
        argument >> shortcut;
        if (shortcut.id == kShortcutId)
            trigger = shortcut.fields.value(u"trigger_description"_s).toString();
    }
    argument.endArray();
    return trigger;
}

// A modifier released first leaves no deactivation, so only a press the desktop
// keeps repeating expires. A single press stays down.
enum class Hold { Up, Down, Repeating };

class PortalHotkeys : public Hotkeys {
    Q_OBJECT
public:
    PortalHotkeys() {
        m_expire.setSingleShot(true);
        connect(&m_expire, &QTimer::timeout, this, [this] {
            if (m_hold == Hold::Repeating)
                noteRelease();
        });
        qDBusRegisterMetaType<ShortcutSpec>();
        qDBusRegisterMetaType<QList<ShortcutSpec>>();
        if (!listenDesktop()) {
            m_status = line(false, kFailed);
            return;
        }
        bind();
    }

    bool held() const override { return m_hold != Hold::Up; }
    DesktopStatus status() const override { return m_status; }

    void requestAccess() override {
        if (m_status.ok || m_request)
            return;
        bind();
        emit statusChanged();
    }

private slots:
    void activated(const QDBusObjectPath &session, const QString &id, qulonglong, const QVariantMap &) {
        if (session.path() == m_session && id == kShortcutId)
            notePress();
    }

    void deactivated(const QDBusObjectPath &session, const QString &id, qulonglong, const QVariantMap &) {
        if (session.path() == m_session && id == kShortcutId)
            noteRelease();
    }

    void shortcutsChanged(const QDBusObjectPath &session, const QList<ShortcutSpec> &shortcuts) {
        if (session.path() != m_session)
            return;
        QString trigger;
        for (const ShortcutSpec &shortcut : shortcuts) {
            if (shortcut.id == kShortcutId)
                trigger = shortcut.fields.value(u"trigger_description"_s).toString();
        }
        showTrigger(trigger);
        emit statusChanged();
    }

    void sessionClosed(const QVariantMap &) {
        if (m_session.isEmpty())
            return;
        QPointer<PortalHotkeys> self(this);
        unlistenClosed();
        cancelRequest();
        m_session.clear();
        noteRelease();
        if (!self)
            return;
        m_status = line(false, kClosed);
        emit statusChanged();
    }

private:
    void notePress() {
        const int gap = Kivi::kTimings.desktop.shortcutLostRelease;
        const bool repeat = m_hold != Hold::Up && m_since.isValid() && m_since.elapsed() < gap;
        m_since.start();
        if (repeat) {
            m_hold = Hold::Repeating;
            m_expire.start(gap);
            return;
        }
        m_expire.stop();
        const bool finishing = m_dictating;
        m_hold = Hold::Down;
        m_dictating = false;
        if (finishing) {
            emit event(HotkeyEvent{HotkeyEvent::Dictate, false});
            return;
        }
        m_dictating = true;
        emit event(HotkeyEvent{HotkeyEvent::Dictate, true});
    }

    void noteRelease() {
        m_expire.stop();
        m_hold = Hold::Up;
        if (!m_dictating)
            return;
        m_dictating = false;
        emit event(HotkeyEvent{HotkeyEvent::Dictate, false});
    }

    void showTrigger(const QString &trigger) {
        const QString key = trigger.trimmed();
        if (key.isEmpty()) {
            m_status = line(false, kNoKey);
            return;
        }
        m_status = line(true, QT_TRANSLATE_NOOP("Kivi", "Hold to dictate: %1."), {}, {key});
    }

    void cancelRequest() { delete m_request.data(); }

    // Activated, Deactivated and ShortcutsChanged come from the desktop object, for
    // every session. Closed comes from the session object, so it is per session.
    bool listenDesktop() {
        QDBusConnection connection = portal::bus();
        const QString service = QLatin1String(portal::kService);
        const QString path = QLatin1String(portal::kPath);
        const bool press = connection.connect(service, path, kInterface, u"Activated"_s, u"osta{sv}"_s, this,
                                               SLOT(activated(QDBusObjectPath, QString, qulonglong, QVariantMap)));
        const bool release = connection.connect(service, path, kInterface, u"Deactivated"_s, u"osta{sv}"_s, this,
                                                 SLOT(deactivated(QDBusObjectPath, QString, qulonglong, QVariantMap)));
        const bool changed = connection.connect(service, path, kInterface, u"ShortcutsChanged"_s, u"oa(sa{sv})"_s, this,
                                                 SLOT(shortcutsChanged(QDBusObjectPath, QList<ShortcutSpec>)));
        return press && release && changed;
    }

    bool listenClosed(const QString &session) {
        return portal::bus().connect(QLatin1String(portal::kService), session, kSessionInterface, u"Closed"_s,
                                      u"a{sv}"_s, this, SLOT(sessionClosed(QVariantMap)));
    }

    void unlistenClosed() {
        if (m_session.isEmpty())
            return;
        portal::bus().disconnect(QLatin1String(portal::kService), m_session, kSessionInterface, u"Closed"_s, this,
                                 SLOT(sessionClosed(QVariantMap)));
    }

    ShortcutSpec preferred() const {
        const char *description = QT_TRANSLATE_NOOP("Kivi", "Hold to dictate");
        ShortcutSpec shortcut;
        shortcut.id = kShortcutId;
        shortcut.fields.insert(u"description"_s, QCoreApplication::translate("Kivi", description));
        shortcut.fields.insert(u"preferred_trigger"_s, kTrigger);
        return shortcut;
    }

    QString openSession() {
        QVariantMap options;
        options.insert(u"session_handle_token"_s, portal::token());
        const auto created = portal::call(kInterface, u"CreateSession"_s, {}, options,
                                           Kivi::kTimings.desktop.portalReply);
        if (!created || !created->granted)
            return {};
        return pathOf(created->results.value(u"session_handle"_s));
    }

    void onBound(std::optional<portal::Response> response) {
        m_request = nullptr;
        if (!response || !response->granted)
            m_status = line(false, kAllow);
        else
            showTrigger(triggerOf(response->results));
        emit statusChanged();
    }

    void bind() {
        QPointer<PortalHotkeys> self(this);
        unlistenClosed();
        cancelRequest();
        noteRelease();
        if (!self)
            return;
        m_session.clear();
        if (portal::version(kInterface) < 1) {
            m_status = line(false, kMissing);
            return;
        }
        const QString session = openSession();
        if (session.isEmpty() || !listenClosed(session)) {
            m_status = line(false, kFailed);
            return;
        }
        m_session = session;
        m_status = line(false, kConfirm);
        m_request = portal::callLater(
            kInterface, u"BindShortcuts"_s,
            {QVariant::fromValue(QDBusObjectPath(session)), QVariant::fromValue(QList<ShortcutSpec>{preferred()}),
             QString()},
            {}, Kivi::kTimings.desktop.shortcutApproval, this,
            [this](std::optional<portal::Response> response) { onBound(std::move(response)); });
    }

    QTimer m_expire;
    QPointer<QObject> m_request;
    QElapsedTimer m_since;
    QString m_session;
    DesktopStatus m_status;
    Hold m_hold = Hold::Up;
    bool m_dictating = false;
};

} // namespace

std::unique_ptr<Hotkeys> makePortalHotkeys() {
    return std::make_unique<PortalHotkeys>();
}

} // namespace kivi::desktop

Q_DECLARE_METATYPE(kivi::desktop::ShortcutSpec)

#include "desktop/hotkeys/portal.moc"
