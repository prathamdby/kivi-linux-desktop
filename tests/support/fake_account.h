#pragma once

// kivi::account::Account on a private profile, with stand-ins for its
// neighbours (take/, the command table, the shared notice) and FakeSarvam in
// front of every HTTP call.

#include "account/account.h"
#include "store/clipboard.h"
#include "store/deletion.h"
#include "store/history.h"
#include "store/retainedaudio.h"
#include "store/text_ring.h"

#include "fake_kivi.h"
#include "files.h"
#include "harness.h"

#include <QHash>

namespace support {

class FakeTake : public TakePort {
public:
    void command(TakeCommand, const QString &, Reply reply) override { reply(true, {}, {}); }
    QSet<QString> retryableTakes() const override { return {}; }
    void takeDeleted(const QString &) override {}
    void historyCleared() override {}
    void accountDataDeleted(const DeletionPurge &purge) override { purges.append(purge); }
    void recordingsDiscarded() override {}
    void scopeChanged() override { ++scopeChanges; }
    void signedOut() override { ++signOuts; }
    TakeSnapshot snapshot() const override { return {}; }

    QList<DeletionPurge> purges;
    int scopeChanges = 0;
    int signOuts = 0;
};

class FakeNotices : public Notices {
public:
    void error(const Message &message) override { current = message.english(); history.append(current); }
    void clearError() override { current.clear(); }

    QString current;
    QStringList history;
};

// One command's reply, however often it was called.
struct Answer {
    int count = 0;
    bool ok = false;
    QJsonObject result;
    Message error;
};

class FakeCommands : public Commands {
public:
    void command(const QString &name, Handler handler) override { handlers.insert(name, std::move(handler)); }
    void topic(const QString &name, std::function<QJsonObject()> payload) override {
        topics.insert(name, std::move(payload));
    }
    void publish(const QString &topic) override {
        if (topics.contains(topic))
            events.append({topic, topics.value(topic)()});
    }
    QJsonObject status() const override { return statusOf ? statusOf() : QJsonObject(); }

    std::shared_ptr<Answer> call(const QString &name, const QJsonObject &request = {}) {
        auto answer = std::make_shared<Answer>();
        if (!handlers.contains(name))
            return answer;
        handlers.value(name)(request, [answer](bool ok, const QJsonObject &result, const Message &error) {
            ++answer->count;
            answer->ok = ok;
            answer->result = result;
            answer->error = error;
        });
        return answer;
    }

    QHash<QString, Handler> handlers;
    QHash<QString, std::function<QJsonObject()>> topics;
    QList<QPair<QString, QJsonObject>> events;
    std::function<QJsonObject()> statusOf;
};

// Set `sarvam.respond` (fakeKivi by default) and, for a saved sign-in, call
// seedSession() before start().
struct AccountRig {
    AccountRig() { sarvam.respond = fakeKivi; }

    QString root() const { return profile.dir.path(); }
    QString dataDir() const { return root() + "/data"; }
    QString sessionFile() const { return dataDir() + "/session.json"; }
    QString ledgerFile() const { return dataDir() + "/deletion.sqlite"; }
    QString wipeOwedFile() const { return dataDir() + "/wipe-owed.json"; }

    bool seedSession(const QString &orgId = QStringLiteral("org-1"),
                     const QString &workspaceId = QStringLiteral("workspace-1"), int expiresInSecs = 3600) {
        return writeDemoSession(dataDir(), orgId, workspaceId, expiresInSecs);
    }

    bool start() {
        if (!QDir().mkpath(dataDir()) || !sarvam.start(root() + "/tls"))
            return false;
        build();
        return true;
    }

    // As after quitting and starting Kivi again.
    void restart() {
        account.reset();
        commands.handlers.clear();
        commands.topics.clear();
        build();
    }

    std::shared_ptr<Answer> call(const QString &name, const QJsonObject &request = {}) {
        return commands.call(name, request);
    }

    QJsonObject topic(const QString &name) const {
        return commands.topics.contains(name) ? commands.topics.value(name)() : QJsonObject();
    }

    // Declared in the order they must outlive one another.
    ServiceProfile profile;
    FakeSarvam sarvam;
    Kivi::Timings timings;
    std::unique_ptr<HistoryStore> history;
    std::unique_ptr<Kivi::RetainedAudioStore> recordings;
    std::unique_ptr<Kivi::ClipboardHistory> clipboard;
    std::unique_ptr<kivi::store::TextRing> textRing;
    FakeTake take;
    FakeNotices notices;
    FakeCommands commands;
    std::unique_ptr<kivi::account::Account> account;

private:
    // What the service does when the account's scope changes.
    void followScope() {
        const std::optional<AccountScope> scope = account->scope();
        const AccountScope now = scope.value_or(AccountScope());
        history->setOwner(now.userId, now.orgId, now.workspaceId);
        if (scope && !now.userId.isEmpty())
            history->claimUnclaimed(now.userId, now.orgId, now.workspaceId);
        clipboard->setOwner(now.userId);
        textRing->setScope(scope);
    }

    void build() {
        history = std::make_unique<HistoryStore>(dataDir() + "/history.sqlite");
        recordings = std::make_unique<Kivi::RetainedAudioStore>(dataDir() + "/retained-audio");
        clipboard = std::make_unique<Kivi::ClipboardHistory>(dataDir() + "/clipboard-history.json");
        textRing = std::make_unique<kivi::store::TextRing>(dataDir() + "/text-ring.json");
        account = std::make_unique<kivi::account::Account>(Kivi::kEndpoints, timings, *history, *recordings,
                                                           *clipboard, *textRing, notices);
        commands.statusOf = [this] {
            const SignInState state = account->signInState();
            return QJsonObject{{"signedIn", state.signedIn}, {"email", state.email},
                               {"name", state.name},         {"pendingEmail", state.pendingEmail},
                               {"otpSent", state.otpSent},   {"busy", state.busy},
                               {"oauthPending", state.oauthPending}};
        };
        QObject::connect(account.get(), &AccountModule::scopeChanged, account.get(), [this] {
            followScope();
            take.scopeChanged();
        });
        account->setTake(take);
        account->registerCommands(commands);
        followScope();
        account->start();
    }
};

} // namespace support
