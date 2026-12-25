#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QtTest>

#include "support/fake_account.h"
#include "support/files.h"
#include "support/golden.h"

using namespace support;

namespace {

const QStringList kTopics{QStringLiteral("privacy"), QStringLiteral("styles"), QStringLiteral("memory"),
                          QStringLiteral("shortcuts"), QStringLiteral("usage")};

const QStringList kItemIdCommands{QStringLiteral("shortcuts_update"), QStringLiteral("shortcuts_delete"),
                                  QStringLiteral("memory_update"), QStringLiteral("memory_delete"),
                                  QStringLiteral("memory_delete_alias"), QStringLiteral("memory_set_learning"),
                                  QStringLiteral("memory_restore")};

const QStringList kSignInCommands{QStringLiteral("login_password"), QStringLiteral("otp_request"),
                                  QStringLiteral("otp_verify"), QStringLiteral("google_signin"),
                                  QStringLiteral("google_cancel"), QStringLiteral("sign_out"),
                                  QStringLiteral("clear_error")};

const char *kGoogleUrl = "https://kivi.sarvam.ai/auth/google/start?to="
                         "https%3A%2F%2Faccounts.example%2Fo%2Fauthorize%3Fstate%3D1"
                         "%26prompt%3Dselect_account";

QString pretty(const QJsonValue &value) {
    if (value.isArray())
        return QString::fromUtf8(QJsonDocument(value.toArray()).toJson(QJsonDocument::Indented));
    if (value.isObject())
        return QString::fromUtf8(QJsonDocument(value.toObject()).toJson(QJsonDocument::Indented));
    return QString::fromUtf8(QJsonDocument(QJsonArray{value}).toJson(QJsonDocument::Compact));
}

QJsonValue stripProtocol(const QJsonValue &value) {
    if (value.isArray()) {
        QJsonArray out;
        for (const QJsonValue &item : value.toArray())
            out.append(stripProtocol(item));
        return out;
    }
    if (!value.isObject())
        return value;
    const QJsonObject object = value.toObject();
    QJsonObject out;
    for (auto it = object.begin(); it != object.end(); ++it) {
        if (it.key() == QLatin1String("errorSource") || it.key() == QLatin1String("errorArgs"))
            continue;
        out.insert(it.key(), stripProtocol(it.value()));
    }
    return out;
}

QJsonObject changes(const QJsonObject &before, const QJsonObject &after) {
    QJsonObject changed;
    for (auto it = after.begin(); it != after.end(); ++it) {
        const QJsonValue old = before.value(it.key());
        if (old == it.value())
            continue;
        if (it.key() == QLatin1String("state") && old.isObject() && it.value().isObject())
            changed.insert(it.key(), changes(old.toObject(), it.value().toObject()));
        else
            changed.insert(it.key(), it.value());
    }
    return changed;
}

QJsonObject signInView(const AccountRig &rig) {
    const SignInState state = rig.account->signInState();
    return QJsonObject{{QStringLiteral("signedIn"), state.signedIn},
                       {QStringLiteral("email"), state.email},
                       {QStringLiteral("name"), state.name},
                       {QStringLiteral("pendingEmail"), state.pendingEmail},
                       {QStringLiteral("otpSent"), state.otpSent},
                       {QStringLiteral("busy"), state.busy},
                       {QStringLiteral("oauthPending"), state.oauthPending},
                       {QStringLiteral("error"), rig.notices.current}};
}

QJsonObject signInReply(const QJsonObject &result) {
    QJsonObject out;
    for (const char *key : {"signedIn", "email", "name", "pendingEmail", "otpSent", "busy", "oauthPending", "error"}) {
        const QString name = QString::fromLatin1(key);
        if (result.contains(name))
            out.insert(name, result.value(name));
    }
    return out;
}

QJsonObject commandArgs(const QString &command, QJsonObject args) {
    if (kItemIdCommands.contains(command) && args.contains(QStringLiteral("id"))) {
        args.insert(QStringLiteral("itemId"), args.take(QStringLiteral("id")));
    }
    return args;
}

QJsonObject recordedRequest(const FakeSarvam::Request &request) {
    QJsonObject headers;
    for (auto it = request.headers.begin(); it != request.headers.end(); ++it) {
        const QByteArray &name = it.key();
        if (name == "content-length" || name == "connection" || name == "accept-encoding"
            || name == "accept-language")
            continue;
        headers.insert(QString::fromUtf8(name),
                       name == "x-client-timezone" ? QStringLiteral("<tz>") : QString::fromUtf8(it.value()));
    }
    QJsonObject sent{{QStringLiteral("method"), QString::fromUtf8(request.method)},
                     {QStringLiteral("path"), QString::fromUtf8(request.path)},
                     {QStringLiteral("headers"), headers}};
    const QJsonDocument body = QJsonDocument::fromJson(request.body);
    if (body.isObject())
        sent.insert(QStringLiteral("body"), body.object());
    else if (!request.body.isEmpty())
        sent.insert(QStringLiteral("body"), QString::fromUtf8(request.body));
    return sent;
}

QJsonArray sortedRequests(const QList<FakeSarvam::Request> &requests, qsizetype from) {
    QStringList encoded;
    for (qsizetype i = from; i < requests.size(); ++i)
        encoded.append(QString::fromUtf8(compactJson(recordedRequest(requests.at(i)))));
    encoded.sort();
    QJsonArray sorted;
    for (const QString &request : encoded)
        sorted.append(QJsonDocument::fromJson(request.toUtf8()).object());
    return sorted;
}

QJsonObject fileChanges(const QJsonObject &before, const QJsonObject &after) {
    QJsonObject written = changes(before, after);
    for (const QString &name : before.keys()) {
        if (!after.contains(name))
            written.insert(name, QStringLiteral("<removed>"));
    }
    return written;
}

QJsonObject replyOf(const Answer &answer, const QJsonObject &status) {
    QJsonObject reply{{QStringLiteral("ok"), answer.ok}};
    if (answer.ok)
        reply.insert(QStringLiteral("result"), status.isEmpty() ? QJsonValue(answer.result) : QJsonValue(status));
    else
        reply.insert(QStringLiteral("error"), answer.error.english());
    return reply;
}

QJsonObject signInAnswer(const Answer &answer, const QString &error) {
    QJsonObject reply = replyOf(answer, {});
    if (!reply.value(QStringLiteral("ok")).toBool())
        return reply;
    QJsonObject result = signInReply(answer.result);
    result.insert(QStringLiteral("error"), error);
    reply.insert(QStringLiteral("result"), result);
    return reply;
}

struct StepActual {
    QJsonObject reply;
    QJsonObject topics;
    QJsonArray state;
    QJsonArray requests;
    QJsonObject files;
    QString browser;
    QByteArray page;
    bool timedOut = false;
    bool missingCommand = false;
};

class Player {
public:
    bool open(bool signedIn) {
        const QString bin = rig.root() + QStringLiteral("/bin");
        const QByteArray browser = (rig.root() + QStringLiteral("/browser")).toUtf8();
        if (!QDir().mkpath(bin)
            || !writeExecutable(bin + QStringLiteral("/xdg-open"),
                                "#!/bin/bash\nprintf '%s' \"$1\" >'" + browser + "'\n"))
            return false;
        qputenv("PATH", bin.toUtf8() + ":" + qgetenv("PATH"));
        if (signedIn && !rig.seedSession())
            return false;
        if (!rig.start())
            return false;
        QObject::connect(rig.account.get(), &AccountModule::signInStateChanged, rig.account.get(), [this] {
            noteSignIn();
        });
        settle(nullptr);
        m_files = profileFiles(rig.root());
        m_signIn = signInView(rig);
        for (const QString &topic : kTopics)
            m_topics.insert(topic, stripProtocol(rig.topic(topic)).toObject());
        m_recording = true;
        return true;
    }

    StepActual run(const QJsonObject &golden) {
        m_stateEvents = {};
        const QString command = golden.value(QStringLiteral("command")).toString();
        const QString step = golden.value(QStringLiteral("step")).toString();
        const qsizetype requestsAt = rig.sarvam.requests.size();
        const qsizetype eventsAt = rig.commands.events.size();
        StepActual actual;
        std::shared_ptr<Answer> answer;

        if (step == QLatin1String("the browser comes back")) {
            QNetworkAccessManager network;
            std::unique_ptr<QNetworkReply> page(network.get(
                QNetworkRequest(QUrl(QStringLiteral("http://127.0.0.1:51234/callback?code=back")))));
            const bool finished = QTest::qWaitFor([&] { return page->isFinished(); }, 4000);
            actual.timedOut = !finished;
            if (finished)
                actual.page = page->readAll();
        } else if (command == QLatin1String("clear_error")) {
            rig.notices.clearError();
            noteSignIn();
            Answer cleared;
            cleared.count = 1;
            cleared.ok = true;
            actual.reply = replyOf(cleared, signInView(rig));
        } else if (!rig.commands.handlers.contains(command)) {
            actual.missingCommand = true;
        } else {
            if (command == QLatin1String("google_signin"))
                QFile::remove(rig.root() + QStringLiteral("/browser"));
            answer = rig.call(command, commandArgs(command, golden.value(QStringLiteral("args")).toObject()));
            if (kSignInCommands.contains(command) && answer->count > 0)
                actual.reply = signInAnswer(*answer, rig.notices.current);
        }

        actual.timedOut = actual.timedOut || !settle(answer);
        actual.requests = sortedRequests(rig.sarvam.requests, requestsAt);
        actual.topics = topicDeltas(eventsAt);
        actual.state = m_stateEvents;
        actual.files = fileChanges(m_files, profileFiles(rig.root()));
        m_files = profileFiles(rig.root());

        if (answer && answer->count > 0 && actual.reply.isEmpty())
            actual.reply = replyOf(*answer, {});
        QFile browser(rig.root() + QStringLiteral("/browser"));
        if (browser.open(QIODevice::ReadOnly))
            actual.browser = QString::fromUtf8(browser.readAll());
        return actual;
    }

    AccountRig rig;

private:
    void noteSignIn() {
        const QJsonObject now = signInView(rig);
        const QJsonObject delta = changes(m_signIn, now);
        m_signIn = now;
        if (m_recording && !delta.isEmpty())
            m_stateEvents.append(QJsonObject{{QStringLiteral("state"), delta}});
    }

    QJsonObject topicDeltas(qsizetype from) {
        QJsonObject events;
        for (qsizetype i = from; i < rig.commands.events.size(); ++i) {
            const auto &event = rig.commands.events.at(i);
            if (!kTopics.contains(event.first))
                continue;
            const QJsonObject snapshot = stripProtocol(event.second).toObject();
            const QJsonObject delta = changes(m_topics.value(event.first), snapshot);
            m_topics.insert(event.first, snapshot);
            if (delta.isEmpty())
                continue;
            QJsonArray list = events.value(event.first).toArray();
            list.append(delta);
            events.insert(event.first, list);
        }
        return events;
    }

    bool settle(const std::shared_ptr<Answer> &answer) {
        QElapsedTimer quiet;
        QElapsedTimer total;
        quiet.start();
        total.start();
        qsizetype seen = -1;
        while (quiet.elapsed() < 300 && total.elapsed() < 8000) {
            QTest::qWait(20);
            const bool replyWait = answer && answer->count == 0;
            const qsizetype now = rig.commands.events.size() + rig.sarvam.requests.size() + (replyWait ? 0 : 1);
            if (now != seen || replyWait) {
                seen = now;
                quiet.restart();
            }
        }
        return !answer || answer->count > 0 || total.elapsed() < 8000;
    }

    QHash<QString, QJsonObject> m_topics;
    QJsonObject m_signIn;
    QJsonObject m_files;
    QJsonArray m_stateEvents;
    bool m_recording = false;
};

QJsonObject comparableReply(const QString &command, const QJsonObject &reply) {
    QJsonObject out = stripProtocol(reply).toObject();
    if (!kSignInCommands.contains(command) || !out.value(QStringLiteral("result")).isObject())
        return out;
    QJsonObject result = signInReply(out.value(QStringLiteral("result")).toObject());
    if (result.isEmpty())
        out.remove(QStringLiteral("result"));
    else
        out.insert(QStringLiteral("result"), result);
    return out;
}

QString mismatch(const QString &label, const QJsonValue &expected, const QJsonValue &actual) {
    if (expected == actual)
        return {};
    return label + "\n  expected " + pretty(expected) + "  actual " + pretty(actual);
}

QString compareStep(const QString &name, const QJsonObject &golden, const StepActual &raw, Normalizer &normalizer) {
    const QString command = golden.value(QStringLiteral("command")).toString();
    const QString step = golden.value(QStringLiteral("step")).toString();
    QStringList problems;
    if (raw.timedOut)
        problems.append(QStringLiteral("timed out"));
    if (raw.missingCommand)
        problems.append(QStringLiteral("no handler for ") + command);

    QJsonObject wrapped{{QStringLiteral("events"), raw.topics},
                        {QStringLiteral("files"), raw.files},
                        {QStringLiteral("reply"), raw.reply},
                        {QStringLiteral("requests"), raw.requests},
                        {QStringLiteral("state"), raw.state}};
    wrapped = normalizer(wrapped).toObject();
    const StepActual actual = [&] {
        StepActual copy = raw;
        copy.topics = wrapped.value(QStringLiteral("events")).toObject();
        copy.files = wrapped.value(QStringLiteral("files")).toObject();
        copy.reply = wrapped.value(QStringLiteral("reply")).toObject();
        copy.requests = wrapped.value(QStringLiteral("requests")).toArray();
        copy.state = wrapped.value(QStringLiteral("state")).toArray();
        return copy;
    }();

    const QJsonObject expectedReply = comparableReply(command, golden.value(QStringLiteral("reply")).toObject());
    const QJsonObject gotReply = comparableReply(command, actual.reply);
    if (const QString diff = mismatch(QStringLiteral("reply"), expectedReply, gotReply); !diff.isEmpty())
        problems.append(diff);

    QJsonObject expectedTopics;
    const QJsonObject goldenEvents = golden.value(QStringLiteral("events")).toObject();
    for (const QString &topic : kTopics) {
        if (goldenEvents.contains(topic))
            expectedTopics.insert(topic, goldenEvents.value(topic));
    }
    if (const QString diff = mismatch(QStringLiteral("topics"), expectedTopics, actual.topics); !diff.isEmpty())
        problems.append(diff);

    const QJsonArray expectedState = stripProtocol(goldenEvents.value(QStringLiteral("state"))).toArray();
    if (const QString diff = mismatch(QStringLiteral("sign-in"), expectedState, actual.state); !diff.isEmpty())
        problems.append(diff);

    const QJsonArray expectedRequests = golden.value(QStringLiteral("requests")).toArray();
    if (const QString diff = mismatch(QStringLiteral("requests"), expectedRequests, actual.requests); !diff.isEmpty())
        problems.append(diff);

    QJsonObject expectedSession;
    const QJsonObject goldenFiles = golden.value(QStringLiteral("files")).toObject();
    if (goldenFiles.contains(QStringLiteral("data/session.json")))
        expectedSession.insert(QStringLiteral("data/session.json"), goldenFiles.value(QStringLiteral("data/session.json")));
    QJsonObject gotSession;
    if (actual.files.contains(QStringLiteral("data/session.json")))
        gotSession.insert(QStringLiteral("data/session.json"), actual.files.value(QStringLiteral("data/session.json")));
    if (const QString diff = mismatch(QStringLiteral("session.json"), expectedSession, gotSession); !diff.isEmpty())
        problems.append(diff);

    const QStringList knownFiles{QStringLiteral("data/session.json"), QStringLiteral("data/deletion.sqlite")};
    for (const QString &name : actual.files.keys()) {
        if (!knownFiles.contains(name))
            problems.append(QStringLiteral("unexpected file ") + name);
    }
    for (const QString &name : goldenFiles.keys()) {
        if (!knownFiles.contains(name))
            problems.append(QStringLiteral("golden file not compared: ") + name);
    }

    if (goldenFiles.contains(QStringLiteral("data/deletion.sqlite"))) {
        if (const QString diff = mismatch(QStringLiteral("deletion.sqlite"),
                                          goldenFiles.value(QStringLiteral("data/deletion.sqlite")),
                                          actual.files.value(QStringLiteral("data/deletion.sqlite")));
            !diff.isEmpty())
            problems.append(diff);
    }

    if (command == QLatin1String("google_signin") && actual.browser != QLatin1String(kGoogleUrl))
        problems.append(QStringLiteral("browser url\n  expected ") + QLatin1String(kGoogleUrl) + QStringLiteral("\n  actual ")
                        + actual.browser);
    if (step == QLatin1String("the browser comes back") && !actual.page.contains("You are signed in."))
        problems.append(QStringLiteral("loopback page did not say the person is signed in"));

    if (problems.isEmpty())
        return {};
    return name + " / " + step + "\n" + problems.join(QStringLiteral("\n"));
}

QString replay(const QString &name, bool signedIn) {
    QFile file(QStringLiteral(KIVI_TEST_DATA_DIR "/golden/") + name + QStringLiteral(".json"));
    if (!file.open(QIODevice::ReadOnly))
        return QStringLiteral("no golden ") + file.fileName();
    const QJsonArray steps = QJsonDocument::fromJson(file.readAll()).array();
    Player player;
    if (!player.open(signedIn))
        return name + QStringLiteral(": could not start");
    Normalizer normalizer(player.rig.root());
    QStringList problems;
    for (const QJsonValue &value : steps) {
        const QJsonObject golden = value.toObject();
        const QString problem = compareStep(name, golden, player.run(golden), normalizer);
        if (!problem.isEmpty())
            problems.append(problem);
    }
    return problems.join(QStringLiteral("\n\n"));
}

} // namespace

class AccountGoldenTests : public QObject {
    Q_OBJECT

private slots:
    void passwordSignIn() {
        const QString problem = replay(QStringLiteral("sign_in_password"), false);
        QVERIFY2(problem.isEmpty(), qPrintable(problem));
    }

    void emailCodeSignIn() {
        const QString problem = replay(QStringLiteral("sign_in_email_code"), false);
        QVERIFY2(problem.isEmpty(), qPrintable(problem));
    }

    void googleSignIn() {
        const QString problem = replay(QStringLiteral("sign_in_google"), false);
        QVERIFY2(problem.isEmpty(), qPrintable(problem));
    }

    void privacyChanges() {
        const QString problem = replay(QStringLiteral("privacy"), true);
        QVERIFY2(problem.isEmpty(), qPrintable(problem));
    }

    void styleChanges() {
        const QString problem = replay(QStringLiteral("styles"), true);
        QVERIFY2(problem.isEmpty(), qPrintable(problem));
    }

    void shortcutChanges() {
        const QString problem = replay(QStringLiteral("shortcuts"), true);
        QVERIFY2(problem.isEmpty(), qPrintable(problem));
    }

    void memoryChanges() {
        const QString problem = replay(QStringLiteral("memory"), true);
        QVERIFY2(problem.isEmpty(), qPrintable(problem));
    }

    void usageRead() {
        const QString problem = replay(QStringLiteral("usage"), true);
        QVERIFY2(problem.isEmpty(), qPrintable(problem));
    }
};

QTEST_GUILESS_MAIN(AccountGoldenTests)
#include "account_golden_tests.moc"
