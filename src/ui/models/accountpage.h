#pragma once

#include "ui/models/model.h"

namespace kivi::ui {

// Loading, error and sign-out for one account page. A page cannot be built
// without saying what of its own data dies on sign-out.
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
    virtual void clearAccountData() = 0;

    void setLoading(bool loading) { m_loading = loading; }
    void setError(const QString &error) { m_error = error; }
    bool beginChange();
    void noteReply(bool ok, const Message &error);
    void signedOut() override;

private:
    QString m_signedOutSentence;
    bool m_requireSignedIn = true;
    bool m_loading = false;
    QString m_error;
};

} // namespace kivi::ui
