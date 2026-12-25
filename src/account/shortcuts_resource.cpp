#include "account/shortcuts_resource.h"

#include <QUrl>
#include <QUuid>

namespace kivi::account {

namespace {

qsizetype characters(const QString &text) {
    return text.toUcs4().size();
}

// Why the server would refuse it, checked here so nothing is sent.
Message invalid(const QString &trigger, const QString &replacement, const QString &description) {
    if (trigger.trimmed().isEmpty())
        return {QT_TRANSLATE_NOOP("Kivi", "Say what you'd speak. The trigger can't be empty."), {}, {}};
    if (replacement.trimmed().isEmpty())
        return {QT_TRANSLATE_NOOP("Kivi", "add the text the trigger should expand to"), {}, {}};
    if (characters(trigger) > 120)
        return {QT_TRANSLATE_NOOP("Kivi", "triggers max out at 120 characters"), {}, {}};
    if (characters(replacement) > 16000)
        return {QT_TRANSLATE_NOOP("Kivi", "replacements max out at 16,000 characters"), {}, {}};
    if (characters(description) > 1000)
        return {QT_TRANSLATE_NOOP("Kivi", "descriptions max out at 1,000 characters"), {}, {}};
    return {};
}

QString shortcutPath(const QString &itemId) {
    return QStringLiteral("v1/spoken-shortcuts/") + QString::fromLatin1(QUrl::toPercentEncoding(itemId));
}

} // namespace

void ShortcutsResource::read(const Finish &finish) {
    send("GET", QStringLiteral("v1/spoken-shortcuts?limit=100"), std::nullopt,
         [this, finish](bool ok, int, const QJsonDocument &document, const Message &error) {
             const QJsonObject page = document.object();
             if (ok) {
                 m_shortcuts = page.value(QStringLiteral("shortcuts")).toArray();
                 m_activeCount = page.value(QStringLiteral("active_count")).toInt(m_shortcuts.size());
                 m_activeLimit = page.value(QStringLiteral("active_limit")).toInt(0);
                 markLoaded();
             }
             finish({ok, ok ? page : QJsonObject(), error});
         });
}

void ShortcutsResource::changeThenRead(const QByteArray &method, const QString &path,
                                       const std::optional<QJsonObject> &body, Reply reply) {
    change(request(method, path, body,
                   [](int, const QJsonObject &response) { return Outcome{true, response, {}, true}; }),
           std::move(reply));
}

void ShortcutsResource::create(const QString &trigger, const QString &replacement, const QString &description,
                               Reply reply) {
    const Message why = invalid(trigger.trimmed(), replacement, description.trimmed());
    if (!why.english().isEmpty()) {
        reply(false, {}, why);
        return;
    }
    changeThenRead("POST", QStringLiteral("v1/spoken-shortcuts"),
                   QJsonObject{{QStringLiteral("creation_id"), QUuid::createUuid().toString(QUuid::WithoutBraces)},
                               {QStringLiteral("trigger"), trigger.trimmed()},
                               {QStringLiteral("replacement"), replacement},
                               {QStringLiteral("description"), description.trimmed()}},
                   std::move(reply));
}

void ShortcutsResource::update(const QString &itemId, const QString &trigger, const QString &replacement,
                               const QString &description, Reply reply) {
    if (itemId.isEmpty()) {
        reply(false, {}, {QT_TRANSLATE_NOOP("Kivi", "Missing shortcut id."), {}, {}});
        return;
    }
    const Message why = invalid(trigger.trimmed(), replacement, description.trimmed());
    if (!why.english().isEmpty()) {
        reply(false, {}, why);
        return;
    }
    changeThenRead("PATCH", shortcutPath(itemId),
                   QJsonObject{{QStringLiteral("trigger"), trigger.trimmed()},
                               {QStringLiteral("replacement"), replacement},
                               {QStringLiteral("description"), description.trimmed()}},
                   std::move(reply));
}

void ShortcutsResource::remove(const QString &itemId, Reply reply) {
    if (itemId.isEmpty()) {
        reply(false, {}, {QT_TRANSLATE_NOOP("Kivi", "Missing shortcut id."), {}, {}});
        return;
    }
    changeThenRead("DELETE", shortcutPath(itemId), std::nullopt, std::move(reply));
}

void ShortcutsResource::addFields(QJsonObject &event) const {
    event.insert(QStringLiteral("shortcuts"), m_shortcuts);
    event.insert(QStringLiteral("activeCount"), m_activeCount);
    event.insert(QStringLiteral("activeLimit"), m_activeLimit);
}

void ShortcutsResource::forget() {
    m_shortcuts = {};
    m_activeCount = 0;
    m_activeLimit = 0;
}

} // namespace kivi::account
