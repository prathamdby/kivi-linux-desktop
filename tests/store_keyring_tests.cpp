#include "store/clipboard.h"
#include "store/securestore.h"

#include "support/fake_keyring.h"

#include <QDBusConnection>
#include <QDBusObjectPath>
#include <QDir>
#include <QTest>

#include <unistd.h>

using namespace Qt::StringLiterals;
using support::readAll;
using support::ScopedEnv;

namespace {

struct Machine {
    QTemporaryDir dir;
    support::FakeKeyring tool{dir.path()};
    ScopedEnv data{"KIVI_DATA_DIR", (dir.path() + u"/data"_s).toUtf8()};
    ScopedEnv secrets{"KIVI_DISABLE_SECRET_SERVICE", "0"};
    ScopedEnv path{"PATH", tool.path()};

    bool install() { return tool.install(); }
    bool keyring(const QByteArray &mode) { return tool.become(mode); }
    QString history() const { return dir.path() + u"/data/clipboard-history.json"_s; }
    QByteArray keyringKey() const { return tool.value(u"data-key-clipboard"_s); }
    bool forgetKeyringKey() const { return QFile::remove(tool.item(u"data-key-clipboard"_s)); }
    QString fileKey() const { return dir.path() + u"/data/keys/clipboard.key"_s; }
};

QStringList texts(const Kivi::ClipboardHistory &history) {
    QStringList result;
    for (const QVariant &row : history.rows())
        result << row.toMap().value(u"text"_s).toString();
    return result;
}

void record(const Machine &machine, const QString &text) {
    Kivi::ClipboardHistory history(machine.history());
    history.setOwner(u"user-a"_s);
    history.recordText(text);
}

QStringList stored(const Machine &machine) {
    Kivi::ClipboardHistory history(machine.history());
    history.setOwner(u"user-a"_s);
    return texts(history);
}

class SecretCollection : public QObject {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.Secret.Collection")
    Q_PROPERTY(bool Locked READ locked)

public:
    bool isLocked = true;
    bool locked() const { return isLocked; }
};

class SecretService : public QObject {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.Secret.Service")

public slots:
    QDBusObjectPath ReadAlias(const QString &) { return QDBusObjectPath(u"/org/freedesktop/secrets/collection/login"_s); }
};

// Stands in for the secret service on the session bus, locked until told not to
// be. secret-tool itself is the fake one.
struct Bus {
    SecretService service;
    SecretCollection collection;
    QDBusConnection bus = QDBusConnection::sessionBus();

    bool join() {
        return bus.isConnected() && bus.registerService(u"org.freedesktop.secrets"_s)
               && bus.registerObject(u"/org/freedesktop/secrets"_s, &service, QDBusConnection::ExportAllSlots)
               && bus.registerObject(u"/org/freedesktop/secrets/collection/login"_s, &collection,
                                     QDBusConnection::ExportAllProperties);
    }
    ~Bus() { bus.unregisterService(u"org.freedesktop.secrets"_s); }
};

Kivi::Timings soon() {
    Kivi::Timings timings;
    timings.store.keyringRecheck = 50;
    return timings;
}

} // namespace

class StoreKeyringTests : public QObject {
    Q_OBJECT

private slots:
    void aKeyringThatCannotBeReadChangesNothing_data() {
        QTest::addColumn<QByteArray>("mode");
        QTest::newRow("too slow") << QByteArray("slow");
        QTest::newRow("broken") << QByteArray("fail");
        QTest::newRow("locked") << QByteArray("locked");
    }

    void aKeyringThatCannotBeReadChangesNothing() {
        QFETCH(QByteArray, mode);
        Bus bus;
        if (!bus.join())
            QSKIP("needs a session bus without a keyring");
        Machine machine;
        QVERIFY(machine.install());
        bus.collection.isLocked = false;
        record(machine, u"before"_s);
        bus.collection.isLocked = true;
        const QByteArray key = machine.keyringKey();
        const QByteArray file = readAll(machine.history());
        QVERIFY(!key.isEmpty());

        QVERIFY(machine.keyring(mode));
        Kivi::ClipboardHistory history(machine.history(), soon());
        history.setOwner(u"user-a"_s);
        history.recordText(u"while away"_s);
        QCOMPARE(texts(history), QStringList{u"while away"_s});
        QVERIFY(!history.persistenceError().isEmpty());
        QCOMPARE(machine.keyringKey(), key);
        QCOMPARE(readAll(machine.history()), file);
        QVERIFY(!QFile::exists(machine.fileKey()));

        // While it says it is locked, nothing asks it.
        QVERIFY(machine.keyring(""));
        const int calls = machine.tool.calls(u"lookup"_s) + machine.tool.calls(u"search"_s);
        QTest::qWait(200);
        QCOMPARE(machine.tool.calls(u"lookup"_s) + machine.tool.calls(u"search"_s), calls);
        QCOMPARE(readAll(machine.history()), file);

        // Once it is open again, what was copied is saved without another copy.
        bus.collection.isLocked = false;
        QTRY_VERIFY(history.persistenceError().isEmpty());
        QCOMPARE(stored(machine), QStringList({u"while away"_s, u"before"_s}));
        history.recordText(u"after"_s);
        QCOMPARE(texts(history), QStringList({u"after"_s, u"while away"_s, u"before"_s}));
        QVERIFY(history.persistenceError().isEmpty());
        QCOMPARE(machine.keyringKey(), key);
        QCOMPARE(stored(machine), QStringList({u"after"_s, u"while away"_s, u"before"_s}));
    }

    void aKeyringThatFailsFirstGetsItsKeyLater() {
        Machine machine;
        QVERIFY(machine.install());
        QVERIFY(machine.keyring("fail"));
        record(machine, u"first"_s);
        QVERIFY(!QFile::exists(machine.fileKey()));
        QVERIFY(!QFile::exists(machine.history()));

        QVERIFY(machine.keyring(""));
        record(machine, u"second"_s);
        QVERIFY(!machine.keyringKey().isEmpty());
        QCOMPARE(stored(machine), QStringList{u"second"_s});
    }

    void dataWrittenWithAFileKeyStaysReadable() {
        Machine machine;
        QVERIFY(machine.install());
        QVERIFY(machine.keyring("none"));
        record(machine, u"from the file key"_s);
        const QByteArray key = readAll(machine.fileKey());
        QCOMPARE(key.size(), 32);

        QVERIFY(machine.keyring(""));
        QCOMPARE(stored(machine), QStringList{u"from the file key"_s});
        record(machine, u"with a keyring now"_s);
        QCOMPARE(stored(machine), QStringList({u"with a keyring now"_s, u"from the file key"_s}));
        QCOMPARE(readAll(machine.fileKey()), key);
        QVERIFY(machine.keyringKey().isEmpty());

        QVERIFY(machine.keyring("slow"));
        QCOMPARE(stored(machine), QStringList({u"with a keyring now"_s, u"from the file key"_s}));
    }

    void aLostKeyIsReplacedByTheNextCopy() {
        Machine machine;
        QVERIFY(machine.install());
        record(machine, u"before"_s);
        QVERIFY(machine.forgetKeyringKey());

        Kivi::ClipboardHistory history(machine.history());
        history.setOwner(u"user-a"_s);
        QVERIFY(!history.persistenceError().isEmpty());
        history.recordText(u"after"_s);
        QVERIFY(history.persistenceError().isEmpty());
        QCOMPARE(stored(machine), QStringList{u"after"_s});
    }

    void aKeyIsNotLostWhileThereIsNoKeyringToAsk() {
        Machine machine;
        QVERIFY(machine.install());
        record(machine, u"before"_s);
        const QByteArray file = readAll(machine.history());
        {
            const ScopedEnv gone("KIVI_DISABLE_SECRET_SERVICE", "1");
            record(machine, u"after"_s);
        }
        QCOMPARE(readAll(machine.history()), file);
        QVERIFY(!QFile::exists(machine.fileKey()));
        QCOMPARE(stored(machine), QStringList{u"before"_s});
    }

    void aDamagedKeyFileCountsAsALostKey() {
        Machine machine;
        QVERIFY(machine.install());
        QVERIFY(machine.keyring("none"));
        record(machine, u"before"_s);
        QVERIFY(support::write(machine.fileKey(), "half a key"));

        record(machine, u"after"_s);
        QCOMPARE(stored(machine), QStringList{u"after"_s});
        QCOMPARE(readAll(machine.fileKey()).size(), 32);
    }

    void anOwedPurgeDeletesWhatNothingCanOpen() {
        Machine machine;
        QVERIFY(machine.install());
        record(machine, u"before"_s);
        QVERIFY(machine.forgetKeyringKey());

        Kivi::ClipboardHistory history(machine.history());
        QVERIFY(history.purgeOwnerBefore(u"user-a"_s, QDateTime::currentDateTimeUtc().addSecs(5)));
        QVERIFY(!QFile::exists(machine.history()));
    }

    void aCopyDoesNotAskAKeyringThatFailed() {
        Machine machine;
        QVERIFY(machine.install());
        record(machine, u"before"_s);
        QVERIFY(machine.keyring("fail"));
        Kivi::ClipboardHistory history(machine.history());
        history.setOwner(u"user-a"_s);
        const int calls = machine.tool.calls(u"lookup"_s) + machine.tool.calls(u"search"_s);
        history.recordText(u"one"_s);
        history.recordText(u"two"_s);
        QCOMPARE(machine.tool.calls(u"lookup"_s) + machine.tool.calls(u"search"_s), calls);
        QCOMPARE(texts(history), QStringList({u"two"_s, u"one"_s}));
    }

    void aFileThatCannotBeOpenedIsNotReplaced() {
        if (getuid() == 0)
            QSKIP("root opens anything");
        Machine machine;
        QVERIFY(machine.install());
        record(machine, u"before"_s);
        const QByteArray file = readAll(machine.history());
        QVERIFY(QFile::setPermissions(machine.history(), QFileDevice::WriteOwner));

        Kivi::ClipboardHistory history(machine.history());
        history.setOwner(u"user-a"_s);
        history.recordText(u"after"_s);
        QVERIFY(!history.persistenceError().isEmpty());
        QVERIFY(QFile::setPermissions(machine.history(), QFileDevice::ReadOwner | QFileDevice::WriteOwner));
        QCOMPARE(readAll(machine.history()), file);
    }

    void aPurgeWhileTheHistoryIsOffHoldsNothing() {
        if (getuid() == 0)
            QSKIP("root opens anything");
        Machine machine;
        QVERIFY(machine.install());
        record(machine, u"before"_s);
        QVERIFY(QFile::setPermissions(machine.history(), QFileDevice::WriteOwner));
        Kivi::ClipboardHistory history(machine.history());
        history.setOwner(u"user-a"_s);
        history.setEnabled(false);
        QVERIFY(QFile::setPermissions(machine.history(), QFileDevice::ReadOwner | QFileDevice::WriteOwner));

        QVERIFY(history.purgeOwnerBefore(u"user-a"_s, QDateTime::currentDateTimeUtc().addDays(-1)));
        QCOMPARE(history.count(), 0);
        QCOMPARE(stored(machine), QStringList{u"before"_s});
    }

    void noKeyIsMadeWhileTheKeyringIsLocked() {
        Bus bus;
        if (!bus.join())
            QSKIP("needs a session bus without a keyring");
        Machine machine;
        QVERIFY(machine.install());
        QVERIFY(machine.keyring("hidden"));
        record(machine, u"text"_s);
        const Kivi::SecureStore::Secret secret = Kivi::SecureStore::keyringRead(u"anything"_s);
        QCOMPARE(secret.state, Kivi::SecureStore::SecretState::Failed);
        QVERIFY(!QFile::exists(machine.fileKey()));
        QCOMPARE(machine.tool.calls(u"store"_s), 0);
    }

    void aPurgeKeepsWhatWasCopiedWhileTheKeyringWasAway() {
        Bus bus;
        if (!bus.join())
            QSKIP("needs a session bus without a keyring");
        bus.collection.isLocked = false;
        Machine machine;
        QVERIFY(machine.install());
        record(machine, u"old"_s);
        QTest::qWait(5);
        const QDateTime cutoff = QDateTime::currentDateTimeUtc();
        QTest::qWait(5);

        QVERIFY(machine.keyring("fail"));
        Kivi::ClipboardHistory history(machine.history(), soon());
        history.setOwner(u"user-a"_s);
        history.recordText(u"fresh"_s);
        QVERIFY(machine.keyring(""));
        QTRY_VERIFY(history.purgeOwnerBefore(u"user-a"_s, cutoff));
        QCOMPARE(texts(history), QStringList{u"fresh"_s});
        QCOMPARE(stored(machine), QStringList{u"fresh"_s});
    }

    void aCallbackMayDestroyTheWriter() {
        Machine machine;
        QVERIFY(machine.install());
        auto *writes = new Kivi::SecureStore::KeyringWrites;
        bool destroyed = false;
        writes->store(u"one"_s, u"value"_s, [&](bool) {
            delete writes;
            destroyed = true;
        });
        writes->store(u"two"_s, u"asked before it went"_s, [](bool) {});
        QTRY_VERIFY(destroyed);
        QCOMPARE(machine.tool.value(u"two"_s), QByteArray("asked before it went"));
    }

    // Nothing may touch the history once it has said it changed.
    void aListenerMayDestroyTheHistoryDuringAPurge() {
        Machine machine;
        QVERIFY(machine.install());
        record(machine, u"old"_s);
        auto history = std::make_unique<Kivi::ClipboardHistory>(machine.history());
        history->setOwner(u"user-a"_s);
        QObject::connect(history.get(), &Kivi::ClipboardHistory::changed, [&history] { history.reset(); });

        QVERIFY(history->purgeOwnerBefore(u"user-a"_s, QDateTime::currentDateTimeUtc().addSecs(1)));
        QVERIFY(!history);
        QCOMPARE(stored(machine), QStringList());
    }

    void clearingWorksWithoutTheKey() {
        Machine machine;
        QVERIFY(machine.install());
        record(machine, u"before"_s);
        QVERIFY(machine.forgetKeyringKey());

        Kivi::ClipboardHistory history(machine.history());
        history.setOwner(u"user-a"_s);
        history.clear();
        QVERIFY(!QFile::exists(machine.history()));
        history.recordText(u"fresh"_s);
        QVERIFY(history.persistenceError().isEmpty());
        QCOMPARE(stored(machine), QStringList{u"fresh"_s});
    }

    void anOwedPurgeWaitsForTheKey() {
        Bus bus;
        if (!bus.join())
            QSKIP("needs a session bus without a keyring");
        bus.collection.isLocked = false;
        Machine machine;
        QVERIFY(machine.install());
        record(machine, u"before"_s);
        const QDateTime later = QDateTime::currentDateTimeUtc().addSecs(5);

        QVERIFY(machine.keyring("locked"));
        Kivi::ClipboardHistory history(machine.history(), soon());
        QVERIFY(!history.purgeOwnerBefore(u"user-a"_s, later));
        QVERIFY(QFile::exists(machine.history()));

        QVERIFY(machine.keyring(""));
        QTRY_VERIFY(history.purgeOwnerBefore(u"user-a"_s, later));
        QVERIFY(!QFile::exists(machine.history()));
    }
};

QTEST_GUILESS_MAIN(StoreKeyringTests)

#include "store_keyring_tests.moc"
