#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <QJsonValue>
#include <QString>
#include <QVariantList>

namespace Kivi {

QString normalizeStyleCard(const QString &card);
QString normalizeStyleRuleScope(const QString &scope);
QString normalizeStylePersonaSlug(const QString &slug);

QJsonObject buildStyleCardRequest(const QString &card);
QJsonObject buildStyleRomanizeRequest(bool romanize);
QJsonObject buildStyleAppAssignmentRequest(const QString &bundleId, const QString &targetPersonaSlug,
                                           const QString &expectedPersonaSlug);
QJsonObject buildStyleAppOverrideRequest(const QString &bundleId, const QString &personaSlug,
                                         const QString &card);
QJsonObject buildStyleAppUndoResetRequest(const QString &bundleId);
QJsonObject buildStyleAppApplyToStyleRequest(const QString &bundleId);
QString styleAppResetPath(const QString &bundleId);

// Flattens /v2/persona-styles for the Styles page.
QVariantList stylePersonasFromSnapshot(const QJsonObject &snapshot);
QVariantList styleAppsFromSnapshot(const QJsonObject &snapshot);
QVariantList styleEverywhereRulesFromSnapshot(const QJsonObject &snapshot);
int styleEverywhereRulesRevisionFromSnapshot(const QJsonObject &snapshot);

// Applies mutation responses back onto the cached snapshot so the page updates
// without a second network round trip.
QJsonObject applyStylePersonaResponse(const QJsonObject &snapshot, const QString &slug,
                                      const QJsonObject &response);
QJsonObject applyStyleAppAssignment(const QJsonObject &snapshot, const QJsonObject &response,
                                    const QString &bundleId, const QString &targetPersonaSlug);
QJsonObject applyStyleAppOverride(const QJsonObject &snapshot, const QJsonObject &response,
                                  const QString &bundleId, const QString &personaSlug = QString(),
                                  const QString &card = QString());
QJsonObject applyStyleAppReset(const QJsonObject &snapshot, const QString &bundleId);
QJsonObject applyStyleRomanize(const QJsonObject &snapshot, bool romanize);
QJsonObject buildStyleRulesRequest(const QJsonArray &rules, int baseRevision, bool includeRevision,
                                   const QString &scope = QStringLiteral("everywhere"),
                                   const QString &personaSlug = QString(),
                                   const QString &bundleId = QString(),
                                   const QJsonValue &excludedRuleIds = QJsonValue());
QJsonObject applyStyleRulesResponse(const QJsonObject &snapshot, const QJsonObject &response,
                                    const QJsonArray &submittedRules, int baseRevision);
QJsonObject applyStyleRulesResponse(const QJsonObject &snapshot, const QJsonObject &response,
                                    const QJsonArray &submittedRules, int baseRevision,
                                    const QString &scope, const QString &personaSlug,
                                    const QString &bundleId,
                                    const QJsonValue &excludedRuleIds = QJsonValue());

} // namespace Kivi
