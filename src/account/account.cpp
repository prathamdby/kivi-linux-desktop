#include "account/account.h"

#include "core/paths.h"
#include "store/deletion.h"

namespace kivi::account {

namespace {

const QStringList &topics() {
    static const QStringList names{QStringLiteral("privacy"), QStringLiteral("styles"), QStringLiteral("memory"),
                                   QStringLiteral("shortcuts"), QStringLiteral("usage")};
    return names;
}

KiviApi::Callback objectReply(ApiCallback callback) {
    return [callback = std::move(callback)](bool ok, int status, const QJsonDocument &document, const Message &error) {
        callback(ok, status, document.object(), error.english());
    };
}

} // namespace

Account::Account(const Kivi::Endpoints &endpoints, const Kivi::Timings &timings, HistoryStore &history,
                 Kivi::RetainedAudioStore &recordings, Kivi::ClipboardHistory &clipboard, Notices &notices,
                 QObject *parent)
    : AccountModule(parent), m_endpoints(endpoints), m_timings(timings),
      m_local{history, recordings, clipboard}, m_notices(notices),
      m_auth(endpoints, KiviPaths::credentialsFile(), timings),
      m_api([this](QObject *context, BearerCallback callback) { m_auth.bearer(context, std::move(callback)); },
            [this](QObject *context, BearerCallback callback) { m_auth.refreshBearer(context, std::move(callback)); },
            endpoints.rest, timings.account.request) {
    connect(&m_auth, &AuthSession::stateChanged, this, &Account::signInStateChanged);
}

Account::~Account() = default;

void Account::start() {
    Q_ASSERT(m_take);
    m_ledger = std::make_unique<DeletionLedger>(KiviPaths::dataDir() + QStringLiteral("/deletion.sqlite"),
                                                KiviPaths::dataDir() + QStringLiteral("/wipe-owed.json"));
    m_deletions = std::make_unique<DeletionCoordinator>(*m_ledger, m_local.history, m_local.recordings,
                                                        m_local.clipboard, *m_take);
    connect(m_deletions.get(), &DeletionCoordinator::historyChanged, this, &Account::historyChanged);
    connect(m_deletions.get(), &DeletionCoordinator::warningChanged, this,
            [this] { publish(QStringLiteral("privacy")); });
    connect(m_deletions.get(), &DeletionCoordinator::accountWidePurged, this, [this] {
        m_data->memory().reset();
        m_data->styles().reset();
        m_data->usage().reset();
    });
    connect(&m_auth, &AuthSession::scopeChanged, this, &Account::applyScope);

    // The service has already given history and the clipboard to this scope.
    enter(m_auth.scope());
    m_deletions->retryOwed();
    m_deletions->reconcile();
    if (m_scope) {
        m_data->usage().refresh(false);
        m_data->privacy().load();
    }
}

void Account::enter(const std::optional<AccountScope> &scope) {
    m_scope = scope;
    m_deletions->setScope(scope);
    m_data = std::make_unique<Data>(scope.value_or(AccountScope()), m_api, m_endpoints.auth,
                                    m_timings.account.usageRetry, *m_ledger, *m_deletions);
    for (const QString &topic : topics())
        connect(resource(topic), &Resource::changed, this, [this, topic] { publish(topic); });
}

void Account::applyScope() {
    const std::optional<AccountScope> before = m_scope;
    const std::optional<AccountScope> now = m_auth.scope();
    // A new sign-in, not a move between workspaces.
    const bool arrived = now && (!before || before->userId != now->userId);
    const bool moved = now && !arrived;
    const bool shortcuts = moved && m_data->shortcuts().wanted();
    const bool memory = moved && m_data->memory().wanted();
    const bool privacy = moved && m_data->privacy().wanted();
    const bool styles = moved && m_data->styles().wanted();
    const bool usage = moved && m_data->usage().wanted();

    if (!moved)
        m_deletions->clearWarning();
    enter(now);
    // The service moves history, the clipboard and the take over.
    emit scopeChanged();
    for (const QString &topic : topics())
        publish(topic);

    if (arrived) {
        m_deletions->retryOwed();
        m_deletions->reconcile();
        m_data->usage().refresh(true);
        m_data->privacy().load();
        return;
    }
    if (shortcuts)
        m_data->shortcuts().load();
    if (memory)
        m_data->memory().load();
    if (privacy)
        m_data->privacy().load();
    if (styles)
        m_data->styles().load();
    if (usage)
        m_data->usage().refresh(true);
}

void Account::signOut(std::function<void()> removed) {
    m_take->signedOut();
    m_deletions->removeAccountData([this, removed = std::move(removed)](std::function<void(bool)> report) {
        m_auth.signOut(m_deletions.get(), [report = std::move(report), removed](bool gone) {
            report(gone);
            removed();
        });
    });
}

Reply Account::signInEnded() {
    return [this](bool ok, const QJsonObject &, const Message &error) {
        // No error and not `ok`: cancelled, replaced or declined.
        if (ok)
            m_notices.clearError();
        else if (!error.isEmpty())
            m_notices.error(error);
    };
}

const Resource *Account::resource(const QString &topic) const {
    if (!m_data)
        return nullptr;
    if (topic == QLatin1String("privacy"))
        return &m_data->privacy();
    if (topic == QLatin1String("styles"))
        return &m_data->styles();
    if (topic == QLatin1String("memory"))
        return &m_data->memory();
    if (topic == QLatin1String("shortcuts"))
        return &m_data->shortcuts();
    return &m_data->usage();
}

void Account::publish(const QString &topic) {
    if (m_commands)
        m_commands->publish(topic);
}

void Account::bearer(QObject *context, BearerCallback callback) {
    m_auth.bearer(context, std::move(callback));
}

void Account::refreshBearer(QObject *context, BearerCallback callback) {
    m_auth.refreshBearer(context, std::move(callback));
}

void Account::get(const QString &path, QObject *context, ApiCallback callback) {
    m_api.send("GET", path, std::nullopt, context, objectReply(std::move(callback)));
}

void Account::post(const QString &path, const QJsonObject &body, QObject *context, ApiCallback callback) {
    m_api.send("POST", path, body, context, objectReply(std::move(callback)));
}

void Account::usageChanged() {
    if (m_scope)
        m_data->usage().refresh(true);
}

} // namespace kivi::account
