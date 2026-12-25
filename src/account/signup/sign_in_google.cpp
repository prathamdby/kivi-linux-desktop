#include "account/signup/sign_in_flow.h"

#include <QLocale>

namespace {

// One Google click. Closing it, or replacing it, is what drops a late success.
class GoogleAttempt : public QObject {
public:
    enum class Kind { First, Replacement };
    enum class Life { Open, Closed };

    GoogleAttempt(Kind kind, QObject *parent) : QObject(parent), m_kind(kind) {}

    Kind kind() const { return m_kind; }
    Life life() const { return m_life; }
    void close() { m_life = Life::Closed; }

private:
    Kind m_kind;
    Life m_life = Life::Open;
};

GoogleAttempt *asAttempt(QObject *object) {
    return static_cast<GoogleAttempt *>(object);
}

bool googleCallMatches(QObject *current, QObject *given) {
    GoogleAttempt *attempt = asAttempt(current);
    if (!attempt || attempt->life() != GoogleAttempt::Life::Open)
        return false;
    if (given)
        return given == attempt;
    return attempt->kind() == GoogleAttempt::Kind::First;
}

} // namespace

namespace kivi::account {

void SignInFlow::cancelGoogle() {
    GoogleAttempt *attempt = asAttempt(m_googleAttempt);
    const bool alreadyClosed = !attempt || attempt->life() == GoogleAttempt::Life::Closed;
    if (m_googleState == QLatin1String("idle") && alreadyClosed)
        return;
    m_googleState = QStringLiteral("idle");
    m_googleRetry.stop();
    if (attempt && attempt->life() == GoogleAttempt::Life::Open)
        attempt->close();
    if (m_pending == Pending::Google) {
        m_pending = Pending::None;
        emit googleCancelRequested();
    }
    emit changed();
}

void SignInFlow::finishGoogle(bool ok, const QString &error) {
    if (m_googleAttempt) {
        m_googleAttempt->deleteLater();
        m_googleAttempt = nullptr;
    }
    m_googleState = QStringLiteral("idle");
    m_googleRetry.stop();
    m_pending = Pending::None;
    if (ok)
        completeSignedIn();
    else if (!error.isEmpty())
        showError(error);
    else
        emit changed();
}

bool SignInFlow::googleAttemptMatches(QObject *given) const {
    return googleCallMatches(m_googleAttempt, given);
}

void SignInFlow::requestGoogle() {
    if (busy() || m_googleState == QLatin1String("opening"))
        return;
    const bool replaced = m_googleAttempt != nullptr;
    cancelGoogle();
    if (m_googleAttempt) {
        m_googleAttempt->deleteLater();
        m_googleAttempt = nullptr;
    }
    m_googleAttempt = new GoogleAttempt(replaced ? GoogleAttempt::Kind::Replacement : GoogleAttempt::Kind::First, this);
    dropRequest();
    clearMessage();
    m_pending = Pending::Google;
    m_googleState = QStringLiteral("opening");
    m_googleRetry.start();
    emit changed();
    emit googleRequested(m_googleAttempt);
}

void SignInFlow::requireGoogleLinking(const QString &flowId, QObject *googleAttempt) {
    if (m_pending != Pending::Google || !googleCallMatches(m_googleAttempt, googleAttempt))
        return;
    if (m_googleAttempt) {
        m_googleAttempt->deleteLater();
        m_googleAttempt = nullptr;
    }
    m_googleRetry.stop();
    m_googleState = QStringLiteral("idle");
    begin(QStringLiteral("linking"), m_config.stepTimeoutMs);
    m_requests.fetchLinkingFlow(flowId, guarded([this](const AuthResult &result) {
        settle();
        m_linkingEmail = QLocale::c().toLower(result.email);
        clearMessage();
        enter(QStringLiteral("linking"));
    }));
}

} // namespace kivi::account
