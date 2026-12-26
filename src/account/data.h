#pragma once

#include "account/deletion_coordinator.h"
#include "account/memory_resource.h"
#include "account/privacy_resource.h"
#include "account/shortcuts_resource.h"
#include "account/styles_resource.h"
#include "account/usage_resource.h"

namespace kivi::account {

// Everything read for one account scope. It is replaced, never changed, when
// the scope changes; destroying it answers whatever was still waiting.
class Data : public QObject {
public:
    Data(const AccountScope &scope, KiviApi &api, const QString &authUrl, int usageRetryMs, DeletionLedger &ledger,
         DeletionCoordinator &deletions);

    PrivacyResource &privacy() { return m_privacy; }
    StylesResource &styles() { return m_styles; }
    MemoryResource &memory() { return m_memory; }
    ShortcutsResource &shortcuts() { return m_shortcuts; }
    UsageResource &usage() { return m_usage; }

private:
    PrivacyResource m_privacy;
    StylesResource m_styles;
    MemoryResource m_memory;
    ShortcutsResource m_shortcuts;
    UsageResource m_usage;
};

} // namespace kivi::account
