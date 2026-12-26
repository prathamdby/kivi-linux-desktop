#pragma once

#include "core/types.h"

#include <QJsonObject>
#include <QVariantMap>

// What each row of the Privacy pane shows, from the privacy event's state. An
// empty state is what a signed-out person sees.
namespace kivi::ui {

struct PrivacySwitchRow {
    bool checked = false;
    bool enabled = false;
    Message caption;
};

struct DeletionRow {
    bool pending = false;
    bool enabled = false;
    Message title;
    Message caption;
    Message button;
};

struct PrivacyRows {
    bool zdrBanner = false;
    // Saved recordings must not be touched while a deletion change is running.
    bool retryEnabled = true;
    PrivacySwitchRow deviceOnly, training, orgZdr;
    DeletionRow deletion;
};

PrivacyRows privacyRows(const QJsonObject &state, bool signedIn);
QVariantMap privacyRowsMap(const PrivacyRows &rows);

} // namespace kivi::ui
