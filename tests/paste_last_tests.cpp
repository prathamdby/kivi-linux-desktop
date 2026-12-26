#include "service/paste_last.h"
#include "store/text_ring.h"

#include "support/fake_keyring.h"
#include "support/fake_secret_service.h"
#include "support/files.h"

#include <QDir>
#include <QFile>
#include <QPointer>
#include <QTemporaryDir>
#include <QtTest>

using namespace Qt::StringLiterals;

namespace {

class FakeDesktop : public DesktopPort {
public:
    void focusedWindow(QObject *, std::function<void(std::optional<FocusedWindow>)> done) override {
        if (holdFocus) {
            pendingFocus = std::move(done);
            return;
        }
        if (done)
            done(focused);
    }
    void selection(const std::optional<FocusedWindow> &, QObject *, std::function<void(Selection)>) override {}
    void screenContext(const std::optional<FocusedWindow> &, int, QObject *,
                       std::function<void(Kivi::ScreenContext)>) override {}
    void sensitivity(const std::optional<FocusedWindow> &, int, QObject *,
                     std::function<void(Kivi::SensitiveFocus)>) override {}
    void deliver(const Delivery &delivery, std::function<void(DeliveryResult)> done) override {
        pasted.append(delivery.text);
        autoPaste = delivery.autoPaste;
        requireSameWindow = delivery.requireSameWindow;
        target = delivery.target;
        pending = std::move(done);
    }
    void copy(const QString &, std::function<void(bool)>) override {}
    bool wroteToClipboard(const QString &) const override { return false; }
    void watchClipboard(bool, QObject *, std::function<void(QString, Message)>) override {}
    bool isTerminal(const FocusedWindow &) const override { return false; }
    bool isSensitive(const FocusedWindow &) const override { return false; }
    bool isKivi(const FocusedWindow &) const override { return ownWindow; }
    void watchHotkeys(QObject *context, std::function<void(HotkeyEvent)> pressed) override {
        hotkeyContext = context;
        onHotkey = std::move(pressed);
    }

    void finishPaste(DeliveryResult result = {true, false, {}}) {
        if (!pending)
            return;
        auto done = std::move(pending);
        done(result);
    }

    void releaseFocus() {
        auto done = std::move(pendingFocus);
        if (done)
            done(focused);
    }

    QStringList pasted;
    bool autoPaste = true;
    bool ownWindow = false;
    bool holdFocus = false;
    bool requireSameWindow = false;
    std::optional<FocusedWindow> target;
    std::optional<FocusedWindow> focused = FocusedWindow{u"notes"_s, u"Notes"_s, u"w1"_s, 42};
    std::function<void(DeliveryResult)> pending;
    std::function<void(std::optional<FocusedWindow>)> pendingFocus;
    std::function<void(HotkeyEvent)> onHotkey;
    QPointer<QObject> hotkeyContext;
};

QByteArray bytesOf(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

AccountScope scope(const QString &user) {
    return AccountScope{user, u"org"_s, u"workspace"_s};
}

} // namespace

class PasteLastTests : public QObject {
    Q_OBJECT

private:
    QTemporaryDir m_data;
    // The ring's key is made under the data directory.
    support::ScopedEnv m_env{"KIVI_DATA_DIR", m_data.path().toUtf8()};
    support::ScopedEnv m_secrets{"KIVI_DISABLE_SECRET_SERVICE", "1"};

private slots:
    void aFileThatCannotBeReadIsNotReplaced() {
        QTemporaryDir dir;
        const QString path = dir.filePath(u"ring"_s);
        {
            kivi::store::TextRing ring(path);
            ring.setScope(scope(u"bea"_s));
            ring.remember(u"bea text"_s);
        }
        const QByteArray sealed = bytesOf(path);
        QVERIFY(!sealed.isEmpty());
        QVERIFY(QFile::setPermissions(path, {}));

        kivi::store::TextRing ring(path);
        ring.setScope(scope(u"ada"_s));
        ring.remember(u"ada text"_s);
        QCOMPARE(ring.latest(), u"ada text"_s);
        DeletionPurge purge;
        purge.owner = u"bea"_s;
        purge.accountWide = true;
        purge.beforeUtc = QDateTime::currentDateTimeUtc().addSecs(5);
        QVERIFY(!ring.purge(purge));

        QVERIFY(QFile::setPermissions(path, QFileDevice::ReadOwner | QFileDevice::WriteOwner));
        QCOMPARE(bytesOf(path), sealed);
        ring.remember(u"ada again"_s);
        kivi::store::TextRing both(path);
        both.setScope(scope(u"bea"_s));
        QCOMPARE(both.latest(), u"bea text"_s);
        both.setScope(scope(u"ada"_s));
        QCOMPARE(both.latest(), u"ada again"_s);

        QVERIFY(ring.purge(purge));
        kivi::store::TextRing after(path);
        after.setScope(scope(u"bea"_s));
        QVERIFY(after.latest().isEmpty());
    }

    void textTheKeyringKeptOffDiskIsSavedOnceItOpens() {
        support::FakeSecretService service;
        if (!service.join())
            QSKIP("needs a session bus without a keyring");
        QTemporaryDir dir;
        support::FakeKeyring tool{dir.path()};
        support::ScopedEnv data{"KIVI_DATA_DIR", dir.path().toUtf8()};
        support::ScopedEnv secrets{"KIVI_DISABLE_SECRET_SERVICE", "0"};
        support::ScopedEnv programs{"PATH", tool.path()};
        QVERIFY(tool.install());
        QVERIFY(tool.become("locked"));
        Kivi::Timings soon;
        soon.store.keyringRecheck = 50;
        const QString path = dir.filePath(u"ring"_s);

        kivi::store::TextRing ring(path, soon);
        ring.setScope(scope(u"ada"_s));
        ring.remember(u"ada text"_s);
        QCOMPARE(ring.latest(), u"ada text"_s);
        QVERIFY(!QFile::exists(path));

        QVERIFY(tool.become(""));
        service.locked = false;
        QTRY_VERIFY(QFile::exists(path));
        kivi::store::TextRing after(path);
        after.setScope(scope(u"ada"_s));
        QCOMPARE(after.latest(), u"ada text"_s);
    }

    void remembersTheNewestTextForTheAccount() {
        QTemporaryDir dir;
        kivi::store::TextRing ring(dir.filePath(u"ring"_s));
        ring.setScope(scope(u"ada"_s));
        ring.remember(u"first"_s);
        ring.remember(u"  "_s);
        ring.remember(u"second"_s);
        QCOMPARE(ring.latest(), u"second"_s);

        kivi::store::TextRing again(dir.filePath(u"ring"_s));
        QVERIFY(again.latest().isEmpty());
        again.setScope(scope(u"ada"_s));
        QCOMPARE(again.latest(), u"second"_s);
        again.setScope(scope(u"bea"_s));
        QVERIFY(again.latest().isEmpty());
    }

    void cutsTextPastTheLimit() {
        QTemporaryDir dir;
        kivi::store::TextRing ring(dir.filePath(u"ring"_s));
        ring.setScope(scope(u"ada"_s));
        ring.remember(QString(kivi::store::TextRing::kMaxChars + 20, u'a'));
        QCOMPARE(ring.latest().size(), kivi::store::TextRing::kMaxChars);
    }

    void incognitoKeepsWhatWasAlreadyRemembered() {
        QTemporaryDir dir;
        kivi::store::TextRing ring(dir.filePath(u"ring"_s));
        ring.setScope(scope(u"ada"_s));
        ring.remember(u"before"_s);
        ring.setIncognito(true);
        ring.remember(u"during"_s);
        QCOMPARE(ring.latest(), u"before"_s);
        ring.setIncognito(false);
        ring.remember(u"after"_s);
        QCOMPARE(ring.latest(), u"after"_s);
    }

    void signedOutHasNoText() {
        QTemporaryDir dir;
        kivi::store::TextRing ring(dir.filePath(u"ring"_s));
        ring.remember(u"no account"_s);
        QVERIFY(ring.latest().isEmpty());
        ring.setScope(scope(u"ada"_s));
        ring.remember(u"kept"_s);
        ring.setScope(std::nullopt);
        QVERIFY(ring.latest().isEmpty());
        ring.setScope(scope(u"ada"_s));
        QCOMPARE(ring.latest(), u"kept"_s);
    }

    void purgeDropsTheNamedAccount() {
        QTemporaryDir dir;
        const QString path = dir.filePath(u"ring"_s);
        kivi::store::TextRing ring(path);
        ring.setScope(scope(u"ada"_s));
        ring.remember(u"ada text"_s);
        ring.setScope(scope(u"bea"_s));
        ring.remember(u"bea text"_s);

        DeletionPurge purge;
        purge.owner = u"ada"_s;
        purge.orgId = u"org"_s;
        purge.workspaceId = u"workspace"_s;
        purge.beforeUtc = QDateTime::currentDateTimeUtc().addSecs(5);
        QVERIFY(ring.purge(purge));

        ring.setScope(scope(u"ada"_s));
        QVERIFY(ring.latest().isEmpty());
        ring.setScope(scope(u"bea"_s));
        QCOMPARE(ring.latest(), u"bea text"_s);

        kivi::store::TextRing again(path);
        again.setScope(scope(u"ada"_s));
        QVERIFY(again.latest().isEmpty());
    }

    void theStoredTimeIsTheTakesTime() {
        QTemporaryDir dir;
        const QString path = dir.filePath(u"ring"_s);
        kivi::store::TextRing ring(path);
        ring.setScope(scope(u"ada"_s));
        const QDateTime at = QDateTime::fromString(u"2020-01-02T03:04:05.006Z"_s, Qt::ISODateWithMs);
        ring.remember(u"same"_s, at);

        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        const QByteArray first = file.readAll();
        file.close();
        ring.remember(u"same"_s, at);
        QVERIFY(file.open(QIODevice::ReadOnly));
        QCOMPARE(file.readAll(), first);

        DeletionPurge purge;
        purge.owner = u"ada"_s;
        purge.orgId = u"org"_s;
        purge.workspaceId = u"workspace"_s;
        purge.beforeUtc = at.addSecs(1);
        QVERIFY(ring.purge(purge));
        QVERIFY(ring.latest().isEmpty());
    }

    void hotkeyPastesTheLatestText() {
        QTemporaryDir dir;

        kivi::store::TextRing ring(dir.filePath(u"ring"_s));
        ring.setScope(scope(u"ada"_s));
        ring.remember(u"paste me"_s);
        FakeDesktop desktop;
        kivi::service::PasteLast paste(ring, desktop);
        QVERIFY(!desktop.onHotkey);
        paste.paste();
        QCOMPARE(desktop.pasted, QStringList{u"paste me"_s});
        QVERIFY(desktop.autoPaste);

        paste.paste();
        QCOMPARE(desktop.pasted.size(), 1);
        desktop.finishPaste();
        paste.paste();
        QCOMPARE(desktop.pasted.size(), 2);
    }

    void signedOutDoesNotPaste() {
        QTemporaryDir dir;
        kivi::store::TextRing ring(dir.filePath(u"ring"_s));
        ring.setScope(std::nullopt);
        ring.remember(u"ready"_s);
        FakeDesktop desktop;
        kivi::service::PasteLast paste(ring, desktop);
        paste.paste();
        QVERIFY(desktop.pasted.isEmpty());
    }

    void aReplyAfterDestructionDoesNotTouchTheObject() {
        QTemporaryDir dir;
        kivi::store::TextRing ring(dir.filePath(u"ring"_s));
        ring.setScope(scope(u"ada"_s));
        ring.remember(u"gone"_s);
        FakeDesktop desktop;
        auto *paste = new kivi::service::PasteLast(ring, desktop);
        paste->paste();
        delete paste;
        desktop.finishPaste();
        QCOMPARE(desktop.pasted, QStringList{u"gone"_s});
    }

    void keepsTheNewTextWhenTheFileCannotBeSaved() {
        QTemporaryDir dir;
        const QString path = dir.filePath(u"ring"_s);
        {
            kivi::store::TextRing ring(path);
            ring.setScope(scope(u"ada"_s));
            ring.remember(u"older"_s);
        }
        QFile::setPermissions(dir.path(), QFileDevice::ReadOwner | QFileDevice::ExeOwner);
        kivi::store::TextRing ring(path);
        ring.setScope(scope(u"ada"_s));
        QCOMPARE(ring.latest(), u"older"_s);
        ring.remember(u"newer"_s);
        QCOMPARE(ring.latest(), u"newer"_s);
        QFile::setPermissions(dir.path(),
                              QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);

        kivi::store::TextRing again(path);
        again.setScope(scope(u"ada"_s));
        QCOMPARE(again.latest(), u"older"_s);
    }

    void doesNotPasteIntoKivi() {
        QTemporaryDir dir;
        kivi::store::TextRing ring(dir.filePath(u"ring"_s));
        ring.setScope(scope(u"ada"_s));
        ring.remember(u"paste me"_s);
        FakeDesktop desktop;
        desktop.ownWindow = true;
        kivi::service::PasteLast paste(ring, desktop);
        paste.paste();
        QVERIFY(desktop.pasted.isEmpty());
    }

    void aNamedWindowDoesNotRequireTheSameWindow() {
        QTemporaryDir dir;
        kivi::store::TextRing ring(dir.filePath(u"ring"_s));
        ring.setScope(scope(u"ada"_s));
        ring.remember(u"paste me"_s);
        FakeDesktop desktop;
        kivi::service::PasteLast paste(ring, desktop);
        paste.paste();
        QCOMPARE(desktop.pasted, QStringList{u"paste me"_s});
        QCOMPARE(desktop.target->id, u"w1"_s);
        QVERIFY(!desktop.requireSameWindow);
        QVERIFY(desktop.autoPaste);
    }

    void aFailedPasteKeepsTheSettingsError() {
        QTemporaryDir dir;
        kivi::store::TextRing ring(dir.filePath(u"ring"_s));
        ring.setScope(scope(u"ada"_s));
        ring.remember(u"paste me"_s);
        FakeDesktop desktop;
        kivi::service::PasteLast paste(ring, desktop, [] { return false; });
        paste.paste();
        QVERIFY(desktop.pasted.isEmpty());

        kivi::service::PasteLast allowed(ring, desktop);
        allowed.paste();
        desktop.finishPaste(DeliveryResult{false, false, {}});
        QCOMPARE(allowed.error().english(),
                 u"Couldn’t paste here — focus an editable field and try again."_s);
    }

    void aSignOutWhileLookingDoesNotPaste() {
        QTemporaryDir dir;
        kivi::store::TextRing ring(dir.filePath(u"ring"_s));
        ring.setScope(scope(u"ada"_s));
        ring.remember(u"paste me"_s);
        FakeDesktop desktop;
        desktop.holdFocus = true;
        bool allowed = true;
        kivi::service::PasteLast paste(ring, desktop, [&] { return allowed; });
        paste.paste();
        QVERIFY(desktop.pasted.isEmpty());
        allowed = false;
        desktop.releaseFocus();
        QVERIFY(desktop.pasted.isEmpty());
    }

    void anUnnamedWindowIsDeliveredWithoutATarget() {
        QTemporaryDir dir;
        kivi::store::TextRing ring(dir.filePath(u"ring"_s));
        ring.setScope(scope(u"ada"_s));
        ring.remember(u"paste me"_s);
        FakeDesktop desktop;
        desktop.focused = FocusedWindow{};
        kivi::service::PasteLast paste(ring, desktop);
        paste.paste();
        QCOMPARE(desktop.pasted, QStringList{u"paste me"_s});
        QVERIFY(!desktop.target.has_value());
        QVERIFY(!desktop.requireSameWindow);
    }

    void aDeliveryErrorIsShownAsGiven() {
        QTemporaryDir dir;
        kivi::store::TextRing ring(dir.filePath(u"ring"_s));
        ring.setScope(scope(u"ada"_s));
        ring.remember(u"paste me"_s);
        FakeDesktop desktop;
        kivi::service::PasteLast paste(ring, desktop);
        paste.paste();
        const Message refused{QT_TRANSLATE_NOOP("Kivi", "The window refused the paste."), {}, {}};
        desktop.finishPaste(DeliveryResult{false, false, refused});
        QCOMPARE(paste.error().source, refused.source);
        QCOMPARE(paste.error().args, refused.args);
        QCOMPARE(paste.error().english(), refused.english());
    }

    void aPressedKeyPastesEvenWhenTheChordIsEmpty() {
        QTemporaryDir dir;
        kivi::store::TextRing ring(dir.filePath(u"ring"_s));
        ring.setScope(scope(u"ada"_s));
        ring.remember(u"ready"_s);
        FakeDesktop desktop;
        kivi::service::PasteLast paste(ring, desktop);
        paste.paste();
        QCOMPARE(desktop.pasted, QStringList{u"ready"_s});
    }
};

QTEST_GUILESS_MAIN(PasteLastTests)
#include "paste_last_tests.moc"
