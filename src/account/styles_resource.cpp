#include "account/styles_resource.h"

#include "account/styles.h"

#include <QUrl>

namespace kivi::account {

namespace {

const char *const kMovedElsewhere = QT_TRANSLATE_NOOP(
    "Kivi", "This app's style changed on another device, so Kivi refreshed it. Try again.");

bool nothingReturned(const QJsonObject &response, const QString &key) {
    return response.contains(key) && response.value(key).isNull();
}

// The server's copy of the rules, whether it took the change or not.
bool carriesRules(const QJsonObject &response) {
    return response.value(QStringLiteral("rules")).isArray() && response.contains(QStringLiteral("rules_revision"));
}

} // namespace

void StylesResource::read(const Finish &finish) {
    request("GET", QStringLiteral("v2/persona-styles"), std::nullopt, [this](int, const QJsonObject &styles) {
        m_styles = styles;
        m_undoBundleId.clear();
        m_undoAvailable = false;
        markLoaded();
        return Outcome{true, styles, {}};
    })(finish);
}

bool StylesResource::ready(const Reply &reply) const {
    if (loaded())
        return true;
    reply(false, {}, {QT_TRANSLATE_NOOP("Kivi", "Styles are still loading. Try again."), {}, {}});
    return false;
}

bool StylesResource::forgetUndo(const QString &bundleId) {
    if (m_undoBundleId.compare(bundleId, Qt::CaseInsensitive) != 0)
        return false;
    m_undoBundleId.clear();
    m_undoAvailable = false;
    return true;
}

std::function<Resource::Outcome(int, const QJsonObject &, const Message &)> StylesResource::unlessMoved(bool rulesToo) {
    return [rulesToo](int status, const QJsonObject &, const Message &error) {
        const QString text = error.english();
        if (status == 409 || text.contains(QStringLiteral("app_assignment_changed"))
            || (rulesToo && text.contains(QStringLiteral("rules_changed"))))
            return Outcome{false, {}, {kMovedElsewhere, {}, {}}, true};
        return Outcome{false, {}, error};
    };
}

void StylesResource::setRomanize(bool enabled, Reply reply) {
    if (!ready(reply))
        return;
    change(request("PUT", QStringLiteral("v2/persona-styles/script"), Kivi::buildStyleRomanizeRequest(enabled),
                   [this, enabled](int, const QJsonObject &response) {
                       m_styles = Kivi::applyStyleRomanize(
                           m_styles, response.value(QStringLiteral("romanize")).toBool(enabled));
                       return Outcome{true, response, {}};
                   }),
           std::move(reply));
}

void StylesResource::setPersonaCard(const QString &slug, const QString &card, Reply reply) {
    if (!ready(reply))
        return;
    if (slug.isEmpty()) {
        reply(false, {}, {QT_TRANSLATE_NOOP("Kivi", "Missing style id."), {}, {}});
        return;
    }
    change(request("PATCH",
                   QStringLiteral("v2/persona-styles/personas/") + QString::fromLatin1(QUrl::toPercentEncoding(slug)),
                   Kivi::buildStyleCardRequest(card),
                   [this, slug, card](int, const QJsonObject &response) {
                       QJsonObject persona = response;
                       if (!persona.contains(QStringLiteral("active_card"))
                           && !persona.value(QStringLiteral("persona")).toObject().contains(QStringLiteral("active_card")))
                           persona.insert(QStringLiteral("active_card"), Kivi::normalizeStyleCard(card));
                       m_styles = Kivi::applyStylePersonaResponse(m_styles, slug, persona);
                       return Outcome{true, response, {}};
                   }),
           std::move(reply));
}

void StylesResource::assignApp(const QString &bundleId, const QString &personaSlug,
                               const QString &expectedPersonaSlug, Reply reply) {
    if (!ready(reply))
        return;
    if (bundleId.isEmpty() || personaSlug.isEmpty()) {
        reply(false, {}, {QT_TRANSLATE_NOOP("Kivi", "Missing app assignment."), {}, {}});
        return;
    }
    change(request("PUT", QStringLiteral("v2/persona-styles/apps/assignment"),
                   Kivi::buildStyleAppAssignmentRequest(bundleId, personaSlug, expectedPersonaSlug),
                   [this, bundleId, personaSlug](int, const QJsonObject &response) {
                       m_styles = Kivi::applyStyleAppAssignment(m_styles, response, bundleId, personaSlug);
                       forgetUndo(bundleId);
                       return Outcome{true, response, {}};
                   },
                   unlessMoved()),
           std::move(reply));
}

void StylesResource::setAppTone(const QString &bundleId, const QString &personaSlug, const QString &card,
                                Reply reply) {
    if (!ready(reply))
        return;
    if (bundleId.isEmpty() || personaSlug.isEmpty()) {
        reply(false, {}, {QT_TRANSLATE_NOOP("Kivi", "Missing app assignment."), {}, {}});
        return;
    }
    change(request("PUT", QStringLiteral("v2/persona-styles/app"),
                   Kivi::buildStyleAppOverrideRequest(bundleId, personaSlug, card),
                   [this, bundleId, personaSlug, card](int, const QJsonObject &response) {
                       if (!response.value(QStringLiteral("saved")).toBool(true))
                           return Outcome{false, {},
                                          {QT_TRANSLATE_NOOP("Kivi", "Kivi could not save this app's tone."), {}, {}}, true};
                       if (nothingReturned(response, QStringLiteral("page")))
                           return Outcome{true, response, {}, true};
                       m_styles = Kivi::applyStyleAppOverride(m_styles, response, bundleId, personaSlug, card);
                       forgetUndo(bundleId);
                       return Outcome{true, response, {}};
                   },
                   unlessMoved(true)),
           std::move(reply));
}

void StylesResource::resetApp(const QString &bundleId, Reply reply) {
    if (!ready(reply))
        return;
    if (bundleId.isEmpty()) {
        reply(false, {}, {QT_TRANSLATE_NOOP("Kivi", "Missing app id."), {}, {}});
        return;
    }
    change(request("DELETE", Kivi::styleAppResetPath(bundleId), std::nullopt,
                   [this, bundleId](int, const QJsonObject &response) {
                       m_styles = Kivi::applyStyleAppReset(m_styles, bundleId);
                       m_undoBundleId = bundleId;
                       m_undoAvailable = response.value(QStringLiteral("undo_available")).toBool(false);
                       return Outcome{true, response, {}};
                   },
                   unlessMoved()),
           std::move(reply));
}

void StylesResource::undoAppReset(const QString &bundleId, Reply reply) {
    if (!ready(reply))
        return;
    if (bundleId.isEmpty()) {
        reply(false, {}, {QT_TRANSLATE_NOOP("Kivi", "Missing app id."), {}, {}});
        return;
    }
    change(request(
               "POST", QStringLiteral("v2/persona-styles/app/undo-reset"),
               Kivi::buildStyleAppUndoResetRequest(bundleId),
               [this, bundleId](int, const QJsonObject &response) {
                   m_undoBundleId.clear();
                   m_undoAvailable = false;
                   const QJsonObject app = response.value(QStringLiteral("app")).isObject()
                                               ? response.value(QStringLiteral("app")).toObject()
                                               : response;
                   bool describesApp = false;
                   for (const char *key : {"override", "rules", "persona_slug", "bundle_id", "excluded_rule_ids",
                                           "placement"})
                       describesApp = describesApp || app.contains(QLatin1String(key));
                   if (nothingReturned(response, QStringLiteral("page")) || !describesApp)
                       return Outcome{true, response, {}, true};
                   m_styles = Kivi::applyStyleAppOverride(m_styles, app, bundleId);
                   return Outcome{true, response, {}};
               },
               [this](int status, const QJsonObject &, const Message &error) {
                   if (status != 410 && !error.english().contains(QStringLiteral("expired")))
                       return Outcome{false, {}, error};
                   m_undoBundleId.clear();
                   m_undoAvailable = false;
                   return Outcome{false, {},
                                  {QT_TRANSLATE_NOOP("Kivi", "This reset can no longer be undone."), {}, {}}, true};
               }),
           std::move(reply));
}

void StylesResource::applyAppToStyle(const QString &bundleId, Reply reply) {
    if (!ready(reply))
        return;
    if (bundleId.isEmpty()) {
        reply(false, {}, {QT_TRANSLATE_NOOP("Kivi", "Missing app id."), {}, {}});
        return;
    }
    change(request("POST", QStringLiteral("v2/persona-styles/app/apply-to-style"),
                   Kivi::buildStyleAppApplyToStyleRequest(bundleId),
                   [this, bundleId](int, const QJsonObject &response) {
                       forgetUndo(bundleId);
                       return Outcome{true, response, {}, true};
                   },
                   unlessMoved()),
           std::move(reply));
}

void StylesResource::saveRules(const Rules &rules, Reply reply) {
    if (!ready(reply))
        return;
    const QString scope = Kivi::normalizeStyleRuleScope(rules.scope);
    if (scope == QLatin1String("persona") && rules.personaSlug.trimmed().isEmpty()) {
        reply(false, {}, {QT_TRANSLATE_NOOP("Kivi", "Missing style id."), {}, {}});
        return;
    }
    if (scope == QLatin1String("app") && rules.bundleId.trimmed().isEmpty()) {
        reply(false, {}, {QT_TRANSLATE_NOOP("Kivi", "Missing app id."), {}, {}});
        return;
    }
    change(request("PUT", QStringLiteral("v2/persona-styles/rules"),
                   Kivi::buildStyleRulesRequest(rules.rules, rules.baseRevision.value_or(0),
                                                rules.baseRevision.has_value(), scope, rules.personaSlug,
                                                rules.bundleId, rules.excludedRuleIds),
                   [this, rules](int, const QJsonObject &response) { return rulesSaved(rules, response); },
                   [this, rules](int status, const QJsonObject &response, const Message &error) {
                       return rulesRefused(rules, status, response, error);
                   }),
           std::move(reply));
}

void StylesResource::adoptRules(const Rules &rules, const QJsonObject &response) {
    m_styles = Kivi::applyStyleRulesResponse(m_styles, response, rules.rules, rules.baseRevision.value_or(0),
                                             Kivi::normalizeStyleRuleScope(rules.scope), rules.personaSlug,
                                             rules.bundleId, rules.excludedRuleIds);
}

Resource::Outcome StylesResource::rulesSaved(const Rules &rules, const QJsonObject &response) {
    if (!response.value(QStringLiteral("saved")).toBool(true) || !carriesRules(response))
        return {false, {}, {QT_TRANSLATE_NOOP("Kivi", "Kivi could not save these rules."), {}, {}}, true};
    adoptRules(rules, response);
    return {true, response, {}};
}

Resource::Outcome StylesResource::rulesRefused(const Rules &rules, int status, const QJsonObject &response,
                                               const Message &error) {
    const QString text = error.english();
    const bool rulesChanged = text.contains(QStringLiteral("rules_changed"));
    const bool appMoved = text.contains(QStringLiteral("app_assignment_changed"));
    if (status != 409 && !rulesChanged && !appMoved)
        return {false, {}, error};
    const Message why{appMoved && !rulesChanged
                          ? kMovedElsewhere
                          : QT_TRANSLATE_NOOP("Kivi", "These rules changed on another device, so Kivi refreshed them. Try again."),
                      {}, {}};
    if (!carriesRules(response))
        return {false, {}, why, true};
    adoptRules(rules, response);
    return {false, {}, why};
}

void StylesResource::addFields(QJsonObject &event) const {
    event.insert(QStringLiteral("snapshot"), m_styles);
    event.insert(QStringLiteral("undoResetBundleId"), m_undoBundleId);
    event.insert(QStringLiteral("undoResetAvailable"), m_undoAvailable);
}

void StylesResource::forget() {
    m_styles = {};
    m_undoBundleId.clear();
    m_undoAvailable = false;
}

} // namespace kivi::account
