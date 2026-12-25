#pragma once

#include "account/credentials.h"
#include "account/identity_http.h"
#include "account/session_store.h"
#include "core/endpoints.h"
#include "core/timings.h"

#include <QHash>
#include <QPointer>

namespace kivi::account {

// The account that is signed in, and the tokens it gets. It is destroyed on
// sign-out, so a token that arrives later has nowhere to be written.
class Session : public QObject {
    Q_OBJECT

public:
    Session(Credentials credentials, IdentityHttp &http, const Kivi::Endpoints &endpoints,
            const Kivi::Timings &timings, const SessionStore &store);
    // Whoever is still waiting for a token is told there is none.
    ~Session() override;

    const Credentials &credentials() const { return m_credentials; }
    void bearer(QObject *context, BearerCallback callback);
    void refresh(QObject *context, BearerCallback callback);

    // Answers from the event loop, and not at all once `context` is gone.
    static void answer(QObject *context, BearerCallback callback, bool ok, const QString &bearer,
                       const QString &error);

signals:
    void tenantChanged();

private:
    struct Waiting {
        QPointer<QObject> context;
        BearerCallback callback;
    };

    Credentials m_credentials;
    IdentityHttp &m_http;
    Kivi::Endpoints m_endpoints;
    Kivi::Timings m_timings;
    SessionStore m_store;
    QHash<QObject *, Waiting> m_waiting;
};

} // namespace kivi::account
