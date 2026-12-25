#include "account/session.h"

#include "account/token_mint.h"

#include <QTimer>

namespace kivi::account {

Session::Session(Credentials credentials, IdentityHttp &http, const Kivi::Endpoints &endpoints,
                 const Kivi::Timings &timings, const SessionStore &store)
    : m_credentials(std::move(credentials)), m_http(http), m_endpoints(endpoints), m_timings(timings),
      m_store(store) {}

Session::~Session() {
    for (const Waiting &waiting : std::as_const(m_waiting)) {
        if (waiting.context)
            answer(waiting.context, waiting.callback, false, {}, QStringLiteral("Not signed in."));
    }
}

void Session::answer(QObject *context, BearerCallback callback, bool ok, const QString &bearer,
                     const QString &error) {
    QTimer::singleShot(0, context, [callback = std::move(callback), ok, bearer, error] {
        callback(ok, bearer, error);
    });
}

void Session::bearer(QObject *context, BearerCallback callback) {
    if (!m_credentials.orgJwt.isEmpty() && m_credentials.orgJwtExpires > QDateTime::currentDateTimeUtc().addSecs(120)) {
        answer(context, std::move(callback), true, m_credentials.orgJwt, {});
        return;
    }
    refresh(context, std::move(callback));
}

void Session::refresh(QObject *context, BearerCallback callback) {
    // Its own owner: the new token is kept even if the caller stops waiting.
    auto *request = new QObject(this);
    m_waiting.insert(request, {context, std::move(callback)});
    mintToken(m_http, m_endpoints, m_timings, m_credentials.sessionToken, m_credentials.tenant(), request,
              [this, request](const MintedToken &minted) {
                  const Waiting waiting = m_waiting.take(request);
                  request->deleteLater();
                  if (minted.ok) {
                      const QString org = m_credentials.orgId;
                      const QString workspace = m_credentials.workspaceId;
                      m_credentials.setToken(minted.token, minted.expires);
                      m_store.save(m_credentials);
                      // Before the answer, so nothing made for the old workspace receives it.
                      if (org != m_credentials.orgId || workspace != m_credentials.workspaceId)
                          emit tenantChanged();
                  }
                  if (waiting.context)
                      answer(waiting.context, waiting.callback, minted.ok, minted.token, minted.error.english());
              });
}

} // namespace kivi::account
