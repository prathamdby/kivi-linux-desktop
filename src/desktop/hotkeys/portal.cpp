#include "desktop/hotkeys/hotkeys.h"
#include "desktop/hotkeys/hold.h"
#include "desktop/hotkeys/status.h"

#include "core/timings.h"
#include "desktop/portal/request.h"

#include <QCoreApplication>
#include <QPointer>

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
const QString kDictateId = u"dictation"_s;
const QString kEditId = u"edit"_s;
const QString kDictateTrigger = u"CTRL+ALT+space"_s;
const QString kEditTrigger = u"ALT+LOGO+e"_s;
const char *kHoldToDictate = QT_TRANSLATE_NOOP("Kivi", "Hold to dictate");
const char *kHoldForHeyKivi = QT_TRANSLATE_NOOP("Kivi", "Hold for Hey Kivi");
const char *kClosed = QT_TRANSLATE_NOOP("Kivi", "The desktop closed the shortcuts. Ask again.");
const char *kConfirm = QT_TRANSLATE_NOOP("Kivi", "Confirm the dictation and Hey Kivi shortcuts.");
const char *kAllow = QT_TRANSLATE_NOOP("Kivi", "Allow the dictation and Hey Kivi shortcuts, or ask again.");
const char *kMissing = QT_TRANSLATE_NOOP("Kivi", "This desktop has no global shortcut portal. Bind a shortcut "
                                                 "that runs kivi --dictation toggle, and Super+Alt+E to kivi --edit "
                                                 "toggle.");
const char *kFailed = QT_TRANSLATE_NOOP("Kivi", "Kivi could not register its shortcuts.");

struct Triggers {
    QString dictate;
    QString edit;
};

QString pathOf(const QVariant &value) {
    if (value.userType() == qMetaTypeId<QDBusObjectPath>())
        return value.value<QDBusObjectPath>().path();
    if (value.userType() == qMetaTypeId<QDBusVariant>())
        return pathOf(value.value<QDBusVariant>().variant());
    return value.toString();
}

Triggers triggersOf(const QVariant &value) {
    QVariant raw = value;
    if (raw.userType() == qMetaTypeId<QDBusVariant>())
        raw = raw.value<QDBusVariant>().variant();
    Triggers found;
    if (raw.userType() != qMetaTypeId<QDBusArgument>())
        return found;
    QDBusArgument argument = raw.value<QDBusArgument>();
    if (argument.currentType() != QDBusArgument::ArrayType)
        return found;
    argument.beginArray();
    while (!argument.atEnd()) {
        ShortcutSpec shortcut;
        argument >> shortcut;
        const QString trigger = shortcut.fields.value(u"trigger_description"_s).toString();
        if (shortcut.id == kDictateId)
            found.dictate = trigger;
        else if (shortcut.id == kEditId)
            found.edit = trigger;
    }
    argument.endArray();
    return found;
}

const char *portalLine(bool dictate, bool edit) {
    if (dictate && edit)
        return QT_TRANSLATE_NOOP("Kivi", "Hold to dictate: %1. Hold for Hey Kivi: %2.");
    if (dictate)
        return QT_TRANSLATE_NOOP("Kivi", "Hold to dictate: %1. The desktop gave the Hey Kivi shortcut no key. Choose "
                                         "another, or ask again.");
    if (edit)
        return QT_TRANSLATE_NOOP("Kivi", "The desktop gave the dictation shortcut no key. Choose another, or ask "
                                         "again. Hold for Hey Kivi: %1.");
    return QT_TRANSLATE_NOOP("Kivi", "The desktop gave the dictation shortcut no key. Choose another, or ask again. "
                                     "The desktop gave the Hey Kivi shortcut no key. Choose another, or ask again.");
}

class PortalHotkeys : public Hotkeys {
    Q_OBJECT
public:
    PortalHotkeys() : m_dictate(HotkeyEvent::Dictate), m_edit(HotkeyEvent::Edit) {
        connect(&m_dictate, &HeldShortcut::reported, this,
                [this](const HotkeyEvent &event) { emit this->event(event); });
        connect(&m_edit, &HeldShortcut::reported, this, [this](const HotkeyEvent &event) { emit this->event(event); });
        qDBusRegisterMetaType<ShortcutSpec>();
        qDBusRegisterMetaType<QList<ShortcutSpec>>();
        if (!listenDesktop()) {
            m_status = line(false, kFailed);
            return;
        }
        bind();
    }

    bool held() const override { return m_dictate.held() || m_edit.held(); }
    DesktopStatus status() const override { return m_status; }

    void requestAccess() override {
        if (m_status.ok || m_request)
            return;
        bind();
        emit statusChanged();
    }

private slots:
    void activated(const QDBusObjectPath &session, const QString &id, qulonglong, const QVariantMap &) {
        if (session.path() != m_session)
            return;
        if (id == kDictateId)
            m_dictate.press();
        else if (id == kEditId)
            m_edit.press();
    }

    void deactivated(const QDBusObjectPath &session, const QString &id, qulonglong, const QVariantMap &) {
        if (session.path() != m_session)
            return;
        if (id == kDictateId)
            m_dictate.release();
        else if (id == kEditId)
            m_edit.release();
    }

    void shortcutsChanged(const QDBusObjectPath &session, const QList<ShortcutSpec> &shortcuts) {
        if (session.path() != m_session)
            return;
        Triggers found;
        for (const ShortcutSpec &shortcut : shortcuts) {
            const QString trigger = shortcut.fields.value(u"trigger_description"_s).toString();
            if (shortcut.id == kDictateId)
                found.dictate = trigger;
            else if (shortcut.id == kEditId)
                found.edit = trigger;
        }
        showKeys(found);
        emit statusChanged();
    }

    void sessionClosed(const QVariantMap &) {
        if (m_session.isEmpty())
            return;
        QPointer<PortalHotkeys> self(this);
        unlistenClosed();
        cancelRequest();
        m_session.clear();
        releaseBoth();
        if (!self)
            return;
        m_status = line(false, kClosed);
        emit statusChanged();
    }

private:
    void showKeys(const Triggers &triggers) {
        const QString dictate = triggers.dictate.trimmed();
        const QString edit = triggers.edit.trimmed();
        const bool dictateOk = !dictate.isEmpty();
        const bool editOk = !edit.isEmpty();
        QStringList args;
        if (dictateOk && editOk)
            args = {dictate, edit};
        else if (dictateOk)
            args = {dictate};
        else if (editOk)
            args = {edit};
        m_status = line(dictateOk && editOk, portalLine(dictateOk, editOk), {}, args);
    }

    void releaseBoth() {
        QPointer<PortalHotkeys> self(this);
        m_dictate.release();
        if (self)
            m_edit.release();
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

    ShortcutSpec spec(const QString &id, const char *description, const QString &trigger) const {
        ShortcutSpec shortcut;
        shortcut.id = id;
        shortcut.fields.insert(u"description"_s, QCoreApplication::translate("Kivi", description));
        shortcut.fields.insert(u"preferred_trigger"_s, trigger);
        return shortcut;
    }

    QList<ShortcutSpec> preferred() const {
        return {spec(kDictateId, kHoldToDictate, kDictateTrigger), spec(kEditId, kHoldForHeyKivi, kEditTrigger)};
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
            showKeys(triggersOf(response->results.value(u"shortcuts"_s)));
        emit statusChanged();
    }

    void bind() {
        QPointer<PortalHotkeys> self(this);
        unlistenClosed();
        cancelRequest();
        releaseBoth();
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
            {QVariant::fromValue(QDBusObjectPath(session)), QVariant::fromValue(preferred()), QString()}, {},
            Kivi::kTimings.desktop.shortcutApproval, this,
            [this](std::optional<portal::Response> response) { onBound(std::move(response)); });
    }

    HeldShortcut m_dictate;
    HeldShortcut m_edit;
    QPointer<QObject> m_request;
    QString m_session;
    DesktopStatus m_status;
};

} // namespace

std::unique_ptr<Hotkeys> makePortalHotkeys() {
    return std::make_unique<PortalHotkeys>();
}

} // namespace kivi::desktop

Q_DECLARE_METATYPE(kivi::desktop::ShortcutSpec)

#include "desktop/hotkeys/portal.moc"
