#include "ui/models/privacyrows.h"

#include "ui/models/text.h"

#include <QDateTime>
#include <QLocale>

namespace kivi::ui {

namespace {

struct Facts {
    bool retentionKnown, retention, enforceZdr, trainingOptOut, roleKnown, policyKnown, canEdit, saving;
};

Facts factsIn(const QJsonObject &state) {
    const auto flag = [&state](const char *key, bool otherwise = false) {
        return state.value(QLatin1String(key)).toBool(otherwise);
    };
    return {flag("retentionKnown", true), flag("dataRetentionEnabled", true), flag("enforceZdr"),
            flag("trainingOptOut"),       flag("orgRoleKnown"),               flag("orgPolicyKnown"),
            flag("orgCanEdit"),           flag("saving")};
}

Message organisationCaption(const Facts &facts, const Message &owner) {
    if (facts.saving)
        return {QT_TRANSLATE_NOOP("Kivi", "Saving organization policy. The change is not active until the server confirms it.")};
    if (!facts.roleKnown)
        return {QT_TRANSLATE_NOOP("Kivi", "Organization permissions couldn't be verified. Try opening this page again.")};
    if (!facts.policyKnown)
        return {QT_TRANSLATE_NOOP("Kivi", "Organization policy couldn't be verified. Reopen this page before relying on this setting.")};
    if (!facts.canEdit)
        return {QT_TRANSLATE_NOOP("Kivi", "Set by your organization. Only an owner can change this.")};
    return owner;
}

DeletionRow deletionRow(const QJsonObject &state, bool signedIn) {
    const QJsonObject pending = state.value(QLatin1String("pendingDeletion")).toObject();
    const bool changing = state.value(QLatin1String("deletionChanging")).toBool();
    DeletionRow row;
    row.pending = !pending.value(QLatin1String("id")).toString().isEmpty();
    row.enabled = signedIn && !state.value(QLatin1String("saving")).toBool();
    if (!row.pending) {
        row.title = {QT_TRANSLATE_NOOP("Kivi", "Delete my dictation data\u2026")};
        row.caption = {QT_TRANSLATE_NOOP("Kivi", "Wipes your dictation data from our servers in 7 days. History and memory on this PC are cleared too.")};
        row.button = {changing ? QT_TRANSLATE_NOOP("Kivi", "Scheduling\u2026")
                               : QT_TRANSLATE_NOOP("Kivi", "Schedule deletion\u2026")};
        return row;
    }
    const QString purgeAt = pending.value(QLatin1String("purgeAt")).toString();
    const QDateTime when = QDateTime::fromString(purgeAt, Qt::ISODate);
    row.title = {QT_TRANSLATE_NOOP("Kivi", "Deletion scheduled")};
    row.caption = {QT_TRANSLATE_NOOP("Kivi", "Your dictation data will be wiped on %1. You can cancel until then."),
                   {when.isValid() ? QLocale().toString(when.toLocalTime(), QLocale::ShortFormat) : purgeAt}};
    row.button = {changing ? QT_TRANSLATE_NOOP("Kivi", "Cancelling\u2026")
                           : QT_TRANSLATE_NOOP("Kivi", "Cancel deletion")};
    return row;
}

QVariantMap switchMap(const PrivacySwitchRow &row) {
    return {{QStringLiteral("checked"), row.checked},
            {QStringLiteral("enabled"), row.enabled},
            {QStringLiteral("caption"), shown(row.caption)}};
}

} // namespace

PrivacyRows privacyRows(const QJsonObject &state, bool signedIn) {
    const Facts facts = factsIn(state);
    PrivacyRows rows;
    rows.zdrBanner = state.value(QLatin1String("zdrActive")).toBool();

    rows.deviceOnly.checked = facts.retentionKnown && !facts.retention;
    rows.deviceOnly.enabled = facts.retentionKnown && !facts.enforceZdr && !facts.saving;
    rows.deviceOnly.caption = {
        facts.retentionKnown
            ? QT_TRANSLATE_NOOP("Kivi", "New history and learned memory stay on this PC. Audio still goes to Kivi for transcription.")
            : QT_TRANSLATE_NOOP("Kivi", "Server retention couldn't be verified. Reopen this page before relying on this setting.")};

    const bool mayEdit = signedIn && facts.canEdit && !facts.saving;
    rows.training.checked = facts.trainingOptOut || facts.enforceZdr;
    rows.training.enabled = mayEdit && !facts.enforceZdr;
    rows.training.caption =
        organisationCaption(facts, {QT_TRANSLATE_NOOP("Kivi", "Applies to everyone in this team.")});
    rows.orgZdr.checked = facts.enforceZdr;
    rows.orgZdr.enabled = mayEdit;
    rows.orgZdr.caption = organisationCaption(
        facts, {QT_TRANSLATE_NOOP("Kivi", "Keeps new history and learned memory on each team member\u2019s device.")});

    rows.deletion = deletionRow(state, signedIn);
    rows.retryEnabled = !state.value(QLatin1String("deletionChanging")).toBool();
    return rows;
}

QVariantMap privacyRowsMap(const PrivacyRows &rows) {
    const DeletionRow &deletion = rows.deletion;
    return {{QStringLiteral("zdrBanner"), rows.zdrBanner},
            {QStringLiteral("retryEnabled"), rows.retryEnabled},
            {QStringLiteral("deviceOnly"), switchMap(rows.deviceOnly)},
            {QStringLiteral("training"), switchMap(rows.training)},
            {QStringLiteral("orgZdr"), switchMap(rows.orgZdr)},
            {QStringLiteral("deletion"), QVariantMap{{QStringLiteral("pending"), deletion.pending},
                                                     {QStringLiteral("enabled"), deletion.enabled},
                                                     {QStringLiteral("title"), shown(deletion.title)},
                                                     {QStringLiteral("caption"), shown(deletion.caption)},
                                                     {QStringLiteral("button"), shown(deletion.button)}}}};
}

} // namespace kivi::ui
