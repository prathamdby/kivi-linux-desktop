#pragma once

// Stand-ins for the modules the service builds. They record what the service
// asks of them and answer only what a test arranges.

#include "core/ports.h"
#include "service/service.h"
#include "store/clipboard.h"
#include "store/history.h"
#include "store/retainedaudio.h"

#include <QPointer>
#include <QTimer>

#include <memory>

namespace support {

using namespace Qt::StringLiterals;

inline void post(QObject *context, std::function<void()> run) {
    if (context)
        QTimer::singleShot(0, context, std::move(run));
}

class FakeDesktop : public DesktopPort {
public:
    FakeDesktop() = default;
    FakeDesktop(const FakeDesktop &) = delete;
    FakeDesktop &operator=(const FakeDesktop &) = delete;

    void focusedWindow(QObject *context, std::function<void(std::optional<FocusedWindow>)> done) override {
        const std::optional<FocusedWindow> window = focused;
        post(context, [done, window] { done(window); });
    }
    void selection(const std::optional<FocusedWindow> &, QObject *context,
                   std::function<void(Selection)> done) override {
        post(context, [done] { done({}); });
    }
    void screenContext(const std::optional<FocusedWindow> &, int, QObject *context,
                       std::function<void(Kivi::ScreenContext)> done) override {
        post(context, [done] { done({}); });
    }
    void sensitivity(const std::optional<FocusedWindow> &, int, QObject *context,
                     std::function<void(Kivi::SensitiveFocus)> done) override {
        post(context, [done] { done({}); });
    }
    void deliver(const Delivery &delivery, std::function<void(DeliveryResult)> done) override {
        pasted.append(delivery.text);
        requireSameWindow = delivery.requireSameWindow;
        const DeliveryResult result = deliveryResult;
        post(&m_calls, [done, result] { done(result); });
    }
    void copy(const QString &text, std::function<void(bool ok)> done) override {
        copied.append(text);
        const bool ok = copyOk;
        post(&m_calls, [done, ok] { done(ok); });
    }
    bool wroteToClipboard(const QString &text) const override { return ownWrites.contains(text); }
    void watchClipboard(bool on, QObject *context, std::function<void(QString text, Message failure)> copied) override {
        watching = on;
        ++watchCalls;
        watchContext = context;
        onCopied = std::move(copied);
    }
    bool isTerminal(const FocusedWindow &) const override { return false; }
    bool isSensitive(const FocusedWindow &) const override { return false; }
    bool isKivi(const FocusedWindow &) const override { return false; }

    Shortcuts defaultShortcuts() const override { return defaults; }
    void bindShortcuts(const Shortcuts &wanted) override { bindings.append(wanted); }
    void shortcuts(QObject *context, std::function<void(QList<BoundShortcut>)> changed) override {
        onBound = std::move(changed);
        post(context, [this] {
            if (onBound)
                onBound(bound);
        });
    }
    bool canGrabEscape() const override { return escapeGrabs; }

    void watchHotkeys(QObject *context, std::function<void(HotkeyEvent)> pressed) override {
        ++hotkeyCalls;
        hotkeyContext = context;
        onHotkey = std::move(pressed);
    }
    void status(QObject *context, std::function<void(QList<DesktopStatus>)> changed) override {
        ++statusCalls;
        statusContext = context;
        onStatus = std::move(changed);
        post(context, [this] {
            if (onStatus)
                onStatus(jobs);
        });
    }
    void requestAccess() override { ++accessRequests; }

    Shortcuts defaults{kivi::core::parseHotkeyChord(QStringLiteral("Alt_R")),
                       kivi::core::parseHotkeyChord(QStringLiteral("Super+Alt+E")), std::nullopt};
    QList<Shortcuts> bindings;
    QList<BoundShortcut> bound;
    bool escapeGrabs = false;
    std::function<void(QList<BoundShortcut>)> onBound;
    bool copyOk = true;
    std::optional<FocusedWindow> focused;
    DeliveryResult deliveryResult;
    QStringList pasted;
    bool requireSameWindow = false;
    bool watching = false;
    int watchCalls = 0;
    int hotkeyCalls = 0;
    int statusCalls = 0;
    int accessRequests = 0;
    QStringList copied;
    QStringList ownWrites;
    QList<DesktopStatus> jobs;
    QPointer<QObject> watchContext;
    QPointer<QObject> hotkeyContext;
    QPointer<QObject> statusContext;
    std::function<void(QString, Message)> onCopied;
    std::function<void(HotkeyEvent)> onHotkey;
    std::function<void(QList<DesktopStatus>)> onStatus;

private:
    QObject m_calls;
};

class FakeAccount : public AccountModule {
public:
    explicit FakeAccount(const kivi::service::AccountParts &parts) : parts(parts) {}

    std::optional<AccountScope> scope() const override { return current; }
    void bearer(QObject *, BearerCallback done) override { if (done) done(false, {}, {}); }
    void refreshBearer(QObject *, BearerCallback done) override { if (done) done(false, {}, {}); }
    void get(const QString &, QObject *, ApiCallback done) override { if (done) done(false, 0, {}, {}); }
    void post(const QString &, const QJsonObject &, QObject *, ApiCallback done) override {
        if (done)
            done(false, 0, {}, {});
    }
    void usageChanged() override {}

    void setTake(TakePort &take) override {
        this->take = &take;
        ++setTakeCalls;
    }
    void registerCommands(Commands &commands) override {
        sawTake = take != nullptr;
        bus = &commands;
        for (const QString &name : {u"shortcuts"_s, u"memory"_s, u"privacy"_s, u"styles"_s, u"usage"_s})
            commands.topic(name, [] { return QJsonObject(); });
        ++registerCalls;
    }
    void start() override { ++startCalls; }
    SignInState signInState() const override { return signIn; }

    const kivi::service::AccountParts parts;
    std::optional<AccountScope> current;
    SignInState signIn;
    TakePort *take = nullptr;
    Commands *bus = nullptr;
    bool sawTake = false;
    int setTakeCalls = 0;
    int registerCalls = 0;
    int startCalls = 0;
};

struct TakeCall {
    TakeCommand command;
    QString takeId;
};

class FakeTake : public TakePort {
public:
    explicit FakeTake(const kivi::service::TakeParts &parts) : parts(parts) {}
    // Like the real take, it answers what is still waiting when it is destroyed.
    ~FakeTake() override {
        if (!pending)
            return;
        parts.notices.error(Message::text(u"Quitting."_s));
        emit changed();
        emit historyChanged();
        finish(std::move(pending));
    }

    void command(TakeCommand command, const QString &takeId, Reply reply) override {
        calls.append(TakeCall{command, takeId});
        if (defer) {
            pending = std::move(reply);
            return;
        }
        finish(std::move(reply));
    }
    QSet<QString> retryableTakes() const override { return retryable; }
    void takeDeleted(const QString &takeId) override {
        deleted.append(takeId);
        deletedWhileGone = !parts.history.contains(takeId) && !parts.recordings.contains(takeId);
    }
    void historyCleared() override {
        ++clears;
        clearedWhileEmpty = parts.history.count() == 0;
    }
    void accountDataDeleted(const DeletionPurge &purge) override { purges.append(purge.id); }
    void recordingsDiscarded() override {
        ++discards;
        discardedWhileEmpty = parts.recordings.list().isEmpty();
    }
    void scopeChanged() override {
        ++scopeChanges;
        ownerAtScope = parts.history.owner();
        orgAtScope = parts.history.orgId();
        workspaceAtScope = parts.history.workspaceId();
    }
    void signedOut() override {
        ++signOuts;
    }
    TakeSnapshot snapshot() const override { return snap; }

    void finish(Reply reply) const {
        if (reply)
            reply(accept, result, failure);
    }

    const kivi::service::TakeParts parts;
    TakeSnapshot snap;
    QSet<QString> retryable;
    QList<TakeCall> calls;
    QStringList deleted;
    QStringList purges;
    bool accept = true;
    bool defer = false;
    bool deletedWhileGone = false;
    bool clearedWhileEmpty = false;
    bool discardedWhileEmpty = false;
    int clears = 0;
    int discards = 0;
    int scopeChanges = 0;
    int signOuts = 0;
    QString ownerAtScope;
    QString orgAtScope;
    QString workspaceAtScope;
    QJsonObject result;
    Message failure;
    Reply pending;
};

struct ServiceFakes {
    FakeDesktop *desktop = nullptr;
    FakeAccount *account = nullptr;
    FakeTake *take = nullptr;

    kivi::service::Config config() {
        kivi::service::Config built;
        built.makeDesktop = [this] {
            auto owned = std::make_unique<FakeDesktop>();
            desktop = owned.get();
            return owned;
        };
        built.makeAccount = [this](const kivi::service::AccountParts &parts) {
            auto owned = std::make_unique<FakeAccount>(parts);
            account = owned.get();
            return owned;
        };
        built.makeTake = [this](const kivi::service::TakeParts &parts) {
            auto owned = std::make_unique<FakeTake>(parts);
            take = owned.get();
            return owned;
        };
        return built;
    }
};

} // namespace support
