#include "ui/models/accountpage.h"

namespace kivi::ui {

AccountPage::AccountPage(kivi::ipc::Client &client, QString signedOutSentence, bool requireSignedIn,
                         QObject *parent)
    : Model(client, parent),
      m_signedOutSentence(std::move(signedOutSentence)),
      m_requireSignedIn(requireSignedIn) {}

bool AccountPage::beginChange() {
    m_error.clear();
    if (unavailable(m_error)) {
        emit changed();
        return false;
    }
    if (m_requireSignedIn && !signedIn()) {
        m_error = m_signedOutSentence;
        emit changed();
        return false;
    }
    m_loading = true;
    emit changed();
    return true;
}

void AccountPage::noteReply(bool ok, const Message &error) {
    if (ok)
        return;
    m_loading = m_serviceLoading && client()->connected();
    m_error = error.raw;
    emit changed();
}

void AccountPage::signedOut() {
    Model::signedOut();
    setServiceLoading(false);
    m_error.clear();
    clearAccountData();
    emit changed();
}

} // namespace kivi::ui
