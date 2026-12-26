#pragma once

#include "ui/models/model.h"

namespace kivi::ui {

// Shared loading and error for an account page. Sign-out clears both.
// A page overrides clearAccountData only for data it adds.
class AccountPage : public Model {
    Q_OBJECT
    Q_PROPERTY(bool loading READ loading NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)

public:
    explicit AccountPage(kivi::ipc::Client &client, QString signedOutSentence, bool requireSignedIn,
                         QObject *parent = nullptr);

    bool loading() const { return m_loading; }
    QString error() const { return m_error; }

signals:
    void changed();

protected:
    virtual void clearAccountData() {}

    void setLoading(bool loading) { m_loading = loading; }
    // What the service last reported. A failed reply doesn't end it.
    void setServiceLoading(bool loading) { m_loading = m_serviceLoading = loading; }
    void setError(const QString &error) { m_error = error; }
    bool beginChange();
    void noteReply(bool ok, const Message &error);
    void signedOut() override;

private:
    QString m_signedOutSentence;
    bool m_requireSignedIn = true;
    bool m_loading = false;
    bool m_serviceLoading = false;
    QString m_error;
};

} // namespace kivi::ui
