#include "service/clipboard_sync.h"

#include <QJsonArray>
#include <QPointer>

using namespace Qt::StringLiterals;

namespace kivi::service {
namespace {

Message missingText() { return Message{QT_TRANSLATE_NOOP("Kivi", "Missing clipboard text.")}; }

Message unknownSource() { return Message{QT_TRANSLATE_NOOP("Kivi", "Unknown clipboard source.")}; }

bool knownSource(const QString &source) { return source == "kivi"_L1 || source == "general"_L1; }

} // namespace

ClipboardSync::ClipboardSync(Kivi::ClipboardHistory &history, const SettingsStore &settings,
                             const AccountPort &account, DesktopPort &desktop, ipc::Server &server)
    : m_history(history), m_settings(settings), m_account(account), m_desktop(desktop), m_server(server) {
    m_server.topic(u"clipboard"_s, [this] { return payload(); });
    addCommand(u"clipboard_get"_s, ipc::Access::App, &ClipboardSync::get);
    addCommand(u"clipboard_record"_s, ipc::Access::Control, &ClipboardSync::record);
    addCommand(u"clipboard_remove"_s, ipc::Access::App, &ClipboardSync::remove);
    addCommand(u"clipboard_clear"_s, ipc::Access::App, &ClipboardSync::clear);
    addCommand(u"clipboard_copy"_s, ipc::Access::App, &ClipboardSync::copy);
    connect(&m_history, &Kivi::ClipboardHistory::changed, this, [this] { m_server.publish(u"clipboard"_s); });
}

void ClipboardSync::sync() {
    const std::optional<AccountScope> scope = m_account.scope();
    const Settings &settings = m_settings.current();
    m_history.setIncognito(settings.incognito);
    m_history.setOwner(scope ? scope->userId : QString());
    m_history.setEnabled(settings.clipboardHistory && scope.has_value());

    const bool watch = settings.clipboardHistory && !settings.incognito && scope.has_value();
    if (!watch || !m_watching) {
        m_failure = {};
        m_watching = watch;
        m_desktop.watchClipboard(watch, this, [this](const QString &text, const Message &failure) {
            copied(text, failure);
        });
    }
    m_server.publish(u"clipboard"_s);
}

void ClipboardSync::addCommand(const QString &name, ipc::Access access,
                               void (ClipboardSync::*run)(const QJsonObject &, const Reply &)) {
    m_server.on(name, access, [this, run](const QJsonObject &request, const Reply &reply) {
        if (!m_account.scope()) {
            reply(false, {}, Message{QT_TRANSLATE_NOOP("Kivi", "Sign in to manage clipboard history.")});
            return;
        }
        (this->*run)(request, reply);
    });
}

void ClipboardSync::get(const QJsonObject &, const Reply &reply) { reply(true, payload(), {}); }

void ClipboardSync::record(const QJsonObject &request, const Reply &reply) {
    QString source = request.value("source"_L1).toString();
    if (source.isEmpty())
        source = u"general"_s;
    const QString text = request.value("text"_L1).toString();
    if (!knownSource(source)) {
        reply(false, {}, unknownSource());
        return;
    }
    if (text.isEmpty()) {
        reply(false, {}, missingText());
        return;
    }
    if (keeps() && !(source == "general"_L1 && m_desktop.wroteToClipboard(text)))
        m_history.recordText(text, source);
    reply(true, payload(), {});
}

void ClipboardSync::remove(const QJsonObject &request, const Reply &reply) {
    const QString text = request.value("text"_L1).toString();
    if (text.isEmpty()) {
        reply(false, {}, missingText());
        return;
    }
    m_history.removeText(text);
    reply(true, payload(), {});
}

void ClipboardSync::clear(const QJsonObject &, const Reply &reply) {
    m_history.clear();
    reply(true, payload(), {});
}

void ClipboardSync::copy(const QJsonObject &request, const Reply &reply) {
    const QString text = request.value("text"_L1).toString();
    const QString source = request.value("source"_L1).toString();
    if (text.isEmpty()) {
        reply(false, {}, missingText());
        return;
    }
    if (!source.isEmpty() && !knownSource(source)) {
        reply(false, {}, unknownSource());
        return;
    }
    m_desktop.copy(text, [self = QPointer<ClipboardSync>(this), text, source, reply](bool ok) {
        if (!self)
            return;
        if (!ok) {
            reply(false, {}, Message{QT_TRANSLATE_NOOP("Kivi", "Could not copy to the clipboard.")});
            return;
        }
        if (!source.isEmpty() && self->keeps())
            self->m_history.recordText(text, source);
        reply(true, self->payload(), {});
    });
}

void ClipboardSync::copied(const QString &text, const Message &failure) {
    if (!failure.isEmpty()) {
        m_watching = false;
        m_failure = failure;
        m_server.publish(u"clipboard"_s);
        return;
    }
    if (m_account.scope() && keeps() && !m_desktop.wroteToClipboard(text))
        m_history.recordText(text, u"general"_s);
}

bool ClipboardSync::keeps() const {
    return m_settings.current().clipboardHistory && !m_settings.current().incognito;
}

QJsonObject ClipboardSync::payload() const {
    QJsonObject object{
        {u"rows"_s, QJsonArray::fromVariantList(m_history.rows())},
        {u"count"_s, m_history.count()},
        {u"enabled"_s, m_settings.current().clipboardHistory && m_account.scope().has_value()},
        {u"owner"_s, m_history.owner()},
        {u"loading"_s, false},
    };
    ipc::insertError(object, m_failure.isEmpty() ? Message::text(m_history.persistenceError()) : m_failure, true);
    return object;
}

} // namespace kivi::service
