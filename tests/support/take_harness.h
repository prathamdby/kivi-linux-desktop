#pragma once

// The take module between fake neighbours: a desktop and an account that answer
// when the test says so, and sessions the test plays by hand.

#include "fake_desktop_port.h"
#include "files.h"

#include "core/timings.h"
#include "store/clipboard.h"
#include "store/history.h"
#include "store/retainedaudio.h"
#include "store/settings_store.h"
#include "take/controller.h"
#include "take/session.h"

#include <QPointer>
#include <QTemporaryDir>
#include <QtTest>

#include <memory>
#include <utility>

namespace support {

class FakeAccountPort : public AccountPort {
public:
    struct Post {
        QString path;
        QJsonObject body;
    };
    struct ApiAnswer {
        bool ok = true;
        QJsonObject json;
        QString error;
    };

    std::optional<AccountScope> scope() const override { return current; }
    void bearer(QObject *context, BearerCallback done) override {
        ++bearerRequests;
        const QString refusal = bearerError;
        bearers.post(context, [done, refusal] { done(refusal.isEmpty(), "org-jwt", refusal); });
    }
    void refreshBearer(QObject *context, BearerCallback done) override {
        ++refreshes;
        bearers.post(context, [done] { done(true, "fresh-jwt", {}); });
    }
    void get(const QString &, QObject *context, ApiCallback done) override {
        api.post(context, [done] { done(false, 0, {}, "not faked"); });
    }
    void post(const QString &path, const QJsonObject &body, QObject *context, ApiCallback done) override {
        posts.append({path, body});
        api.post(context, [this, done, path] {
            const ApiAnswer reply = answers.value(path);
            done(reply.ok, reply.ok ? 200 : 500, reply.json, reply.error);
        });
    }
    void usageChanged() override { ++usageChanges; }

    int count(const QString &path) const {
        return static_cast<int>(std::count_if(posts.begin(), posts.end(),
                                              [&](const Post &post) { return post.path == path; }));
    }

    std::optional<AccountScope> current = AccountScope{"user-1", "org-1", "workspace-1"};
    QString bearerError;
    QHash<QString, ApiAnswer> answers;
    QList<Post> posts;
    int bearerRequests = 0;
    int refreshes = 0;
    int usageChanges = 0;
    Answers bearers, api;
};

class FakeNotices : public Notices {
public:
    void error(const Message &message) override { shown = message.english(); }
    void clearError() override { shown.clear(); }
    QString shown;
};

class FakeSession : public kivi::take::Session {
public:
    explicit FakeSession(kivi::take::SessionConfig config)
        : config(std::move(config)), id(this->config.takeId) {}
    ~FakeSession() override {
        if (destroyed)
            *destroyed = true;
    }

    void start() override { started = true; }
    void stopCapture() override {
        captureStopped = true;
        if (failsOnStop)
            emit failed({QStringLiteral("CAPTURE_FAILED"), {"Microphone capture failed.", {}, {}}});
    }
    void finish(const Kivi::ScreenContext &context) override {
        finished = true;
        screen = context;
    }
    void cancel(const QString &reason) override {
        if (cancelReason && !ended)
            *cancelReason = reason;
        ended = true;
    }
    QByteArray pcm() const override { return recorded; }
    qint64 elapsedMs() const override { return 1500; }

    void answer(const QString &formatted, bool unsafe = false, const QString &preset = {}) {
        answer(formatted, unsafe, unsafe, preset);
    }
    void answer(const QString &formatted, bool suspect, bool degraded, const QString &preset) {
        ended = true;
        emit completed({formatted, formatted.toLower(), preset, suspect, degraded});
    }
    void fail(const QString &code, const QString &message) {
        ended = true;
        emit failed({code, Message::text(message)});
    }

    const kivi::take::SessionConfig config;
    QString id;
    QByteArray recorded = QByteArray(640, 'a');
    Kivi::ScreenContext screen;
    bool started = false;
    bool captureStopped = false;
    bool failsOnStop = false; // the microphone fails as it stops
    bool finished = false;
    bool ended = false;
    std::shared_ptr<QString> cancelReason;
    std::shared_ptr<bool> destroyed;
};

class TakeHarness {
public:
    struct Answered {
        int count = 0;
        bool ok = false;
        QString error;
    };

    TakeHarness()
        : history(dir.path() + "/history.sqlite"), recordings(dir.path() + "/retained-audio"),
          clipboard(dir.path() + "/clipboard-history.json") {
        edit([](Settings &all) {
            all.sounds = false;
            all.autoPaste = false;
        });
        useScope(*account.current);
        clipboard.setOwner("user-1");
        clipboard.setEnabled(true);
        kivi::take::Services services{settings, history, recordings, clipboard, account, desktop, notices, timings,
                                      {}, {}, {}};
        services.makeSession = [this](const kivi::take::SessionConfig &config) {
            return makeSession(config);
        };
        services.playCue = [this](CuePlayer::Cue cue) { cues.append(cue); };
        services.setDictating = [this](bool on) { ducked = on; };
        controller = std::make_unique<kivi::take::Controller>(services);
    }

    virtual ~TakeHarness() { controller.reset(); }

    void edit(const std::function<void(Settings &)> &change) {
        Settings all = settings.current();
        change(all);
        settings.apply(all.toJson());
    }

    void useScope(const AccountScope &scope) {
        account.current = scope;
        history.setOwner(scope.userId, scope.orgId, scope.workspaceId);
    }

    std::shared_ptr<Answered> send(TakeCommand command, const QString &takeId = {}) {
        auto answered = std::make_shared<Answered>();
        controller->command(command, takeId, [answered](bool ok, const QJsonObject &, const Message &error) {
            ++answered->count;
            answered->ok = ok;
            answered->error = error.english();
        });
        return answered;
    }
    // For a command that is answered at once.
    bool call(TakeCommand command, const QString &takeId = {}) {
        const auto answered = send(command, takeId);
        return QTest::qWaitFor([&] { return answered->count == 1; }, 1000) && answered->ok;
    }

    TakeSnapshot state() const { return controller->snapshot(); }
    QString phase() const { return state().phase; }

    // The session of the take that is running; null while it is authorizing.
    FakeSession *session() const { return m_sessions.isEmpty() ? nullptr : m_sessions.last().session.data(); }
    int sessionCount() const { return static_cast<int>(m_sessions.size()); }
    QString cancelReason(int index) const { return *m_sessions.at(index).cancelReason; }

    bool untilConnecting() {
        const int before = sessionCount();
        return QTest::qWaitFor([&] { return sessionCount() > before; }, 1000);
    }
    bool untilListening() {
        if (!untilConnecting())
            return false;
        emit session()->listening();
        return phase() == QLatin1String("listening");
    }

    // One whole dictation; returns its take ID.
    QString dictate(const QString &text, bool degraded = false) {
        if (!call(TakeCommand::Start) || !untilListening() || !call(TakeCommand::Stop))
            return {};
        FakeSession *running = session();
        const QString id = running->id;
        running->answer(text, degraded);
        return id;
    }

    QVariantList rows() const { return history.listForOwner("user-1"); }
    QVariantMap row(const QString &takeId) const {
        for (const QVariant &value : rows())
            if (value.toMap().value("id").toString() == takeId)
                return value.toMap();
        return {};
    }
    // What the service does with these requests before it tells the takes.
    void deleteTake(const QString &takeId) {
        recordings.remove(takeId);
        history.remove(takeId);
        controller->takeDeleted(takeId);
    }
    void clearHistory() {
        history.clear();
        recordings.clearOwner("user-1");
        controller->historyCleared();
    }
    void purge(const DeletionPurge &purge) {
        history.purgeOwnerBefore(purge.owner, purge.beforeUtc, purge.orgId, purge.workspaceId, purge.accountWide);
        recordings.purgeBefore(purge.owner, purge.beforeUtc, purge.accountWide ? QString() : purge.orgId,
                               purge.accountWide ? QString() : purge.workspaceId);
        controller->accountDataDeleted(purge);
    }

    QTemporaryDir dir;
    ScopedEnv config{"KIVI_CONFIG_DIR", (dir.path() + "/config").toUtf8()};
    Kivi::Timings timings;
    SettingsStore settings;
    HistoryStore history;
    Kivi::RetainedAudioStore recordings;
    Kivi::ClipboardHistory clipboard;
    FakeAccountPort account;
    FakeDesktopPort desktop;
    FakeNotices notices;
    QList<CuePlayer::Cue> cues;
    bool ducked = false;
    std::unique_ptr<kivi::take::Controller> controller;

protected:
    virtual std::unique_ptr<kivi::take::Session> makeSession(const kivi::take::SessionConfig &config) {
        auto session = std::make_unique<FakeSession>(config);
        session->cancelReason = std::make_shared<QString>();
        m_sessions.append({session.get(), session->cancelReason});
        return session;
    }

private:
    struct Made {
        QPointer<FakeSession> session;
        std::shared_ptr<QString> cancelReason;
    };
    QList<Made> m_sessions;
};

} // namespace support
