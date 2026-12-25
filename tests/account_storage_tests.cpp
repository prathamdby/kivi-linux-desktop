// How the sign-in is written: what happens when it cannot be, when the keyring
// is slow or will not answer, and what order changes reach it in.

#include <QCryptographicHash>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QSocketNotifier>
#include <QTimer>
#include <QtTest>

#include <sys/inotify.h>
#include <sys/stat.h>
#include <unistd.h>

#include "account/session_store.h"
#include "core/paths.h"

#include "support/fake_account.h"
#include "support/fake_keyring.h"
#include "support/fake_secret_service.h"

using namespace support;

namespace {

const QString kCannotSave = QStringLiteral("Could not save your sign-in.");

QString authKey(const QString &sessionFile) {
    const QByteArray hash = QCryptographicHash::hash(QFileInfo(sessionFile).absoluteFilePath().toUtf8(),
                                                     QCryptographicHash::Sha256);
    return QStringLiteral("auth-") + QString::fromLatin1(hash.toHex().left(20));
}

// A directory where the session file goes: nothing can be written there.
bool blockSessionFile(const AccountRig &rig) {
    QFile::remove(rig.sessionFile());
    return QDir().mkpath(rig.sessionFile());
}

QJsonObject credentials() {
    return {{QStringLiteral("email"), QStringLiteral("demo@example.com")},
            {QStringLiteral("password"), QStringLiteral("secret")}};
}

// Whoever signs in with a password now is another person.
void answerAsSomeoneElse(AccountRig &rig) {
    rig.sarvam.respond = [](const FakeSarvam::Request &request) {
        FakeSarvam::Response response = fakeKivi(request);
        if (request.path.startsWith("/identity/sessions/whoami"))
            response.body.replace("user-1", "user-2");
        if (request.method == "POST" && request.path.startsWith("/identity/self-service/login"))
            response.body.replace("session-token", "token-of-user-2");
        return response;
    };
}

struct Token {
    bool answered = false;
    bool ok = false;
};

std::shared_ptr<Token> refresh(AccountRig &rig) {
    auto token = std::make_shared<Token>();
    rig.account->refreshBearer(rig.account.get(), [token](bool ok, const QString &, const QString &) {
        token->answered = true;
        token->ok = ok;
    });
    return token;
}

// An account whose sign-in is kept in a fake keyring.
struct KeyringRig {
    AccountRig rig;
    ScopedEnv secrets{"KIVI_DISABLE_SECRET_SERVICE", "0"};
    FakeKeyring keyring{rig.root()};
    ScopedEnv path{"PATH", keyring.path()};

    QString key() const { return authKey(rig.sessionFile()); }
    QByteArray entry() const { return keyring.value(key()); }
    // Signed in, with the sign-in moved into the keyring.
    bool startSignedIn() {
        if (!keyring.install() || !rig.seedSession() || !rig.start())
            return false;
        return QTest::qWaitFor([this] { return !QFile::exists(rig.sessionFile()); });
    }
    // Started again, as at login, with the keyring still locked.
    bool restartLocked() {
        rig.timings.store.keyringRecheck = 50;
        if (!startSignedIn() || !keyring.become("locked"))
            return false;
        rig.restart();
        return !rig.account->signInState().signedIn;
    }
    bool unlock(FakeSecretService &service) {
        service.locked = false;
        return keyring.become("");
    }
    // So that a Google sign-in waits until it is given up.
    bool openABrowserThatStaysAway() {
        return writeExecutable(rig.root() + "/bin/xdg-open", "#!/bin/sh\n");
    }
};

// The longest the event loop went without running.
class Stalls : public QObject {
public:
    Stalls() {
        m_since.start();
        connect(&m_tick, &QTimer::timeout, this, [this] { m_longest = qMax(m_longest, m_since.restart()); });
        m_tick.start(10);
    }
    qint64 longest() const { return m_longest; }

private:
    QTimer m_tick;
    QElapsedTimer m_since;
    qint64 m_longest = 0;
};

} // namespace

class AccountStorageTests : public QObject {
    Q_OBJECT

private slots:
    void aSignInThatCannotBeWrittenLeavesNobodySignedIn() {
        AccountRig rig;
        QVERIFY(rig.start());
        QVERIFY(blockSessionFile(rig));
        rig.call("login_password", credentials());
        QTRY_COMPARE(rig.notices.current, kCannotSave);
        QTest::qWait(100);
        QVERIFY(!rig.account->signInState().signedIn);
        QVERIFY(!rig.account->signInState().busy);
        QVERIFY(!rig.account->scope());
        QCOMPARE(rig.take.scopeChanges, 0);
        // The sign-in itself, and nothing of the account behind it.
        QCOMPARE(rig.sarvam.requests.size(), 4);
    }

    void aSignInThatCannotBeWrittenKeepsTheAccountThatWasThere() {
        AccountRig rig;
        QVERIFY(rig.seedSession());
        QVERIFY(rig.start());
        QTest::qWait(300);
        QVERIFY(blockSessionFile(rig));
        answerAsSomeoneElse(rig);
        rig.sarvam.requests.clear();
        rig.call("login_password", credentials());
        QTRY_COMPARE(rig.notices.current, kCannotSave);
        QTest::qWait(100);
        QCOMPARE(rig.account->scope()->userId, QStringLiteral("user-1"));
        QCOMPARE(rig.account->signInState().email, QStringLiteral("demo@example.com"));
        QCOMPARE(rig.take.scopeChanges, 0);
        QCOMPARE(rig.sarvam.requests.size(), 4);
    }

    void aRefreshedTokenThatCannotBeWrittenSignsNobodyOut() {
        AccountRig rig;
        QVERIFY(rig.seedSession());
        QVERIFY(rig.start());
        QVERIFY(blockSessionFile(rig));
        const auto token = refresh(rig);
        QTRY_VERIFY(token->answered);
        QVERIFY(token->ok);
        QVERIFY(rig.account->signInState().signedIn);
        QVERIFY(rig.notices.history.isEmpty());
    }

    void aSlowKeyringDoesNotHoldUpTheService() {
        KeyringRig kept;
        QVERIFY(kept.startSignedIn());
        QTest::qWait(300);
        QVERIFY(kept.keyring.become("slowstore"));
        Stalls stalls;
        const int stores = kept.keyring.calls("store");
        const auto token = refresh(kept.rig);
        QTRY_VERIFY(token->answered);
        QTRY_COMPARE(kept.keyring.calls("store"), stores + 1);
        kept.rig.call("sign_out");
        QTRY_VERIFY(!QFile::exists(kept.keyring.item(kept.key())));
        QVERIFY2(stalls.longest() < 400, qPrintable(QString::number(stalls.longest())));
    }

    void signingOutIsNotOvertakenByAnOlderSave() {
        KeyringRig kept;
        QVERIFY(kept.startSignedIn());
        QTest::qWait(300);
        QVERIFY(kept.keyring.become("slowstore"));
        const auto token = refresh(kept.rig);
        QTRY_VERIFY(token->answered);
        kept.rig.call("sign_out");
        QVERIFY(!kept.rig.account->signInState().signedIn);
        QTest::qWait(1500);
        QVERIFY(!QFile::exists(kept.keyring.item(kept.key())));
        QVERIFY(!QFile::exists(kept.rig.sessionFile()));
        QVERIFY(kept.rig.topic("privacy").value("localWarning").toString().isEmpty());
    }

    void quittingFinishesASignOutStillWaiting() {
        KeyringRig kept;
        QVERIFY(kept.startSignedIn());
        QTest::qWait(300);
        QVERIFY(kept.keyring.become("slowstore"));
        const auto token = refresh(kept.rig);
        QTRY_VERIFY(token->answered);
        kept.rig.call("sign_out");
        kept.rig.restart();
        QVERIFY(!kept.rig.account->signInState().signedIn);
        QVERIFY(!QFile::exists(kept.keyring.item(kept.key())));
    }

    void aSignInIsNotTheSessionUntilItIsKept() {
        KeyringRig kept;
        QVERIFY(kept.keyring.install());
        QVERIFY(kept.rig.start());
        QVERIFY(kept.keyring.become("slowstore"));
        kept.rig.call("login_password", credentials());
        QTRY_COMPARE(kept.keyring.calls("store"), 1);
        QVERIFY(!kept.rig.account->signInState().signedIn);
        QVERIFY(kept.rig.account->signInState().busy);
        QTRY_VERIFY(kept.rig.account->signInState().signedIn);
        QVERIFY(!kept.entry().isEmpty());
        QVERIFY(!QFile::exists(kept.rig.sessionFile()));
    }

    void signingOutWhileASignInIsBeingKeptStaysSignedOut() {
        KeyringRig kept;
        QVERIFY(kept.keyring.install());
        QVERIFY(kept.rig.start());
        QVERIFY(kept.keyring.become("slowstore"));
        kept.rig.call("login_password", credentials());
        QTRY_COMPARE(kept.keyring.calls("store"), 1);
        kept.rig.call("sign_out");
        QTest::qWait(1500);
        QVERIFY(!kept.rig.account->signInState().signedIn);
        QVERIFY(!QFile::exists(kept.keyring.item(kept.key())));
        QVERIFY(kept.rig.notices.history.isEmpty());
    }

    void aDroppedSignInPutsTheOldAccountBack() {
        KeyringRig kept;
        QVERIFY(kept.startSignedIn());
        QTest::qWait(300);
        answerAsSomeoneElse(kept.rig);
        QVERIFY(kept.keyring.become("slowstore"));
        const int stores = kept.keyring.calls("store");
        kept.rig.call("login_password", credentials());
        QTRY_COMPARE(kept.keyring.calls("store"), stores + 1);
        kept.rig.call("otp_request", {{"email", "not an address"}});
        QTest::qWait(1800);
        QCOMPARE(kept.rig.account->scope()->userId, QStringLiteral("user-1"));
        QVERIFY(kept.entry().contains("\"user-1\""));
    }

    void aDroppedSignInNeverComesBackEvenIfTheOldOneCannotBeWritten() {
        KeyringRig kept;
        QVERIFY(kept.startSignedIn());
        QTest::qWait(300);
        answerAsSomeoneElse(kept.rig);
        QVERIFY(kept.keyring.become("slowstore"));
        const int stores = kept.keyring.calls("store");
        kept.rig.call("login_password", credentials());
        QTRY_COMPARE(kept.keyring.calls("store"), stores + 1);
        QTest::qWait(200);
        QVERIFY(kept.keyring.become("nostore"));
        QVERIFY(blockSessionFile(kept.rig));
        kept.rig.call("otp_request", {{"email", "not an address"}});
        QTest::qWait(1800);
        kept.rig.restart();
        QVERIFY(!kept.rig.account->scope() || kept.rig.account->scope()->userId != QLatin1String("user-2"));
    }

    void signingInAgainWhileSigningOutDoesNotWarn() {
        KeyringRig kept;
        QVERIFY(kept.startSignedIn());
        QTest::qWait(300);
        QVERIFY(kept.keyring.become("slowstore"));
        const auto token = refresh(kept.rig);
        QTRY_VERIFY(token->answered);
        kept.rig.commands.events.clear();
        kept.rig.call("sign_out");
        kept.rig.call("login_password", credentials());
        QTRY_VERIFY(kept.rig.account->signInState().signedIn);
        for (const auto &[topic, state] : std::as_const(kept.rig.commands.events))
            QVERIFY2(state.value("localWarning").toString().isEmpty(), qPrintable(topic));
    }

    void aKeyringThatHidesTheSignInAtSignOutIsReported() {
        KeyringRig kept;
        QVERIFY(kept.startSignedIn());
        QTest::qWait(300);
        QVERIFY(kept.keyring.become("hidden"));
        kept.rig.call("sign_out");
        QTRY_VERIFY(kept.rig.topic("privacy").value("localWarning").toString().contains("sign-in"));
    }

    void signingOutAfterAKeyringThatCouldNotBeReadIsReported() {
        KeyringRig kept;
        QVERIFY(kept.keyring.install());
        QVERIFY(kept.keyring.become("fail"));
        QVERIFY(kept.rig.start());
        QVERIFY(kept.keyring.become("hidden"));
        kept.rig.call("sign_out");
        QTRY_VERIFY(kept.rig.topic("privacy").value("localWarning").toString().contains("sign-in"));
    }

    void anOldTokenDoesNotReplaceTheSignInBeingKept() {
        KeyringRig kept;
        QVERIFY(kept.startSignedIn());
        QTest::qWait(300);
        answerAsSomeoneElse(kept.rig);
        QVERIFY(kept.keyring.become("slowstore"));
        const int stores = kept.keyring.calls("store");
        kept.rig.call("login_password", credentials());
        QTRY_COMPARE(kept.keyring.calls("store"), stores + 1);
        const auto token = refresh(kept.rig);
        QTRY_VERIFY(token->answered);
        QTRY_COMPARE(kept.rig.account->scope()->userId, QStringLiteral("user-2"));
        QTest::qWait(1500);
        QVERIFY(kept.entry().contains("token-of-user-2"));
    }

    void aLockedKeyringAtSignOutIsReported() {
        KeyringRig kept;
        QVERIFY(kept.startSignedIn());
        QTest::qWait(300);
        QVERIFY(kept.keyring.become("locked"));
        kept.rig.call("sign_out");
        QVERIFY(!kept.rig.account->signInState().signedIn);
        QTRY_VERIFY(kept.rig.topic("privacy").value("localWarning").toString().contains("sign-in"));
    }

    void anOwedDeletionFinishedAtSignOutDoesNotHideThatTheSignInStayed() {
        AccountRig rig;
        QVERIFY(rig.seedSession());
        QVERIFY(rig.start());
        QTest::qWait(300);
        {
            DeletionLedger ledger(rig.ledgerFile(), rig.wipeOwedFile());
            DeletionPurge accepted;
            QVERIFY(ledger.applyCompleted(QStringLiteral("user-1"), QStringLiteral("deletion-1"),
                                          QDateTime::currentDateTimeUtc(), {}, {}, &accepted));
        }
        QVERIFY(blockSessionFile(rig));
        rig.call("sign_out");
        QTRY_VERIFY(rig.topic("privacy").value("localWarning").toString().contains("sign-in"));
    }

    void aSignInLeftInTheFileIsNewerThanTheKeyring() {
        KeyringRig kept;
        QVERIFY(kept.keyring.install());
        QVERIFY(kept.rig.seedSession());
        QByteArray older = readAll(kept.rig.sessionFile());
        older.replace("user-1", "user-0");
        QVERIFY(write(kept.keyring.item(kept.key()), older));
        const QByteArray newer = readAll(kept.rig.sessionFile());
        QVERIFY(kept.rig.start());
        QCOMPARE(kept.rig.account->scope()->userId, QStringLiteral("user-1"));
        QTRY_COMPARE(kept.entry(), newer);
        QTRY_VERIFY(!QFile::exists(kept.rig.sessionFile()));
    }

    void aSignInBehindALockedKeyringArrivesWhenItOpens() {
        FakeSecretService service;
        if (!service.join())
            QSKIP("needs a session bus without a keyring");
        KeyringRig kept;
        QVERIFY(kept.restartLocked());
        const int lookups = kept.keyring.calls("lookup");
        const int changes = kept.rig.take.scopeChanges;
        QTRY_VERIFY(service.asked >= 3);
        QCOMPARE(kept.keyring.calls("lookup"), lookups);

        QVERIFY(kept.unlock(service));
        QTRY_VERIFY(kept.rig.account->signInState().signedIn);
        QCOMPARE(kept.rig.account->scope()->userId, QStringLiteral("user-1"));
        QCOMPARE(kept.rig.topic("privacy").value("localWarning").toString(), QString());
        QCOMPARE(kept.rig.take.scopeChanges, changes + 1);
        QCOMPARE(kept.keyring.calls("lookup"), lookups + 1);
        const int asked = service.asked;
        QTest::qWait(300);
        QCOMPARE(service.asked, asked);
    }

    void aSignInHeldByAnotherLockedCollectionIsNotAskedFor() {
        FakeSecretService service;
        if (!service.join())
            QSKIP("needs a session bus without a keyring");
        service.itemLockedElsewhere = true;
        KeyringRig kept;
        QVERIFY(kept.restartLocked());
        const int lookups = kept.keyring.calls("lookup");

        service.locked = false;
        QTRY_VERIFY(service.asked >= 3);
        QCOMPARE(kept.keyring.calls("lookup"), lookups);
        service.itemLockedElsewhere = false;
        QVERIFY(kept.unlock(service));
        QTRY_VERIFY(kept.rig.account->signInState().signedIn);
    }

    void aSignInDuringTheWaitWins() {
        FakeSecretService service;
        if (!service.join())
            QSKIP("needs a session bus without a keyring");
        KeyringRig kept;
        QVERIFY(kept.restartLocked());
        answerAsSomeoneElse(kept.rig);
        kept.rig.call("login_password", credentials());
        QTRY_VERIFY(kept.rig.account->signInState().signedIn);
        const int asked = service.asked;
        const int lookups = kept.keyring.calls("lookup");

        QVERIFY(kept.unlock(service));
        QTest::qWait(300);
        QCOMPARE(kept.rig.account->scope()->userId, QStringLiteral("user-2"));
        QCOMPARE(service.asked, asked);
        QCOMPARE(kept.keyring.calls("lookup"), lookups);
    }

    void aSignInAbandonedDuringTheWaitDoesNotEndIt() {
        FakeSecretService service;
        if (!service.join())
            QSKIP("needs a session bus without a keyring");
        KeyringRig kept;
        QVERIFY(kept.restartLocked());
        QVERIFY(kept.openABrowserThatStaysAway());
        kept.rig.call("google_signin");
        QTRY_VERIFY(kept.rig.account->signInState().oauthPending);
        kept.rig.call("google_cancel");
        QVERIFY(!kept.rig.account->signInState().busy);

        QVERIFY(kept.unlock(service));
        QTRY_VERIFY(kept.rig.account->signInState().signedIn);
        QCOMPARE(kept.rig.account->scope()->userId, QStringLiteral("user-1"));
    }

    void aKeyringThatOpensDuringASignInIsReadOnceItIsAbandoned() {
        FakeSecretService service;
        if (!service.join())
            QSKIP("needs a session bus without a keyring");
        KeyringRig kept;
        QVERIFY(kept.restartLocked());
        QVERIFY(kept.openABrowserThatStaysAway());
        kept.rig.call("google_signin");
        QTRY_VERIFY(kept.rig.account->signInState().oauthPending);
        const int lookups = kept.keyring.calls("lookup");

        QVERIFY(kept.unlock(service));
        const int asked = service.asked;
        QTRY_VERIFY(service.asked >= asked + 3);
        QVERIFY(!kept.rig.account->signInState().signedIn);
        QVERIFY(kept.rig.account->signInState().oauthPending);
        QCOMPARE(kept.keyring.calls("lookup"), lookups);

        kept.rig.call("google_cancel");
        QTRY_VERIFY(kept.rig.account->signInState().signedIn);
        QCOMPARE(kept.rig.account->scope()->userId, QStringLiteral("user-1"));
    }

    void aKeyringThatOpensDuringASignInLeavesTheNewOne() {
        FakeSecretService service;
        if (!service.join())
            QSKIP("needs a session bus without a keyring");
        KeyringRig kept;
        QVERIFY(kept.restartLocked());
        answerAsSomeoneElse(kept.rig);
        kept.rig.sarvam.respond = [someoneElse = kept.rig.sarvam.respond](const FakeSarvam::Request &request) {
            FakeSarvam::Response response = someoneElse(request);
            if (request.path.startsWith("/identity/sessions/whoami"))
                response.delayMs = 800;
            return response;
        };
        const int lookups = kept.keyring.calls("lookup");
        kept.rig.call("login_password", credentials());

        QVERIFY(kept.unlock(service));
        const int asked = service.asked;
        QTRY_VERIFY(service.asked >= asked + 3);
        QVERIFY(!kept.rig.account->signInState().signedIn);
        QTRY_VERIFY(kept.rig.account->signInState().signedIn);
        QCOMPARE(kept.rig.account->scope()->userId, QStringLiteral("user-2"));
        const int afterwards = service.asked;
        QTest::qWait(300);
        QCOMPARE(service.asked, afterwards);
        QCOMPARE(kept.keyring.calls("lookup"), lookups);
        QCOMPARE(kept.rig.account->scope()->userId, QStringLiteral("user-2"));
    }

    void aSignInFoundWhileACodeIsAwaitedDropsTheCode() {
        FakeSecretService service;
        if (!service.join())
            QSKIP("needs a session bus without a keyring");
        KeyringRig kept;
        QVERIFY(kept.restartLocked());
        kept.rig.call("otp_request", {{QStringLiteral("email"), QStringLiteral("demo@example.com")}});
        QTRY_VERIFY(kept.rig.account->signInState().otpSent);

        QVERIFY(kept.unlock(service));
        QTRY_VERIFY(kept.rig.account->signInState().signedIn);
        QVERIFY(!kept.rig.account->signInState().otpSent);
        QCOMPARE(kept.rig.account->signInState().pendingEmail, QString());
    }

    // Reading the keyring before the queued changes are made would bring back
    // what they are about to replace.
    void nothingIsReadWhileADroppedSignInIsStillBeingWritten() {
        FakeSecretService service;
        if (!service.join())
            QSKIP("needs a session bus without a keyring");
        KeyringRig kept;
        QVERIFY(kept.restartLocked());
        answerAsSomeoneElse(kept.rig);
        QVERIFY(kept.keyring.become("slowstore"));
        const int stores = kept.keyring.calls("store");
        kept.rig.call("login_password", credentials());
        QTRY_COMPARE(kept.keyring.calls("store"), stores + 1);

        service.locked = false;
        kept.rig.call("otp_request", {{QStringLiteral("email"), QStringLiteral("demo@example.com")}});
        QTest::qWait(1500);
        QVERIFY(!kept.rig.account->signInState().signedIn);
        QVERIFY(!QFile::exists(kept.keyring.item(kept.key())));
    }

    void aSignOutDuringTheWaitStaysSignedOut() {
        FakeSecretService service;
        if (!service.join())
            QSKIP("needs a session bus without a keyring");
        KeyringRig kept;
        QVERIFY(kept.restartLocked());
        kept.rig.call("sign_out");
        QTRY_VERIFY(kept.rig.topic("privacy").value("localWarning").toString().contains("sign-in"));
        const int asked = service.asked;

        QVERIFY(kept.unlock(service));
        QTest::qWait(300);
        QVERIFY(!kept.rig.account->signInState().signedIn);
        QCOMPARE(service.asked, asked);
    }

    // The file is protected before it holds anything, never afterwards.
    void theSessionFileIsNeverReadableByOthers() {
        QTemporaryDir dir;
        const QString path = dir.path() + "/session.json";
        const int watcher = inotify_init1(IN_NONBLOCK);
        QVERIFY(watcher >= 0);
        QVERIFY(inotify_add_watch(watcher, QFile::encodeName(dir.path()).constData(),
                                  IN_CREATE | IN_MOVED_TO | IN_ATTRIB) >= 0);
        const mode_t mask = umask(0);
        kivi::account::SessionStore store(path);
        kivi::account::Credentials who;
        who.sessionToken = QStringLiteral("session-token");
        store.save(who);
        store.save(who);
        umask(mask);

        bool there = false;
        QStringList changedAfterwards;
        alignas(inotify_event) char buffer[4096];
        for (ssize_t length = ::read(watcher, buffer, sizeof buffer); length > 0;
             length = ::read(watcher, buffer, sizeof buffer)) {
            for (ssize_t at = 0; at < length;) {
                const auto *event = reinterpret_cast<const inotify_event *>(buffer + at);
                if (QString::fromUtf8(event->name) == QLatin1String("session.json")) {
                    if (event->mask & (IN_CREATE | IN_MOVED_TO))
                        there = true;
                    else if (there)
                        changedAfterwards << QStringLiteral("permissions");
                }
                at += static_cast<ssize_t>(sizeof(inotify_event) + event->len);
            }
        }
        ::close(watcher);
        QVERIFY(there);
        QCOMPARE(changedAfterwards, QStringList());
        QCOMPARE(QFile::permissions(path) & (QFile::ReadGroup | QFile::ReadOther), QFile::Permissions());
    }
};

QTEST_MAIN(AccountStorageTests)
#include "account_storage_tests.moc"
