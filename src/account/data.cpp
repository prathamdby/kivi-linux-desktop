#include "account/data.h"

namespace kivi::account {

Data::Data(const AccountScope &scope, KiviApi &api, const QString &authUrl, int usageRetryMs, DeletionLedger &ledger,
           DeletionCoordinator &deletions)
    : m_privacy(api, scope, authUrl, ledger, deletions), m_styles(api), m_memory(api), m_shortcuts(api),
      m_usage(api, usageRetryMs) {}

} // namespace kivi::account
