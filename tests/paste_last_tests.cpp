// Paste-last ring, chord, settings model and controller.

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

#include <functional>
#include <optional>
#include <stdexcept>

#include "store/clipboard.h"
#include "store/kivi_text_ring.h"
#include "store/paste_last.h"
#include "store/securestore.h"

#include "support/files.h"

using namespace support;

namespace {

using Kivi::HotkeyBindResult;
using Kivi::KeyChord;
using Kivi::KiviRingCrypto;
using Kivi::KiviRingDictationRow;
using Kivi::KiviRingScope;
using Kivi::KiviRingSnapshot;
using Kivi::KiviRingToken;
using Kivi::KiviTextRing;
using Kivi::PasteLastController;
using Kivi::PasteLastDeps;
using Kivi::PasteLastEligibility;
using Kivi::PasteLastHotkeyPort;
using Kivi::PasteLastReservedChords;
using Kivi::PasteLastResult;
using Kivi::PasteLastSettingsFile;
using Kivi::PasteLastSettingsModel;
using Kivi::PasteLastSettingsPort;
using Kivi::PasteLastTakePhase;
using Kivi::PasteLastTarget;
using Kivi::PasteLastTimerPort;
using Kivi::PasteOutcome;

const QString kLoadError =
    QStringLiteral("saved clipboard could not be loaded. new clips will still work.");
const QString kSaveError = QStringLiteral(
    "clipboard is available this session, but could not be saved. free disk space and try again.");

struct RingProfile {
    QTemporaryDir dir;
    ScopedEnv data{"KIVI_DATA_DIR", (dir.path() + "/data").toUtf8()};
    ScopedEnv secrets{"KIVI_DISABLE_SECRET_SERVICE", "1"};

    QString clipboardPath() const { return dir.path() + "/data/clipboard-history.json"; }
    QString ringPath() const { return KiviTextRing::sidecarPathFor(clipboardPath()); }
};

KiviRingScope scopeA() {
    return KiviRingScope{QStringLiteral("user-a"), QStringLiteral("org-1"), QStringLiteral("ws-1")};
}

KiviRingScope scopeB() {
    return KiviRingScope{QStringLiteral("user-b"), QStringLiteral("org-1"), QStringLiteral("ws-1")};
}

KiviRingCrypto testCrypto() {
    KiviRingCrypto crypto;
    const QByteArray magic = QByteArrayLiteral("TESTENC:");
    crypto.encrypt = [magic](const QByteArray &plain) { return magic + plain; };
    crypto.decrypt = [magic](const QByteArray &cipher, QByteArray *plain) {
        if (!cipher.startsWith(magic))
            return false;
        if (plain)
            *plain = cipher.mid(magic.size());
        return true;
    };
    crypto.isEncrypted = [magic](const QByteArray &bytes) { return bytes.startsWith(magic); };
    return crypto;
}

QByteArray readBytes(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

bool writeBytes(const QString &path, const QByteArray &bytes) {
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size();
}

QByteArray encryptedWithClipboardKey(const QByteArray &plain) {
    return Kivi::SecureStore::encrypt(plain,
                                      Kivi::SecureStore::dataKey(QStringLiteral("clipboard")));
}

QJsonObject decryptRingObject(const QString &path) {
    QByteArray plain;
    if (!Kivi::SecureStore::decrypt(readBytes(path),
                                    Kivi::SecureStore::dataKey(QStringLiteral("clipboard")), &plain))
        return {};
    return QJsonDocument::fromJson(plain).object();
}

QDateTime utc(const char *text) {
    return QDateTime::fromString(QString::fromLatin1(text), Qt::ISODateWithMs);
}

class FakeSettings : public PasteLastSettingsPort {
public:
    QString value;
    int writes = 0;
    bool failWrites = false;

    QString chord() const override { return value; }
    bool setChord(const QString &chord) override {
        ++writes;
        if (failWrites)
            return false;
        value = chord;
        return true;
    }
};

class FakeHotkey : public PasteLastHotkeyPort {
public:
    QString current;
    QStringList calls;
    QHash<QString, HotkeyBindResult> results;
    QSet<QString> throwing;

    HotkeyBindResult bind(const QString &chord) override {
        calls.append(chord);
        if (throwing.contains(chord))
            throw std::runtime_error("hotkey bind failed");
        const auto it = results.constFind(chord);
        const HotkeyBindResult result =
            it != results.constEnd() ? it.value() : HotkeyBindResult::Bound;
        if (result == HotkeyBindResult::Bound)
            current = chord;
        else
            current.clear();
        return result;
    }
};

class FakeTimer : public PasteLastTimerPort {
public:
    struct Task {
        int delayMs = 0;
        std::function<void()> run;
    };
    QList<Task> tasks;

    void schedule(int delayMs, std::function<void()> task) override {
        tasks.append(Task{delayMs, std::move(task)});
    }
    void fireNext() {
        QVERIFY(!tasks.isEmpty());
        Task task = tasks.takeFirst();
        if (task.run)
            task.run();
    }
};

PasteLastTarget validTarget() {
    PasteLastTarget target;
    target.appId = QStringLiteral("firefox");
    target.title = QStringLiteral("Chat");
    target.windowId = QStringLiteral("0xabc");
    target.pid = 4242;
    return target;
}

KiviRingSnapshot snapshotFor(const QString &text) {
    KiviRingSnapshot snapshot;
    snapshot.text = text;
    snapshot.token = KiviRingToken{scopeA(), 1, 1};
    return snapshot;
}

struct PasteHarness {
    FakeSettings settings;
    FakeHotkey hotkey;
    FakeTimer timer;

    PasteLastEligibility eligibility{true, false, false, PasteLastTakePhase::Idle};
    std::optional<KiviRingSnapshot> snapshot = snapshotFor(QStringLiteral("last words"));
    std::optional<PasteLastTarget> target = validTarget();
    bool current = true;
    bool throwEligibility = false;
    bool throwSnapshot = false;
    bool throwFrontmost = false;
    int eligibilityCalls = 0;
    int snapshotCalls = 0;
    int isCurrentCalls = 0;
    int frontmostCalls = 0;
    int beforeCalls = 0;
    int insertCalls = 0;
    QString insertedText;
    PasteLastTarget insertedTarget;
    std::function<void(const QString &, const PasteLastTarget &, std::function<void(PasteOutcome)>)>
        insertFn;
    std::function<void(const PasteLastTarget &)> beforeFn;

    PasteLastDeps deps() {
        PasteLastDeps d;
        d.settings = &settings;
        d.hotkey = &hotkey;
        d.timer = &timer;
        d.snapshot = [this]() -> std::optional<KiviRingSnapshot> {
            ++snapshotCalls;
            if (throwSnapshot)
                throw std::runtime_error("snapshot failed");
            return snapshot;
        };
        d.isCurrent = [this](const KiviRingToken &) {
            ++isCurrentCalls;
            return current;
        };
        d.eligibility = [this]() {
            ++eligibilityCalls;
            if (throwEligibility)
                throw std::runtime_error("eligibility failed");
            return eligibility;
        };
        d.frontmost = [this]() -> std::optional<PasteLastTarget> {
            ++frontmostCalls;
            if (throwFrontmost)
                throw std::runtime_error("frontmost failed");
            return target;
        };
        d.beforePaste = [this](const PasteLastTarget &value) {
            ++beforeCalls;
            if (beforeFn)
                beforeFn(value);
        };
        d.insert = [this](const QString &text, const PasteLastTarget &value,
                          std::function<void(PasteOutcome)> done) {
            ++insertCalls;
            insertedText = text;
            insertedTarget = value;
            if (insertFn)
                insertFn(text, value, std::move(done));
            else
                done(PasteOutcome::Delivered);
        };
        return d;
    }
};

} // namespace

class PasteLastTests : public QObject {
    Q_OBJECT

private slots:
    // KiviTextRing
    void ringNormalizesDedupesAndOrders();
    void ringCapacityFifty();
    void ringByteBudgetAndTruncation();
    void ringVisibleBoundaryStaysWithClipboardHistory();
    void ringPersistsEncryptedSidecarWithSharedKey();
    void ringLoadsAndWritesWhileClipboardHistoryOff();
    void ringWrongKeyCorruptAndTamper();
    void ringEncryptionFailureNeverWritesPlaintext();
    void ringLegacyPlaintextMigration();
    void ringOwnerScopeAndTokenRules();
    void ringIncognitoSnapshotAndRecordLatest();
    void ringRecordLatestDictationSelection();
    void ringClearVisibleLeavesKivi();
    void ringPurgeBeforeAndUndatedLast();
    void ringPurgeOwnerBefore();
    void ringClearSignOutAndAccountBoundary();

    // Chord, settings and controller
    void copyStringsAreExact();
    void chordParserFormatterAndValidation();
    void settingsFilePersistence();
    void controllerBindRestoreClearAndDispose();
    void controllerInjectionHoldReleaseTiming();
    void controllerDefaultTimerReleasesLater();
    void controllerSuspendResume();
    void controllerEligibilityMatrix();
    void controllerSnapshotAndForegroundRules();
    void controllerPasteOutcomesAndMessages();
    void controllerNoDuplicateRingEntry();
    void settingsModelValidationBindAndReset();
    void controllerSettingsPersistenceViaFileStore();
};

void PasteLastTests::ringNormalizesDedupesAndOrders() {
    RingProfile profile;
    KiviTextRing ring(profile.ringPath());
    ring.setScope(scopeA());
    QCOMPARE(ring.scope(), scopeA());
    // Loaded for a signed-in scope, so the token is valid even before a text exists.
    const KiviRingToken token = ring.captureToken();
    QVERIFY(token.isValid());
    QVERIFY(ring.isCurrent(token));
    QCOMPARE(ring.count(), 0);
    QVERIFY(ring.mostRecent().isEmpty());
    QVERIFY(!ring.captureMostRecent().has_value());

    QVERIFY(ring.recordText(QStringLiteral("first  "), token));
    QVERIFY(ring.recordText(QStringLiteral("second"), token));
    QVERIFY(ring.recordText(QStringLiteral("first"), token));
    QCOMPARE(ring.count(), 2);
    QCOMPARE(ring.entryTexts(), QStringList({QStringLiteral("first"), QStringLiteral("second")}));
    QCOMPARE(ring.mostRecent(), QStringLiteral("first"));

    const QString decomposed = QString::fromUtf8("cafe\xcc\x81");
    const QString composed = QString::fromUtf8("caf\xc3\xa9");
    QCOMPARE(KiviTextRing::normalizeText(decomposed), composed);
    QVERIFY(ring.recordText(decomposed, token));
    QCOMPARE(ring.count(), 3);
    QVERIFY(ring.recordText(composed, token));
    QCOMPARE(ring.count(), 3);
    QCOMPARE(ring.entryTexts().first(), composed);

    QVERIFY(!ring.recordText(QStringLiteral("   \t\n"), token));
    QCOMPARE(ring.count(), 3);
    KiviRingToken wrong = token;
    wrong.scope.userId = QStringLiteral("user-b");
    QVERIFY(!ring.recordText(QStringLiteral("rejected"), wrong));
    QCOMPARE(ring.count(), 3);

    const std::optional<KiviRingSnapshot> snapshot = ring.captureMostRecent();
    QVERIFY(snapshot.has_value());
    QCOMPARE(snapshot->text, composed);
    QVERIFY(snapshot->token == ring.captureToken());
    QVERIFY(ring.isCurrent(snapshot->token));
}

void PasteLastTests::ringCapacityFifty() {
    RingProfile profile;
    KiviTextRing ring(profile.ringPath());
    ring.setCrypto(testCrypto());
    ring.setScope(scopeA());
    const KiviRingToken token = ring.captureToken();
    for (int i = 0; i < 51; ++i)
        QVERIFY(ring.recordText(QStringLiteral("entry-%1").arg(i), token));
    QCOMPARE(ring.count(), 50);
    const QStringList texts = ring.entryTexts();
    QCOMPARE(texts.first(), QStringLiteral("entry-50"));
    QCOMPARE(texts.last(), QStringLiteral("entry-1"));
    QVERIFY(!texts.contains(QStringLiteral("entry-0")));
    QCOMPARE(ring.mostRecent(), QStringLiteral("entry-50"));
}

void PasteLastTests::ringByteBudgetAndTruncation() {
    RingProfile profile;
    KiviTextRing ring(profile.ringPath());
    ring.setCrypto(testCrypto());
    ring.setScope(scopeA());
    const KiviRingToken token = ring.captureToken();

    const QString ascii = QString(100000, QLatin1Char('a'));
    QVERIFY(ring.recordText(ascii, token));
    QCOMPARE(ring.mostRecent().size(), 100000);
    QCOMPARE(ring.entryTexts().first().size(), 100000);

    const QString tooLong = QString(100005, QLatin1Char('z'));
    QVERIFY(ring.recordText(tooLong, token));
    QCOMPARE(ring.mostRecent().size(), 100000);
    QCOMPARE(ring.entryTexts().first().size(), 100000);

    KiviTextRing cjkRing(profile.ringPath() + QStringLiteral(".cjk"));
    cjkRing.setCrypto(testCrypto());
    cjkRing.setScope(scopeA());
    const KiviRingToken cjkToken = cjkRing.captureToken();
    const QString cjk(100000, QChar(0x4e00));
    for (int i = 0; i < 7; ++i) {
        QString text = cjk;
        text[0] = QChar(0x4e00 + i);
        QVERIFY(cjkRing.recordText(text, cjkToken));
    }
    QCOMPARE(cjkRing.count(), 6);
    QCOMPARE(cjkRing.entryTexts().first().at(0), QChar(0x4e00 + 6));
    QVERIFY(cjkRing.entryTexts().last().at(0) != QChar(0x4e00));

    KiviTextRing exactRing(profile.ringPath() + QStringLiteral(".exact"));
    exactRing.setCrypto(testCrypto());
    exactRing.setScope(scopeA());
    const KiviRingToken exactToken = exactRing.captureToken();
    for (int i = 0; i < 20; ++i) {
        QString text = QString(100000, QLatin1Char('x'));
        text[0] = QChar('A' + i);
        QVERIFY(exactRing.recordText(text, exactToken));
    }
    QCOMPARE(exactRing.count(), 20);
    QString twentyFirst = QString(100000, QLatin1Char('x'));
    twentyFirst[0] = QChar('A' + 20);
    QVERIFY(exactRing.recordText(twentyFirst, exactToken));
    QCOMPARE(exactRing.count(), 20);
    QVERIFY(!exactRing.entryTexts().contains(QString(100000, QLatin1Char('x')).prepend(QChar('A'))));
    QCOMPARE(exactRing.entryTexts().first().at(0), QChar('A' + 20));
}

void PasteLastTests::ringVisibleBoundaryStaysWithClipboardHistory() {
    RingProfile profile;
    KiviTextRing ring(profile.ringPath());
    ring.setCrypto(testCrypto());
    ring.setScope(scopeA());
    const KiviRingToken token = ring.captureToken();
    const QString text(25000, QLatin1Char('q'));
    QVERIFY(ring.recordText(text, token));
    QCOMPARE(ring.mostRecent().size(), 25000);
    QCOMPARE(ring.entryTexts().first().size(), 25000);

    Kivi::ClipboardHistory visible(profile.clipboardPath());
    visible.setEnabled(true);
    visible.setOwner(QStringLiteral("user-a"));
    visible.recordText(text, QStringLiteral("kivi"));
    QCOMPARE(visible.count(), 1);
    QCOMPARE(visible.rows().first().toMap().value(QStringLiteral("text")).toString().size(), 20000);

    const QString longer(100005, QLatin1Char('w'));
    QVERIFY(ring.recordText(longer, token));
    QCOMPARE(ring.mostRecent().size(), 100000);
    visible.recordText(longer, QStringLiteral("kivi"));
    QCOMPARE(visible.rows().first().toMap().value(QStringLiteral("text")).toString().size(), 20000);
}

void PasteLastTests::ringPersistsEncryptedSidecarWithSharedKey() {
    RingProfile profile;
    const QString path = profile.ringPath();
    QCOMPARE(path, profile.clipboardPath() + QStringLiteral(".kivi"));
    KiviTextRing ring(path);
    ring.setScope(scopeA());
    const KiviRingToken token = ring.captureToken();
    QVERIFY(ring.recordText(QStringLiteral("secret kivi text"), token));
    QVERIFY(ring.persistenceError().isEmpty());
    QVERIFY(QFile::exists(path));

    const QByteArray raw = readBytes(path);
    QVERIFY(Kivi::SecureStore::isEncrypted(raw));
    QVERIFY(!raw.contains("secret kivi text"));
    QVERIFY(!raw.contains("user-a"));

    const QFileDevice::Permissions permissions = QFile::permissions(path);
    QVERIFY((permissions & QFileDevice::ReadOwner) != 0);
    QVERIFY((permissions & QFileDevice::WriteOwner) != 0);
    QCOMPARE(permissions & (QFileDevice::ReadGroup | QFileDevice::WriteGroup
                            | QFileDevice::ReadOther | QFileDevice::WriteOther
                            | QFileDevice::ExeOwner | QFileDevice::ExeGroup
                            | QFileDevice::ExeOther),
             QFileDevice::Permissions());

    const QJsonObject root = decryptRingObject(path);
    QCOMPARE(root.value(QStringLiteral("version")).toInt(), KiviTextRing::FormatVersion);
    QCOMPARE(root.value(QStringLiteral("owner")).toString(), QStringLiteral("user-a"));
    QCOMPARE(root.value(QStringLiteral("orgId")).toString(), QStringLiteral("org-1"));
    QCOMPARE(root.value(QStringLiteral("workspaceId")).toString(), QStringLiteral("ws-1"));
    QCOMPARE(root.value(QStringLiteral("lastKivi")).toString(), QStringLiteral("secret kivi text"));
    const QJsonArray entries = root.value(QStringLiteral("entries")).toArray();
    QCOMPARE(entries.size(), 1);
    const QJsonObject entry = entries.first().toObject();
    QVERIFY(!entry.value(QStringLiteral("id")).toString().isEmpty());
    QCOMPARE(entry.value(QStringLiteral("text")).toString(), QStringLiteral("secret kivi text"));
    QCOMPARE(entry.value(QStringLiteral("source")).toString(), QStringLiteral("kivi"));
    QVERIFY(QDateTime::fromString(entry.value(QStringLiteral("createdAt")).toString(),
                                  Qt::ISODateWithMs)
                .isValid());

    // The same key protects clipboard-history.json.
    Kivi::ClipboardHistory visible(profile.clipboardPath());
    visible.setEnabled(true);
    visible.setOwner(QStringLiteral("user-a"));
    visible.recordText(QStringLiteral("visible clip"), QStringLiteral("general"));
    QByteArray visiblePlain;
    QVERIFY(Kivi::SecureStore::decrypt(readBytes(profile.clipboardPath()),
                                       Kivi::SecureStore::dataKey(QStringLiteral("clipboard")),
                                       &visiblePlain));
    QVERIFY(QJsonDocument::fromJson(visiblePlain).object().value(QStringLiteral("entries")).isArray());
    QVERIFY(QFile::exists(profile.dir.path() + QStringLiteral("/data/keys/clipboard.key")));

    const QStringList files = QDir(profile.dir.path() + QStringLiteral("/data"))
                                  .entryList(QDir::Files | QDir::Hidden);
    for (const QString &name : files)
        QVERIFY2(!name.contains(QStringLiteral(".tmp")), qPrintable(name));

    KiviTextRing reloaded(path);
    reloaded.setScope(scopeA());
    QVERIFY(reloaded.persistenceError().isEmpty());
    QCOMPARE(reloaded.count(), 1);
    QCOMPARE(reloaded.entryTexts(), QStringList({QStringLiteral("secret kivi text")}));
    QCOMPARE(reloaded.mostRecent(), QStringLiteral("secret kivi text"));
}

void PasteLastTests::ringLoadsAndWritesWhileClipboardHistoryOff() {
    RingProfile profile;
    Kivi::ClipboardHistory visible(profile.clipboardPath());
    visible.setEnabled(false);
    visible.setOwner(QStringLiteral("user-a"));

    KiviTextRing ring(profile.ringPath());
    ring.setCrypto(testCrypto());
    ring.setScope(scopeA());
    QVERIFY(ring.recordText(QStringLiteral("written while off"), ring.captureToken()));
    QVERIFY(QFile::exists(profile.ringPath()));
    QVERIFY(!QFile::exists(profile.clipboardPath()));
    QCOMPARE(visible.count(), 0);

    KiviTextRing reloaded(profile.ringPath());
    reloaded.setCrypto(testCrypto());
    reloaded.setScope(scopeA());
    QVERIFY(reloaded.persistenceError().isEmpty());
    QCOMPARE(reloaded.mostRecent(), QStringLiteral("written while off"));
    QCOMPARE(reloaded.count(), 1);

    visible.setEnabled(true);
    QCOMPARE(visible.count(), 0);
    QVERIFY(!QFile::exists(profile.clipboardPath()));

    // A disabled visible store also never blocks loading the kivi ring.
    Kivi::ClipboardHistory visibleAgain(profile.clipboardPath());
    visibleAgain.setEnabled(false);
    visibleAgain.setOwner(QStringLiteral("user-a"));
    KiviTextRing whileOff(profile.ringPath());
    whileOff.setCrypto(testCrypto());
    whileOff.setScope(scopeA());
    QCOMPARE(whileOff.mostRecent(), QStringLiteral("written while off"));
}

void PasteLastTests::ringWrongKeyCorruptAndTamper() {
    RingProfile profile;
    const QString path = profile.ringPath();
    KiviTextRing ring(path);
    ring.setScope(scopeA());
    QVERIFY(ring.recordText(QStringLiteral("first secret"), ring.captureToken()));
    const QByteArray original = readBytes(path);

    QByteArray tampered = original;
    tampered[tampered.size() / 2] = static_cast<char>(tampered.at(tampered.size() / 2) ^ 0x5a);
    QVERIFY(writeBytes(path, tampered));
    KiviTextRing broken(path);
    broken.setScope(scopeA());
    QCOMPARE(broken.persistenceError(), kLoadError);
    QCOMPARE(broken.count(), 0);
    QVERIFY(broken.mostRecent().isEmpty());
    QVERIFY(!broken.captureMostRecent().has_value());

    // A new record overwrites the corrupt file and clears the error.
    QVERIFY(broken.recordText(QStringLiteral("fresh secret"), broken.captureToken()));
    QVERIFY(broken.persistenceError().isEmpty());
    KiviTextRing healed(path);
    healed.setScope(scopeA());
    QVERIFY(healed.persistenceError().isEmpty());
    QCOMPARE(healed.mostRecent(), QStringLiteral("fresh secret"));

    const QByteArray plain = QJsonDocument(QJsonObject{
                                               {QStringLiteral("version"), 1},
                                               {QStringLiteral("owner"), QStringLiteral("user-a")},
                                               {QStringLiteral("orgId"), QStringLiteral("org-1")},
                                               {QStringLiteral("workspaceId"), QStringLiteral("ws-1")},
                                               {QStringLiteral("lastKivi"), QStringLiteral("wrong key")},
                                               {QStringLiteral("entries"), QJsonArray()},
                                           })
                                   .toJson(QJsonDocument::Compact);
    const QByteArray wrongKey(32, 'x');
    QVERIFY(writeBytes(path, Kivi::SecureStore::encrypt(plain, wrongKey)));
    KiviTextRing wrongKeyRing(path);
    wrongKeyRing.setScope(scopeA());
    QCOMPARE(wrongKeyRing.persistenceError(), kLoadError);
    QCOMPARE(wrongKeyRing.count(), 0);
    QVERIFY(wrongKeyRing.mostRecent().isEmpty());

    QVERIFY(writeBytes(path, "not json at all"));
    KiviTextRing badJson(path);
    badJson.setScope(scopeA());
    QCOMPARE(badJson.persistenceError(), kLoadError);
    QVERIFY(badJson.mostRecent().isEmpty());

    QVERIFY(writeBytes(path, R"({"version":1,"owner":"user-a","orgId":"org-1","workspaceId":"ws-1","entries":"nope"})"));
    KiviTextRing badEntries(path);
    badEntries.setScope(scopeA());
    QCOMPARE(badEntries.persistenceError(), kLoadError);

    QVERIFY(writeBytes(path, R"({"version":1,"entries":[]})"));
    KiviTextRing noOwner(path);
    noOwner.setScope(scopeA());
    QCOMPARE(noOwner.persistenceError(), kLoadError);
}

void PasteLastTests::ringEncryptionFailureNeverWritesPlaintext() {
    RingProfile profile;
    const QString path = profile.ringPath();
    bool fail = false;
    KiviRingCrypto crypto;
    crypto.encrypt = [&fail](const QByteArray &plain) {
        if (fail)
            return QByteArray();
        return Kivi::SecureStore::encrypt(plain,
                                          Kivi::SecureStore::dataKey(QStringLiteral("clipboard")));
    };
    KiviTextRing ring(path);
    ring.setCrypto(crypto);
    ring.setScope(scopeA());
    const KiviRingToken token = ring.captureToken();
    QVERIFY(ring.recordText(QStringLiteral("first"), token));
    QVERIFY(ring.persistenceError().isEmpty());
    const QByteArray firstBytes = readBytes(path);
    QVERIFY(Kivi::SecureStore::isEncrypted(firstBytes));

    fail = true;
    QVERIFY(ring.recordText(QStringLiteral("second pass"), token));
    QCOMPARE(ring.count(), 2);
    QCOMPARE(ring.mostRecent(), QStringLiteral("second pass"));
    QCOMPARE(ring.persistenceError(), kSaveError);
    QCOMPARE(readBytes(path), firstBytes);
    QVERIFY(!readBytes(path).contains("second pass"));

    KiviTextRing onDisk(path);
    onDisk.setScope(scopeA());
    QVERIFY(onDisk.persistenceError().isEmpty());
    QCOMPARE(onDisk.entryTexts(), QStringList({QStringLiteral("first")}));

    fail = false;
    QVERIFY(ring.recordText(QStringLiteral("third"), token));
    QVERIFY(ring.persistenceError().isEmpty());
    KiviTextRing saved(path);
    saved.setScope(scopeA());
    QCOMPARE(saved.entryTexts(),
             QStringList({QStringLiteral("third"), QStringLiteral("second pass"),
                          QStringLiteral("first")}));

    RingProfile identityProfile;
    KiviRingCrypto identity;
    identity.encrypt = [](const QByteArray &plain) { return plain; };
    KiviTextRing leaky(identityProfile.ringPath());
    leaky.setCrypto(identity);
    leaky.setScope(scopeA());
    QVERIFY(leaky.recordText(QStringLiteral("plain leak"), leaky.captureToken()));
    QCOMPARE(leaky.persistenceError(), kSaveError);
    QVERIFY(!QFile::exists(identityProfile.ringPath()));
    QVERIFY(!readBytes(identityProfile.ringPath()).contains("plain leak"));
}

void PasteLastTests::ringLegacyPlaintextMigration() {
    RingProfile profile;
    const QString path = profile.ringPath();
    const QByteArray legacy = R"({"version":1,"owner":"user-a","orgId":"org-1","workspaceId":"ws-1",
        "lastKivi":"legacy one","entries":[
          {"id":"e1","text":"legacy one","source":"kivi","createdAt":"2026-12-25T10:00:00.000Z"},
          {"id":"e2","text":"legacy two","source":"kivi","createdAt":"2026-12-25T09:00:00.000Z"}]})";
    QVERIFY(writeBytes(path, legacy));
    KiviTextRing ring(path);
    ring.setScope(scopeA());
    QVERIFY(ring.persistenceError().isEmpty());
    QCOMPARE(ring.count(), 2);
    QCOMPARE(ring.entryTexts(), QStringList({QStringLiteral("legacy one"), QStringLiteral("legacy two")}));
    QCOMPARE(ring.mostRecent(), QStringLiteral("legacy one"));
    QByteArray raw = readBytes(path);
    QVERIFY(Kivi::SecureStore::isEncrypted(raw));
    QVERIFY(!raw.contains("legacy one"));
    const QJsonObject migrated = decryptRingObject(path);
    QCOMPARE(migrated.value(QStringLiteral("lastKivi")).toString(), QStringLiteral("legacy one"));
    QCOMPARE(migrated.value(QStringLiteral("entries")).toArray().size(), 2);

    // PascalCase aliases are accepted and rewritten in the canonical shape.
    const QByteArray pascal = R"({"Owner":"user-a","OrgId":"org-1","WorkspaceId":"ws-1",
        "LastKivi":"old pascal","Entries":[
          {"Id":"p1","Text":"old pascal","Source":"kivi","CreatedAt":"2026-12-25T10:00:00.000Z"}]})";
    QVERIFY(writeBytes(path, pascal));
    KiviTextRing pascalRing(path);
    pascalRing.setScope(scopeA());
    QVERIFY(pascalRing.persistenceError().isEmpty());
    QCOMPARE(pascalRing.mostRecent(), QStringLiteral("old pascal"));
    QCOMPARE(pascalRing.entryTexts(), QStringList({QStringLiteral("old pascal")}));
    QVERIFY(Kivi::SecureStore::isEncrypted(readBytes(path)));
    const QJsonObject pascalMigrated = decryptRingObject(path);
    QCOMPARE(pascalMigrated.value(QStringLiteral("owner")).toString(), QStringLiteral("user-a"));
    QCOMPARE(pascalMigrated.value(QStringLiteral("lastKivi")).toString(), QStringLiteral("old pascal"));

    // A lastKivi-only legacy file migrates with no entries.
    const QByteArray lastOnly = R"({"owner":"user-a","orgId":"org-1","workspaceId":"ws-1",
        "lastKivi":"only last","entries":[]})";
    QVERIFY(writeBytes(path, lastOnly));
    KiviTextRing lastRing(path);
    lastRing.setScope(scopeA());
    QVERIFY(lastRing.persistenceError().isEmpty());
    QCOMPARE(lastRing.count(), 0);
    QCOMPARE(lastRing.mostRecent(), QStringLiteral("only last"));
    QVERIFY(Kivi::SecureStore::isEncrypted(readBytes(path)));
    KiviTextRing lastReloaded(path);
    lastReloaded.setScope(scopeA());
    QCOMPARE(lastReloaded.mostRecent(), QStringLiteral("only last"));
    QCOMPARE(lastReloaded.count(), 0);

    // Another account's plaintext file is left untouched and not shown.
    const QByteArray otherOwner = R"({"owner":"user-b","orgId":"org-1","workspaceId":"ws-1",
        "lastKivi":"other owner","entries":[]})";
    QVERIFY(writeBytes(path, otherOwner));
    KiviTextRing mismatched(path);
    mismatched.setScope(scopeA());
    QVERIFY(mismatched.persistenceError().isEmpty());
    QVERIFY(mismatched.mostRecent().isEmpty());
    QCOMPARE(readBytes(path), otherOwner);
}

void PasteLastTests::ringOwnerScopeAndTokenRules() {
    RingProfile profile;
    const QString path = profile.ringPath();
    KiviTextRing ring(path);
    ring.setCrypto(testCrypto());
    ring.setScope(scopeA());
    KiviRingToken token = ring.captureToken();
    QVERIFY(ring.recordText(QStringLiteral("alpha"), token));
    QCOMPARE(ring.entryTexts(), QStringList({QStringLiteral("alpha")}));

    // Repeating the same scope is a no-op: token stays current.
    ring.setScope(scopeA());
    QVERIFY(ring.isCurrent(token));
    QCOMPARE(ring.entryTexts(), QStringList({QStringLiteral("alpha")}));

    // Wrong owner/scope token rejected.
    KiviRingToken wrongUser = token;
    wrongUser.scope.userId = QStringLiteral("user-b");
    QVERIFY(!ring.recordText(QStringLiteral("wrong user"), wrongUser));
    KiviRingToken wrongOrg = token;
    wrongOrg.scope.orgId = QStringLiteral("org-2");
    QVERIFY(!ring.recordText(QStringLiteral("wrong org"), wrongOrg));
    KiviRingToken wrongWorkspace = token;
    wrongWorkspace.scope.workspaceId = QStringLiteral("ws-2");
    QVERIFY(!ring.recordText(QStringLiteral("wrong ws"), wrongWorkspace));
    QCOMPARE(ring.count(), 1);

    // Owner change clears in-memory state; switching back reloads this owner's file only.
    ring.setScope(scopeB());
    QCOMPARE(ring.count(), 0);
    QVERIFY(ring.mostRecent().isEmpty());
    QVERIFY(!ring.captureMostRecent().has_value());
    QVERIFY(!ring.isCurrent(token));
    QVERIFY(!ring.recordText(QStringLiteral("stale owner"), token));
    const KiviRingToken tokenB = ring.captureToken();
    QVERIFY(tokenB.isValid());
    QCOMPARE(tokenB.scope, scopeB());

    ring.setScope(scopeA());
    QCOMPARE(ring.entryTexts(), QStringList({QStringLiteral("alpha")}));
    QVERIFY(!ring.isCurrent(token));
    QVERIFY(ring.isCurrent(ring.captureToken()));
    token = ring.captureToken();
    QVERIFY(ring.recordText(QStringLiteral("beta"), token));
    QCOMPARE(ring.entryTexts(), QStringList({QStringLiteral("beta"), QStringLiteral("alpha")}));

    // Recording under another owner overwrites the single sidecar; old owner no longer loads it.
    ring.setScope(scopeB());
    const KiviRingToken tokenB2 = ring.captureToken();
    QVERIFY(ring.recordText(QStringLiteral("beta"), tokenB2));
    KiviTextRing oldOwner(path);
    oldOwner.setCrypto(testCrypto());
    oldOwner.setScope(scopeA());
    QVERIFY(oldOwner.persistenceError().isEmpty());
    QCOMPARE(oldOwner.count(), 0);
    QVERIFY(oldOwner.mostRecent().isEmpty());
    KiviTextRing newOwner(path);
    newOwner.setCrypto(testCrypto());
    newOwner.setScope(scopeB());
    QCOMPARE(newOwner.entryTexts(), QStringList({QStringLiteral("beta")}));

    // Epoch bump rejects old tokens while state stays available with a fresh token.
    KiviTextRing epochRing(profile.ringPath() + QStringLiteral(".epoch"));
    epochRing.setCrypto(testCrypto());
    epochRing.setScope(scopeA());
    KiviRingToken epochToken = epochRing.captureToken();
    QVERIFY(epochRing.recordText(QStringLiteral("epoch base"), epochToken));
    const std::optional<KiviRingSnapshot> oldSnapshot = epochRing.captureMostRecent();
    QVERIFY(oldSnapshot.has_value());
    epochRing.advanceEpoch();
    QVERIFY(!epochRing.isCurrent(epochToken));
    QVERIFY(!epochRing.isCurrent(oldSnapshot->token));
    QVERIFY(!epochRing.recordText(QStringLiteral("stale epoch"), epochToken));
    const std::optional<KiviRingSnapshot> freshSnapshot = epochRing.captureMostRecent();
    QVERIFY(freshSnapshot.has_value());
    QCOMPARE(freshSnapshot->text, QStringLiteral("epoch base"));
    QVERIFY(epochRing.isCurrent(freshSnapshot->token));
    QVERIFY(epochRing.recordText(QStringLiteral("fresh epoch"), freshSnapshot->token));
    QCOMPARE(epochRing.entryTexts(),
             QStringList({QStringLiteral("fresh epoch"), QStringLiteral("epoch base")}));
    QVERIFY(!epochRing.recordText(QStringLiteral("late"), oldSnapshot->token));

    // Owner/scope fields are validated after decrypt; missing org/workspace is the legacy shape.
    RingProfile encryptedProfile;
    const QString encryptedPath = encryptedProfile.ringPath();
    auto writeEncrypted = [&](const QJsonObject &object) {
        const QByteArray plain = QJsonDocument(object).toJson(QJsonDocument::Compact);
        return writeBytes(encryptedPath, encryptedWithClipboardKey(plain));
    };
    QJsonObject payload{
        {QStringLiteral("version"), 1},
        {QStringLiteral("owner"), QStringLiteral("user-a")},
        {QStringLiteral("orgId"), QStringLiteral("org-1")},
        {QStringLiteral("workspaceId"), QStringLiteral("ws-1")},
        {QStringLiteral("lastKivi"), QStringLiteral("scoped text")},
        {QStringLiteral("entries"), QJsonArray()},
    };
    QVERIFY(writeEncrypted(payload));
    KiviTextRing good(encryptedPath);
    good.setScope(scopeA());
    QVERIFY(good.persistenceError().isEmpty());
    QCOMPARE(good.mostRecent(), QStringLiteral("scoped text"));

    payload.insert(QStringLiteral("owner"), QStringLiteral("user-b"));
    QVERIFY(writeEncrypted(payload));
    KiviTextRing wrongOwner(encryptedPath);
    wrongOwner.setScope(scopeA());
    QVERIFY(wrongOwner.persistenceError().isEmpty());
    QVERIFY(wrongOwner.mostRecent().isEmpty());

    payload.insert(QStringLiteral("owner"), QStringLiteral("user-a"));
    payload.insert(QStringLiteral("orgId"), QStringLiteral("org-2"));
    QVERIFY(writeEncrypted(payload));
    KiviTextRing wrongOrgRing(encryptedPath);
    wrongOrgRing.setScope(scopeA());
    QVERIFY(wrongOrgRing.persistenceError().isEmpty());
    QVERIFY(wrongOrgRing.mostRecent().isEmpty());

    payload.insert(QStringLiteral("orgId"), QStringLiteral("org-1"));
    payload.insert(QStringLiteral("workspaceId"), QStringLiteral("ws-9"));
    QVERIFY(writeEncrypted(payload));
    KiviTextRing wrongWsRing(encryptedPath);
    wrongWsRing.setScope(scopeA());
    QVERIFY(wrongWsRing.persistenceError().isEmpty());
    QVERIFY(wrongWsRing.mostRecent().isEmpty());

    payload.remove(QStringLiteral("orgId"));
    payload.remove(QStringLiteral("workspaceId"));
    QVERIFY(writeEncrypted(payload));
    KiviTextRing legacyScope(encryptedPath);
    legacyScope.setScope(scopeA());
    QVERIFY(legacyScope.persistenceError().isEmpty());
    QCOMPARE(legacyScope.mostRecent(), QStringLiteral("scoped text"));

    // Signed out: no token, no snapshot, recording rejected.
    KiviTextRing signedOut(encryptedProfile.ringPath() + QStringLiteral(".out"));
    signedOut.setCrypto(testCrypto());
    signedOut.setScope(scopeA());
    QVERIFY(signedOut.recordText(QStringLiteral("signed in"), signedOut.captureToken()));
    const KiviRingToken beforeSignOut = signedOut.captureToken();
    signedOut.setScope(KiviRingScope{});
    QVERIFY(!signedOut.captureToken().isValid());
    QVERIFY(!signedOut.isCurrent(beforeSignOut));
    QVERIFY(signedOut.mostRecent().isEmpty());
    QVERIFY(!signedOut.recordText(QStringLiteral("nope"), beforeSignOut));
}

void PasteLastTests::ringIncognitoSnapshotAndRecordLatest() {
    RingProfile profile;
    KiviTextRing ring(profile.ringPath());
    ring.setCrypto(testCrypto());
    ring.setScope(scopeA());
    const KiviRingToken token = ring.captureToken();
    QVERIFY(ring.recordText(QStringLiteral("before incognito"), token));
    const QByteArray beforeBytes = readBytes(profile.ringPath());
    QVERIFY(!ring.captureMostRecent()->text.isEmpty());

    ring.setIncognito(true);
    QVERIFY(ring.incognito());
    QVERIFY(!ring.recordText(QStringLiteral("secret"), token));
    QList<KiviRingDictationRow> rows{
        {QStringLiteral("user-a"), QStringLiteral("org-1"), QStringLiteral("ws-1"),
         QStringLiteral("dictate"), QStringLiteral("secret dictation"), QStringLiteral("complete")},
    };
    QVERIFY(!ring.recordLatestDictation(rows, token));
    QCOMPARE(ring.count(), 1);
    QCOMPARE(readBytes(profile.ringPath()), beforeBytes);

    // Windows parity: paste-last still sees the last pre-incognito kivi text.
    const std::optional<KiviRingSnapshot> snapshot = ring.captureMostRecent();
    QVERIFY(snapshot.has_value());
    QCOMPARE(snapshot->text, QStringLiteral("before incognito"));
    QVERIFY(ring.isCurrent(snapshot->token));
    QCOMPARE(ring.mostRecent(), QStringLiteral("before incognito"));

    ring.setIncognito(false);
    QVERIFY(ring.recordText(QStringLiteral("after incognito"), token));
    QCOMPARE(ring.entryTexts(),
             QStringList({QStringLiteral("after incognito"), QStringLiteral("before incognito")}));

    KiviTextRing empty(profile.ringPath() + QStringLiteral(".empty"));
    empty.setScope(scopeA());
    QVERIFY(!empty.captureMostRecent().has_value());
    QVERIFY(empty.mostRecent().isEmpty());
}

void PasteLastTests::ringRecordLatestDictationSelection() {
    RingProfile profile;
    KiviTextRing ring(profile.ringPath());
    ring.setCrypto(testCrypto());
    ring.setScope(scopeA());
    const KiviRingToken token = ring.captureToken();

    QList<KiviRingDictationRow> rows;
    rows.append({QStringLiteral("user-b"), QStringLiteral("org-1"), QStringLiteral("ws-1"),
                 QStringLiteral("dictate"), QStringLiteral("other account"),
                 QStringLiteral("complete")});
    rows.append({QStringLiteral("user-a"), QStringLiteral("org-1"), QStringLiteral("ws-1"),
                 QStringLiteral("format"), QStringLiteral("not a mode"), QStringLiteral("complete")});
    rows.append({QStringLiteral("user-a"), QStringLiteral("org-1"), QStringLiteral("ws-1"),
                 QStringLiteral("dictate"), QStringLiteral("   "), QStringLiteral("complete")});
    rows.append({QStringLiteral("user-a"), QStringLiteral("org-1"), QStringLiteral("ws-1"),
                 QStringLiteral("dictate"), QStringLiteral("raw text"), QStringLiteral("rawOnly")});
    rows.append({QStringLiteral("user-a"), QStringLiteral("org-1"), QStringLiteral("ws-1"),
                 QStringLiteral("edit"), QStringLiteral("audio text"),
                 QStringLiteral("audioPending")});
    rows.append({QStringLiteral("user-a"), QStringLiteral("org-1"), QStringLiteral("ws-2"),
                 QStringLiteral("dictate"), QStringLiteral("other workspace"),
                 QStringLiteral("complete")});
    rows.append({QStringLiteral("user-a"), QStringLiteral("org-2"), QStringLiteral("ws-1"),
                 QStringLiteral("dictate"), QStringLiteral("other org"),
                 QStringLiteral("complete")});
    rows.append({QStringLiteral("user-a"), QStringLiteral("org-1"), QStringLiteral("ws-1"),
                 QStringLiteral("dictate"), QStringLiteral("picked dictate"),
                 QStringLiteral("complete")});
    rows.append({QStringLiteral("user-a"), QStringLiteral("org-1"), QStringLiteral("ws-1"),
                 QStringLiteral("dictateEdit"), QStringLiteral("later row"),
                 QStringLiteral("complete")});
    QVERIFY(ring.recordLatestDictation(rows, token));
    QCOMPARE(ring.entryTexts(), QStringList({QStringLiteral("picked dictate")}));
    QCOMPARE(ring.mostRecent(), QStringLiteral("picked dictate"));

    QList<KiviRingDictationRow> editOnly{
        {QStringLiteral("user-a"), QStringLiteral("org-1"), QStringLiteral("ws-1"),
         QStringLiteral("edit"), QStringLiteral("picked edit"), QStringLiteral("failed")},
    };
    QVERIFY(ring.recordLatestDictation(editOnly, token));
    QCOMPARE(ring.mostRecent(), QStringLiteral("picked edit"));

    QList<KiviRingDictationRow> dictateEditOnly{
        {QStringLiteral("user-a"), QStringLiteral("org-1"), QStringLiteral("ws-1"),
         QStringLiteral("dictateEdit"), QStringLiteral("picked dictateEdit"),
         QStringLiteral("complete")},
    };
    QVERIFY(ring.recordLatestDictation(dictateEditOnly, token));
    QCOMPARE(ring.mostRecent(), QStringLiteral("picked dictateEdit"));

    const int countBefore = ring.count();
    QList<KiviRingDictationRow> noMatch{
        {QStringLiteral("user-b"), QStringLiteral("org-1"), QStringLiteral("ws-1"),
         QStringLiteral("dictate"), QStringLiteral("nope"), QStringLiteral("complete")},
        {QStringLiteral("user-a"), QStringLiteral("org-1"), QStringLiteral("ws-1"),
         QStringLiteral("dictate"), QStringLiteral("nope"), QStringLiteral("rawOnly")},
    };
    QVERIFY(!ring.recordLatestDictation(noMatch, token));
    QCOMPARE(ring.count(), countBefore);

    KiviRingToken stale = token;
    stale.epoch = token.epoch - 1;
    QVERIFY(!ring.recordLatestDictation(editOnly, stale));
    ring.setIncognito(true);
    QVERIFY(!ring.recordLatestDictation(editOnly, token));
    ring.setIncognito(false);
}

void PasteLastTests::ringClearVisibleLeavesKivi() {
    RingProfile profile;
    Kivi::ClipboardHistory visible(profile.clipboardPath());
    visible.setEnabled(true);
    visible.setOwner(QStringLiteral("user-a"));
    visible.recordText(QStringLiteral("visible clip"), QStringLiteral("general"));
    QVERIFY(QFile::exists(profile.clipboardPath()));

    KiviTextRing ring(profile.ringPath());
    ring.setCrypto(testCrypto());
    ring.setScope(scopeA());
    QVERIFY(ring.recordText(QStringLiteral("kivi text"), ring.captureToken()));
    QByteArray sidecarBefore = readBytes(profile.ringPath());

    visible.clear();
    QVERIFY(!QFile::exists(profile.clipboardPath()));
    QVERIFY(QFile::exists(profile.ringPath()));
    QCOMPARE(readBytes(profile.ringPath()), sidecarBefore);
    KiviTextRing afterVisibleClear(profile.ringPath());
    afterVisibleClear.setCrypto(testCrypto());
    afterVisibleClear.setScope(scopeA());
    QCOMPARE(afterVisibleClear.mostRecent(), QStringLiteral("kivi text"));

    visible.setEnabled(true);
    visible.recordText(QStringLiteral("visible again"), QStringLiteral("general"));
    QVERIFY(QFile::exists(profile.clipboardPath()));
    ring.clear();
    QVERIFY(!QFile::exists(profile.ringPath()));
    QVERIFY(QFile::exists(profile.clipboardPath()));
    KiviTextRing ringReload(profile.ringPath());
    ringReload.setCrypto(testCrypto());
    ringReload.setScope(scopeA());
    QVERIFY(ringReload.mostRecent().isEmpty());
    Kivi::ClipboardHistory visibleReload(profile.clipboardPath());
    visibleReload.setEnabled(true);
    visibleReload.setOwner(QStringLiteral("user-a"));
    QCOMPARE(visibleReload.count(), 1);
}

void PasteLastTests::ringPurgeBeforeAndUndatedLast() {
    RingProfile profile;
    QDateTime clock = utc("2026-12-25T10:00:00.000Z");
    KiviTextRing ring(profile.ringPath());
    ring.setCrypto(testCrypto());
    ring.setClock([&clock]() { return clock; });
    ring.setScope(scopeA());
    const KiviRingToken token = ring.captureToken();
    QVERIFY(ring.recordText(QStringLiteral("old"), token));
    clock = utc("2026-12-25T11:00:00.000Z");
    QVERIFY(ring.recordText(QStringLiteral("mid"), token));
    clock = utc("2026-12-25T12:00:00.000Z");
    QVERIFY(ring.recordText(QStringLiteral("new"), token));
    QCOMPARE(ring.entryTexts(),
             QStringList({QStringLiteral("new"), QStringLiteral("mid"), QStringLiteral("old")}));

    QSignalSpy changedSpy(&ring, &KiviTextRing::changed);
    ring.purgeBefore(utc("2026-12-25T11:00:00.000Z"));
    QCOMPARE(changedSpy.count(), 1);
    QCOMPARE(ring.entryTexts(), QStringList({QStringLiteral("new"), QStringLiteral("mid")}));
    QCOMPARE(ring.mostRecent(), QStringLiteral("new"));
    QVERIFY(!ring.isCurrent(token));
    QVERIFY(!ring.recordText(QStringLiteral("stale"), token));
    KiviTextRing reloaded(profile.ringPath());
    reloaded.setCrypto(testCrypto());
    reloaded.setScope(scopeA());
    QCOMPARE(reloaded.entryTexts(), QStringList({QStringLiteral("new"), QStringLiteral("mid")}));

    // Invalid cutoff and a cutoff removing nothing are no-ops.
    ring.purgeBefore(QDateTime());
    QCOMPARE(ring.entryTexts(), QStringList({QStringLiteral("new"), QStringLiteral("mid")}));
    ring.purgeBefore(utc("2026-12-25T10:30:00.000Z"));
    QCOMPARE(ring.entryTexts(), QStringList({QStringLiteral("new"), QStringLiteral("mid")}));

    ring.purgeBefore(utc("2026-12-25T12:00:00.001Z"));
    QCOMPARE(ring.count(), 0);
    QVERIFY(ring.mostRecent().isEmpty());
    QVERIFY(!QFile::exists(profile.ringPath()));

    // lastKivi falls back to the newest kept entry when its entry is purged.
    RingProfile fallbackProfile;
    QDateTime fallbackClock = utc("2026-12-25T10:00:00.000Z");
    KiviTextRing fallback(fallbackProfile.ringPath());
    fallback.setCrypto(testCrypto());
    fallback.setClock([&fallbackClock]() { return fallbackClock; });
    fallback.setScope(scopeA());
    const KiviRingToken fallbackToken = fallback.captureToken();
    QVERIFY(fallback.recordText(QStringLiteral("kept newer"), fallbackToken));
    fallbackClock = utc("2026-12-25T05:00:00.000Z");
    QVERIFY(fallback.recordText(QStringLiteral("purged last"), fallbackToken));
    QCOMPARE(fallback.mostRecent(), QStringLiteral("purged last"));
    fallback.purgeBefore(utc("2026-12-25T08:00:00.000Z"));
    QCOMPARE(fallback.entryTexts(), QStringList({QStringLiteral("kept newer")}));
    QCOMPARE(fallback.mostRecent(), QStringLiteral("kept newer"));
    KiviTextRing fallbackReloaded(fallbackProfile.ringPath());
    fallbackReloaded.setCrypto(testCrypto());
    fallbackReloaded.setScope(scopeA());
    QCOMPARE(fallbackReloaded.entryTexts(), QStringList({QStringLiteral("kept newer")}));
    QCOMPARE(fallbackReloaded.mostRecent(), QStringLiteral("kept newer"));

    // A lastKivi with no dated backing entry is dropped by a purge.
    RingProfile undatedProfile;
    const QByteArray undated = R"({"owner":"user-a","orgId":"org-1","workspaceId":"ws-1",
        "lastKivi":"orphan","entries":[]})";
    QVERIFY(writeBytes(undatedProfile.ringPath(), undated));
    KiviTextRing undatedRing(undatedProfile.ringPath());
    undatedRing.setCrypto(testCrypto());
    undatedRing.setScope(scopeA());
    QCOMPARE(undatedRing.mostRecent(), QStringLiteral("orphan"));
    undatedRing.purgeBefore(utc("2026-01-01T00:00:00.000Z"));
    QVERIFY(undatedRing.mostRecent().isEmpty());
    QCOMPARE(undatedRing.count(), 0);
    QVERIFY(!QFile::exists(undatedProfile.ringPath()));
}

void PasteLastTests::ringPurgeOwnerBefore() {
    RingProfile profile;
    const QString path = profile.ringPath();
    QDateTime clock = utc("2026-12-25T10:00:00.000Z");
    KiviTextRing ring(path);
    ring.setClock([&clock]() { return clock; });
    ring.setScope(scopeA());
    const KiviRingToken token = ring.captureToken();
    QVERIFY(ring.recordText(QStringLiteral("old secret"), token));
    clock = utc("2026-12-25T11:00:00.000Z");
    QVERIFY(ring.recordText(QStringLiteral("newer secret"), token));
    QVERIFY(ring.recordText(QStringLiteral("oldest secret"), token));
    // "oldest secret" sits at 11:00, "newer secret" is replaced at the same time; add an older one.
    clock = utc("2026-12-25T09:00:00.000Z");
    QVERIFY(ring.recordText(QStringLiteral("ancient secret"), token));
    clock = utc("2026-12-25T12:00:00.000Z");
    QVERIFY(ring.recordText(QStringLiteral("latest secret"), token));
    const QByteArray before = readBytes(path);
    QVERIFY(Kivi::SecureStore::isEncrypted(before));

    QVERIFY(!ring.purgeOwnerBefore(QString(), utc("2026-12-25T12:00:00.000Z"), QStringLiteral("org-1"),
                                   QStringLiteral("ws-1"), false));
    QVERIFY(!ring.purgeOwnerBefore(QStringLiteral("user-a"), QDateTime(), QStringLiteral("org-1"),
                                   QStringLiteral("ws-1"), false));
    QVERIFY(ring.purgeOwnerBefore(QStringLiteral("user-b"), utc("2026-12-25T12:00:00.000Z"),
                                  QStringLiteral("org-1"), QStringLiteral("ws-1"), false));
    QVERIFY(ring.purgeOwnerBefore(QStringLiteral("user-a"), utc("2026-12-25T12:00:00.000Z"),
                                  QStringLiteral("org-2"), QStringLiteral("ws-1"), false));
    QVERIFY(ring.purgeOwnerBefore(QStringLiteral("user-a"), utc("2026-12-25T12:00:00.000Z"),
                                  QStringLiteral("org-1"), QStringLiteral("ws-2"), false));
    QCOMPARE(readBytes(path), before);
    QCOMPARE(ring.count(), 5);

    // Purges strictly before the cutoff, keeps newer entries, reloads the loaded scope.
    QVERIFY(ring.purgeOwnerBefore(QStringLiteral("user-a"), utc("2026-12-25T11:00:00.000Z"),
                                  QStringLiteral("org-1"), QStringLiteral("ws-1"), false));
    QVERIFY(!ring.isCurrent(token));
    QStringList expected = ring.entryTexts();
    QVERIFY(!expected.contains(QStringLiteral("ancient secret")));
    QVERIFY(!expected.contains(QStringLiteral("old secret")));
    QVERIFY(expected.contains(QStringLiteral("newer secret")));
    QVERIFY(expected.contains(QStringLiteral("latest secret")));
    QCOMPARE(ring.mostRecent(), QStringLiteral("latest secret"));
    const QByteArray afterPurge = readBytes(path);
    QVERIFY(Kivi::SecureStore::isEncrypted(afterPurge));
    QVERIFY(!afterPurge.contains("ancient secret"));
    const QJsonObject decrypted = decryptRingObject(path);
    QCOMPARE(decrypted.value(QStringLiteral("owner")).toString(), QStringLiteral("user-a"));
    QCOMPARE(decrypted.value(QStringLiteral("orgId")).toString(), QStringLiteral("org-1"));
    QCOMPARE(decrypted.value(QStringLiteral("workspaceId")).toString(), QStringLiteral("ws-1"));

    // accountWide ignores org/workspace.
    QVERIFY(ring.purgeOwnerBefore(QStringLiteral("user-a"), utc("2026-12-25T12:00:00.000Z"),
                                  QStringLiteral("wrong-org"), QStringLiteral("wrong-ws"), true));
    QCOMPARE(ring.entryTexts(), QStringList({QStringLiteral("latest secret")}));
    QCOMPARE(ring.mostRecent(), QStringLiteral("latest secret"));

    // Finish this file before another profile changes the clipboard key path.
    QVERIFY(ring.purgeOwnerBefore(QStringLiteral("user-a"), utc("2026-12-25T13:00:00.000Z"),
                                  QStringLiteral("org-1"), QStringLiteral("ws-1"), false));
    QCOMPARE(ring.count(), 0);
    QVERIFY(ring.mostRecent().isEmpty());
    QVERIFY(!QFile::exists(path));

    // Owed retry for another account while signed in elsewhere leaves our state alone.
    RingProfile retryProfile;
    QDateTime retryClock = utc("2026-12-25T10:00:00.000Z");
    KiviTextRing retryOwner(retryProfile.ringPath());
    retryOwner.setClock([&retryClock]() { return retryClock; });
    retryOwner.setScope(scopeA());
    QVERIFY(retryOwner.recordText(QStringLiteral("owner old"), retryOwner.captureToken()));
    retryClock = utc("2026-12-25T12:00:00.000Z");
    QVERIFY(retryOwner.recordText(QStringLiteral("owner new"), retryOwner.captureToken()));
    KiviTextRing otherAccount(retryProfile.ringPath());
    otherAccount.setScope(scopeB());
    QVERIFY(otherAccount.entryTexts().isEmpty());
    QVERIFY(otherAccount.purgeOwnerBefore(QStringLiteral("user-a"), utc("2026-12-25T11:00:00.000Z"),
                                          QStringLiteral("org-1"), QStringLiteral("ws-1"), false));
    KiviTextRing retryReloaded(retryProfile.ringPath());
    retryReloaded.setScope(scopeA());
    QCOMPARE(retryReloaded.entryTexts(), QStringList({QStringLiteral("owner new")}));

    // Corrupt file: failure, untouched.
    QVERIFY(writeBytes(path, "garbage bytes"));
    KiviTextRing corrupt(path);
    corrupt.setScope(scopeA());
    QCOMPARE(corrupt.persistenceError(), kLoadError);
    QVERIFY(!corrupt.purgeOwnerBefore(QStringLiteral("user-a"), utc("2026-12-25T13:00:00.000Z"),
                                      QStringLiteral("org-1"), QStringLiteral("ws-1"), false));
    QCOMPARE(readBytes(path), QByteArray("garbage bytes"));

    // Encryption failure on rewrite: failure, file unchanged, no plaintext.
    RingProfile failProfile;
    bool fail = false;
    KiviRingCrypto crypto;
    crypto.encrypt = [&fail](const QByteArray &plain) {
        if (fail)
            return QByteArray();
        return Kivi::SecureStore::encrypt(plain,
                                          Kivi::SecureStore::dataKey(QStringLiteral("clipboard")));
    };
    QDateTime failClock = utc("2026-12-25T10:00:00.000Z");
    KiviTextRing failRing(failProfile.ringPath());
    failRing.setCrypto(crypto);
    failRing.setClock([&failClock]() { return failClock; });
    failRing.setScope(scopeA());
    QVERIFY(failRing.recordText(QStringLiteral("keep fail old"), failRing.captureToken()));
    failClock = utc("2026-12-25T12:00:00.000Z");
    QVERIFY(failRing.recordText(QStringLiteral("keep fail new"), failRing.captureToken()));
    const QByteArray failBefore = readBytes(failProfile.ringPath());
    fail = true;
    QVERIFY(!failRing.purgeOwnerBefore(QStringLiteral("user-a"), utc("2026-12-25T11:00:00.000Z"),
                                       QStringLiteral("org-1"), QStringLiteral("ws-1"), false));
    QCOMPARE(readBytes(failProfile.ringPath()), failBefore);
    QCOMPARE(failRing.entryTexts(),
             QStringList({QStringLiteral("keep fail new"), QStringLiteral("keep fail old")}));
    QVERIFY(!readBytes(failProfile.ringPath()).contains("keep fail old"));
    fail = false;
    QVERIFY(failRing.purgeOwnerBefore(QStringLiteral("user-a"), utc("2026-12-25T11:00:00.000Z"),
                                      QStringLiteral("org-1"), QStringLiteral("ws-1"), false));
    QCOMPARE(failRing.entryTexts(), QStringList({QStringLiteral("keep fail new")}));
}

void PasteLastTests::ringClearSignOutAndAccountBoundary() {
    RingProfile profile;
    const QString path = profile.ringPath();
    KiviTextRing ring(path);
    ring.setCrypto(testCrypto());
    ring.setScope(scopeA());
    const KiviRingToken token = ring.captureToken();
    QVERIFY(ring.recordText(QStringLiteral("sign out text"), token));
    QVERIFY(writeBytes(path + QStringLiteral(".tmp"), "leftover"));
    QSignalSpy changedSpy(&ring, &KiviTextRing::changed);

    ring.clear();
    QCOMPARE(changedSpy.count(), 1);
    QVERIFY(!QFile::exists(path));
    QVERIFY(!QFile::exists(path + QStringLiteral(".tmp")));
    QCOMPARE(ring.count(), 0);
    QVERIFY(ring.mostRecent().isEmpty());
    QVERIFY(ring.persistenceError().isEmpty());
    QVERIFY(!ring.captureToken().isValid());
    QVERIFY(!ring.isCurrent(token));
    QVERIFY(!ring.recordText(QStringLiteral("after clear stale"), token));

    // Refreshing the same scope after clear reloads empty state and issues a fresh token.
    ring.setScope(scopeA());
    QVERIFY(ring.persistenceError().isEmpty());
    QCOMPARE(ring.count(), 0);
    const KiviRingToken fresh = ring.captureToken();
    QVERIFY(fresh.isValid());
    QVERIFY(ring.recordText(QStringLiteral("after sign in"), fresh));
    QVERIFY(QFile::exists(path));

    // Account-wide purge removes everything through the owed-deletion path.
    QVERIFY(ring.purgeOwnerBefore(QStringLiteral("user-a"), QDateTime::currentDateTimeUtc().addSecs(5),
                                  QString{}, QString{}, true));
    QCOMPARE(ring.count(), 0);
    QVERIFY(ring.mostRecent().isEmpty());
    QVERIFY(!QFile::exists(path));
}

void PasteLastTests::copyStringsAreExact() {
    QCOMPARE(Kivi::PasteLastText::settingsRowLabel(), QStringLiteral("Paste last content"));
    QCOMPARE(Kivi::PasteLastText::settingsDescription(),
             QStringLiteral("Re-insert your last Kivi text where the cursor is."));
    QCOMPARE(Kivi::PasteLastText::sheetRowLabel(), QStringLiteral("Paste your last take"));
    QCOMPARE(Kivi::PasteLastText::invalidChordMessage(),
             QStringLiteral("Choose a modifier plus one key, different from your talk shortcuts."));
    QCOMPARE(Kivi::PasteLastText::bindFailedMessage(),
             QStringLiteral("Choose a modifier plus one key that is not already in use."));
    QCOMPARE(Kivi::PasteLastText::bindConflictMessage(),
             QStringLiteral("That shortcut is already in use. Choose another."));
    QCOMPARE(Kivi::PasteLastText::registrationUnavailableMessage(),
             QStringLiteral("Shortcut registration is unavailable."));
    QCOMPARE(Kivi::PasteLastText::pasteSwitchedOffMessage(),
             QStringLiteral("Pasting is switched off for now. Copy it from Clipboard instead."));
    QCOMPARE(Kivi::PasteLastText::pasteFailedMessage(),
             QStringLiteral("Couldn\u2019t paste here \u2014 focus an editable field and try again."));
    QCOMPARE(Kivi::PasteLastText::manualCopyBannerMessage(),
             QStringLiteral("the paste may still appear. check the console before pasting again."));
    QCOMPARE(PasteLastSettingsModel::settingsRowLabel(), Kivi::PasteLastText::settingsRowLabel());
    QCOMPARE(PasteLastSettingsModel::settingsDescription(),
             Kivi::PasteLastText::settingsDescription());
    QCOMPARE(PasteLastSettingsModel::sheetRowLabel(), Kivi::PasteLastText::sheetRowLabel());
    QVERIFY(Kivi::PasteLastText::pasteFailedMessage().contains(QChar(0x2019)));
    QVERIFY(Kivi::PasteLastText::pasteFailedMessage().contains(QChar(0x2014)));
}

void PasteLastTests::chordParserFormatterAndValidation() {
    QVERIFY(!Kivi::parseKeyChord(QString()).has_value());
    QVERIFY(!Kivi::parseKeyChord(QStringLiteral("   ")).has_value());
    QVERIFY(!Kivi::parseKeyChord(QStringLiteral("P")).has_value());
    QVERIFY(!Kivi::parseKeyChord(QStringLiteral("Ctrl")).has_value());
    QVERIFY(!Kivi::parseKeyChord(QStringLiteral("Ctrl+Alt")).has_value());
    QVERIFY(!Kivi::parseKeyChord(QStringLiteral("Ctrl+A+B")).has_value());
    QVERIFY(!Kivi::parseKeyChord(QStringLiteral("Ctrl+Ctrl+P")).has_value());
    QVERIFY(!Kivi::parseKeyChord(QStringLiteral("Ctrl+Bogus")).has_value());
    QVERIFY(!Kivi::parseKeyChord(QStringLiteral("Ctrl+F13")).has_value());
    QVERIFY(!Kivi::parseKeyChord(QStringLiteral("Ctrl+F0")).has_value());
    QVERIFY(!Kivi::parseKeyChord(QStringLiteral("Ctrl+Alt+")).has_value());
    QVERIFY(!Kivi::parseKeyChord(QStringLiteral("+P")).has_value());

    const auto ctrlAltP = Kivi::parseKeyChord(QStringLiteral("ctrl + alt + p"));
    QVERIFY(ctrlAltP.has_value());
    QCOMPARE(Kivi::formatKeyChord(*ctrlAltP), QStringLiteral("Ctrl+Alt+P"));
    const auto superAltE = Kivi::parseKeyChord(QStringLiteral("alt+super+e"));
    QVERIFY(superAltE.has_value());
    QCOMPARE(Kivi::formatKeyChord(*superAltE), QStringLiteral("Super+Alt+E"));
    const auto controlMetaShiftF5 =
        Kivi::parseKeyChord(QStringLiteral("control+meta+shift+f5"));
    QVERIFY(controlMetaShiftF5.has_value());
    QCOMPARE(Kivi::formatKeyChord(*controlMetaShiftF5), QStringLiteral("Ctrl+Super+Shift+F5"));
    const auto ctrlSpace = Kivi::parseKeyChord(QStringLiteral("Ctrl+Space"));
    QVERIFY(ctrlSpace.has_value());
    QCOMPARE(Kivi::formatKeyChord(*ctrlSpace), QStringLiteral("Ctrl+Space"));
    const auto ctrlMod4Return = Kivi::parseKeyChord(QStringLiteral("return+mod4+ctrl"));
    QVERIFY(ctrlMod4Return.has_value());
    QCOMPARE(Kivi::formatKeyChord(*ctrlMod4Return), QStringLiteral("Ctrl+Super+Enter"));
    const auto ctrlSlash = Kivi::parseKeyChord(QStringLiteral("Ctrl+/"));
    QVERIFY(ctrlSlash.has_value());
    QCOMPARE(Kivi::formatKeyChord(*ctrlSlash), QStringLiteral("Ctrl+/"));
    QVERIFY(Kivi::isValidPasteLastChord(QStringLiteral("Alt+Space")));
    QVERIFY(!Kivi::isValidPasteLastChord(QStringLiteral("Right Alt")));
    QVERIFY(Kivi::formatKeyChord(Kivi::KeyChord{}).isEmpty());

    PasteLastReservedChords reserved;
    reserved.talk = QStringLiteral("Ctrl+Alt+Space");
    reserved.edit = QStringLiteral("Super+Alt+E");
    reserved.heyKivi = QStringLiteral("Ctrl+Alt+H");
    const QString invalid = Kivi::PasteLastText::invalidChordMessage();
    QCOMPARE(Kivi::validatePasteLastChord(QString(), reserved), invalid);
    QCOMPARE(Kivi::validatePasteLastChord(QStringLiteral("Ctrl+Alt"), reserved), invalid);
    QCOMPARE(Kivi::validatePasteLastChord(QStringLiteral("Ctrl+Alt+Space"), reserved), invalid);
    QCOMPARE(Kivi::validatePasteLastChord(QStringLiteral("Ctrl+Alt+Shift+Space"), reserved), invalid);
    QCOMPARE(Kivi::validatePasteLastChord(QStringLiteral("Super+Alt+E"), reserved), invalid);
    QCOMPARE(Kivi::validatePasteLastChord(QStringLiteral("Ctrl+Alt+H"), reserved), invalid);
    QCOMPARE(Kivi::validatePasteLastChord(QStringLiteral("Ctrl+Alt+H+Shift"), reserved), invalid);
    QVERIFY(Kivi::validatePasteLastChord(QStringLiteral("Ctrl+Alt+P"), reserved).isEmpty());
    QVERIFY(Kivi::validatePasteLastChord(QStringLiteral("Alt+Space"), reserved).isEmpty());
    QVERIFY(Kivi::validatePasteLastChord(QStringLiteral("Ctrl+Space"), reserved).isEmpty());

    PasteLastReservedChords modifierOnly;
    modifierOnly.talk = QStringLiteral("Right Alt");
    QVERIFY(Kivi::validatePasteLastChord(QStringLiteral("Alt+P"), modifierOnly).isEmpty());
    QVERIFY(Kivi::validatePasteLastChord(QStringLiteral("Ctrl+Alt+P"), modifierOnly).isEmpty());
}

void PasteLastTests::settingsFilePersistence() {
    QTemporaryDir dir;
    const QString path = dir.path() + QStringLiteral("/config/settings.json");
    QVERIFY(writeBytes(path, R"({"languageHint":"hi-IN","autoPaste":false,"sounds":true})"));

    PasteLastSettingsFile store(path);
    QVERIFY(store.chord().isEmpty());
    QVERIFY(store.setChord(QStringLiteral("Ctrl+Alt+P")));
    QVERIFY(store.lastError().isEmpty());
    PasteLastSettingsFile reopened(path);
    QCOMPARE(reopened.chord(), QStringLiteral("Ctrl+Alt+P"));
    QJsonObject object = QJsonDocument::fromJson(readBytes(path)).object();
    QCOMPARE(object.value(QStringLiteral("pasteLastChord")).toString(), QStringLiteral("Ctrl+Alt+P"));
    QCOMPARE(object.value(QStringLiteral("languageHint")).toString(), QStringLiteral("hi-IN"));
    QCOMPARE(object.value(QStringLiteral("autoPaste")).toBool(), false);
    QCOMPARE(object.value(QStringLiteral("sounds")).toBool(), true);

    QVERIFY(reopened.setChord(QString()));
    PasteLastSettingsFile cleared(path);
    QVERIFY(cleared.chord().isEmpty());
    object = QJsonDocument::fromJson(readBytes(path)).object();
    QVERIFY(object.value(QStringLiteral("pasteLastChord")).isNull());
    QCOMPARE(object.value(QStringLiteral("languageHint")).toString(), QStringLiteral("hi-IN"));

    const QString corrupt = dir.path() + QStringLiteral("/bad/settings.json");
    QVERIFY(writeBytes(corrupt, "not json"));
    PasteLastSettingsFile corruptStore(corrupt);
    QVERIFY(corruptStore.chord().isEmpty());
    QVERIFY(corruptStore.setChord(QStringLiteral("Alt+F5")));
    QCOMPARE(corruptStore.chord(), QStringLiteral("Alt+F5"));

    // Default path follows KiviPaths::settingsFile().
    QTemporaryDir envDir;
    ScopedEnv configEnv("KIVI_CONFIG_DIR", (envDir.path() + "/config").toUtf8());
    PasteLastSettingsFile defaultStore;
    QVERIFY(defaultStore.chord().isEmpty());
    QVERIFY(defaultStore.setChord(QStringLiteral("Ctrl+Shift+P")));
    QVERIFY(QFile::exists(envDir.path() + "/config/settings.json"));
    QCOMPARE(PasteLastSettingsFile().chord(), QStringLiteral("Ctrl+Shift+P"));
}

void PasteLastTests::controllerBindRestoreClearAndDispose() {
    PasteHarness h;
    PasteLastController controller(h.deps());
    QVERIFY(controller.error().isEmpty());
    QVERIFY(h.hotkey.calls.isEmpty());

    QVERIFY(controller.bind(QStringLiteral("Ctrl+Alt+P")));
    QCOMPARE(h.settings.value, QStringLiteral("Ctrl+Alt+P"));
    QCOMPARE(h.hotkey.current, QStringLiteral("Ctrl+Alt+P"));
    QVERIFY(controller.error().isEmpty());

    h.hotkey.results.insert(QStringLiteral("Ctrl+Alt+Q"), HotkeyBindResult::Conflict);
    QVERIFY(!controller.bind(QStringLiteral("Ctrl+Alt+Q")));
    QCOMPARE(controller.error(), Kivi::PasteLastText::bindFailedMessage());
    QCOMPARE(h.settings.value, QStringLiteral("Ctrl+Alt+P"));
    QCOMPARE(h.hotkey.current, QStringLiteral("Ctrl+Alt+P"));
    QCOMPARE(h.hotkey.calls, QStringList({QStringLiteral("Ctrl+Alt+P"), QStringLiteral("Ctrl+Alt+Q"),
                                          QStringLiteral("Ctrl+Alt+P")}));

    h.hotkey.results.insert(QStringLiteral("Ctrl+Alt+R"), HotkeyBindResult::Unavailable);
    QVERIFY(!controller.bind(QStringLiteral("Ctrl+Alt+R")));
    QCOMPARE(controller.error(), Kivi::PasteLastText::registrationUnavailableMessage());
    QCOMPARE(h.hotkey.current, QStringLiteral("Ctrl+Alt+P"));
    QCOMPARE(h.settings.value, QStringLiteral("Ctrl+Alt+P"));

    h.hotkey.throwing.insert(QStringLiteral("Ctrl+Alt+S"));
    QVERIFY(!controller.bind(QStringLiteral("Ctrl+Alt+S")));
    QCOMPARE(controller.error(), Kivi::PasteLastText::registrationUnavailableMessage());
    QCOMPARE(h.hotkey.current, QStringLiteral("Ctrl+Alt+P"));
    QCOMPARE(h.settings.value, QStringLiteral("Ctrl+Alt+P"));

    // A failed restore leaves the hotkey unbound, keeps the stored chord, and reports the original failure.
    h.hotkey.results.insert(QStringLiteral("Ctrl+Alt+T"), HotkeyBindResult::Conflict);
    h.hotkey.results.insert(QStringLiteral("Ctrl+Alt+P"), HotkeyBindResult::Conflict);
    QVERIFY(!controller.bind(QStringLiteral("Ctrl+Alt+T")));
    QCOMPARE(controller.error(), Kivi::PasteLastText::bindFailedMessage());
    QVERIFY(h.hotkey.current.isEmpty());
    QCOMPARE(h.settings.value, QStringLiteral("Ctrl+Alt+P"));
    h.hotkey.results.remove(QStringLiteral("Ctrl+Alt+P"));
    QVERIFY(controller.bind(QStringLiteral("Ctrl+Alt+P")));

    h.settings.failWrites = true;
    QVERIFY(!controller.bind(QStringLiteral("Ctrl+Alt+W")));
    QCOMPARE(h.settings.value, QStringLiteral("Ctrl+Alt+P"));
    QCOMPARE(h.hotkey.current, QStringLiteral("Ctrl+Alt+P"));
    h.settings.failWrites = false;

    QVERIFY(controller.bind(QString()));
    QCOMPARE(h.settings.value, QString());
    QVERIFY(h.hotkey.current.isEmpty());
    QVERIFY(controller.error().isEmpty());
    QVERIFY(controller.bind(QStringLiteral("Ctrl+Alt+P")));

    // Binding while suspended stays unbound until resume.
    controller.suspend();
    QVERIFY(h.hotkey.current.isEmpty());
    QVERIFY(controller.bind(QStringLiteral("Ctrl+Alt+U")));
    QCOMPARE(h.settings.value, QStringLiteral("Ctrl+Alt+U"));
    QVERIFY(h.hotkey.current.isEmpty());
    QVERIFY(controller.error().isEmpty());
    controller.resume();
    QCOMPARE(h.hotkey.current, QStringLiteral("Ctrl+Alt+U"));

    controller.dispose();
    QVERIFY(controller.disposed());
    QVERIFY(h.hotkey.current.isEmpty());
    const int callsAfterDispose = h.hotkey.calls.size();
    QVERIFY(!controller.bind(QStringLiteral("Ctrl+Alt+V")));
    QCOMPARE(h.hotkey.calls.size(), callsAfterDispose);
    controller.dispose();
    QCOMPARE(h.hotkey.calls.size(), callsAfterDispose);

    // Stored chord binds on construction; failure reports the conflict copy.
    PasteHarness initial;
    initial.settings.value = QStringLiteral("Ctrl+Alt+P");
    PasteLastController initialController(initial.deps());
    QVERIFY(initialController.error().isEmpty());
    QCOMPARE(initial.hotkey.current, QStringLiteral("Ctrl+Alt+P"));
    QCOMPARE(initial.hotkey.calls, QStringList({QStringLiteral("Ctrl+Alt+P")}));

    PasteHarness conflictInit;
    conflictInit.settings.value = QStringLiteral("Ctrl+Alt+P");
    conflictInit.hotkey.results.insert(QStringLiteral("Ctrl+Alt+P"), HotkeyBindResult::Conflict);
    PasteLastController conflictController(conflictInit.deps());
    QCOMPARE(conflictController.error(), Kivi::PasteLastText::bindConflictMessage());
    QVERIFY(conflictInit.hotkey.current.isEmpty());
}

void PasteLastTests::controllerInjectionHoldReleaseTiming() {
    PasteHarness h;
    h.settings.value = QStringLiteral("Ctrl+Alt+P");
    PasteLastController controller(h.deps());
    QCOMPARE(h.hotkey.current, QStringLiteral("Ctrl+Alt+P"));

    QVERIFY(controller.beginInjectionHold());
    QCOMPARE(controller.injectionHoldCount(), 1);
    QVERIFY(h.hotkey.current.isEmpty());
    QVERIFY(h.timer.tasks.isEmpty());

    QVERIFY(controller.bind(QStringLiteral("Ctrl+Alt+U")));
    QCOMPARE(h.settings.value, QStringLiteral("Ctrl+Alt+U"));
    QVERIFY(h.hotkey.current.isEmpty());
    QCOMPARE(h.hotkey.calls.last(), QString());

    controller.endInjectionHold();
    QCOMPARE(h.timer.tasks.size(), 1);
    QCOMPARE(h.timer.tasks.first().delayMs, 150);
    QVERIFY(controller.injectionHoldCount() == 1);
    QVERIFY(h.hotkey.current.isEmpty());
    h.timer.fireNext();
    QCOMPARE(controller.injectionHoldCount(), 0);
    QCOMPARE(h.hotkey.current, QStringLiteral("Ctrl+Alt+U"));
    QVERIFY(controller.error().isEmpty());

    // Nesting defers the rebind until the last release.
    QVERIFY(controller.beginInjectionHold());
    QVERIFY(controller.beginInjectionHold());
    QCOMPARE(controller.injectionHoldCount(), 2);
    QVERIFY(h.hotkey.current.isEmpty());
    controller.endInjectionHold();
    controller.endInjectionHold();
    QCOMPARE(h.timer.tasks.size(), 2);
    h.timer.fireNext();
    QCOMPARE(controller.injectionHoldCount(), 1);
    QVERIFY(h.hotkey.current.isEmpty());
    h.timer.fireNext();
    QCOMPARE(controller.injectionHoldCount(), 0);
    QCOMPARE(h.hotkey.current, QStringLiteral("Ctrl+Alt+U"));

    // Release rebind failure sets the conflict copy.
    h.hotkey.results.insert(QStringLiteral("Ctrl+Alt+U"), HotkeyBindResult::Conflict);
    QVERIFY(controller.beginInjectionHold());
    controller.endInjectionHold();
    h.timer.fireNext();
    QCOMPARE(controller.error(), Kivi::PasteLastText::bindConflictMessage());
    QVERIFY(h.hotkey.current.isEmpty());
    h.hotkey.results.remove(QStringLiteral("Ctrl+Alt+U"));
    QVERIFY(controller.bind(QStringLiteral("Ctrl+Alt+U")));

    // A hold while suspended counts but does not touch the hotkey or rebind on release.
    controller.suspend();
    const int callsBeforeHold = h.hotkey.calls.size();
    QVERIFY(controller.beginInjectionHold());
    QCOMPARE(controller.injectionHoldCount(), 1);
    QCOMPARE(h.hotkey.calls.size(), callsBeforeHold);
    controller.endInjectionHold();
    QVERIFY(h.timer.tasks.size() == 1);
    h.timer.fireNext();
    QCOMPARE(controller.injectionHoldCount(), 0);
    QVERIFY(h.hotkey.current.isEmpty());
    controller.resume();
    QCOMPARE(h.hotkey.current, QStringLiteral("Ctrl+Alt+U"));

    // Unbound controller: no hold, no schedule.
    PasteHarness unbound;
    PasteLastController unboundController(unbound.deps());
    QVERIFY(!unboundController.beginInjectionHold());
    QCOMPARE(unboundController.injectionHoldCount(), 0);
    QVERIFY(unbound.hotkey.calls.isEmpty());
    unboundController.endInjectionHold();
    QVERIFY(unbound.timer.tasks.isEmpty());

    // Dispose during a pending release: timer still runs safely and does not rebind.
    QVERIFY(controller.beginInjectionHold());
    controller.endInjectionHold();
    QVERIFY(h.timer.tasks.size() == 1);
    controller.dispose();
    QVERIFY(h.hotkey.current.isEmpty());
    h.timer.fireNext();
    QCOMPARE(controller.injectionHoldCount(), 0);
    QVERIFY(h.hotkey.current.isEmpty());
    QVERIFY(controller.disposed());
}

void PasteLastTests::controllerDefaultTimerReleasesLater() {
    PasteHarness h;
    h.settings.value = QStringLiteral("Ctrl+Alt+P");
    PasteLastDeps deps = h.deps();
    deps.timer = nullptr;
    PasteLastController controller(deps);
    QCOMPARE(h.hotkey.current, QStringLiteral("Ctrl+Alt+P"));
    QVERIFY(controller.beginInjectionHold());
    QVERIFY(h.hotkey.current.isEmpty());
    controller.endInjectionHold();
    QVERIFY(h.hotkey.current.isEmpty());
    QTRY_COMPARE_WITH_TIMEOUT(h.hotkey.current, QStringLiteral("Ctrl+Alt+P"), 1000);
    QCOMPARE(controller.injectionHoldCount(), 0);
}

void PasteLastTests::controllerSuspendResume() {
    PasteHarness h;
    h.settings.value = QStringLiteral("Ctrl+Alt+P");
    PasteLastController controller(h.deps());
    QCOMPARE(h.hotkey.current, QStringLiteral("Ctrl+Alt+P"));

    controller.suspend();
    QCOMPARE(controller.suspensionCount(), 1);
    QVERIFY(h.hotkey.current.isEmpty());
    controller.suspend();
    QCOMPARE(controller.suspensionCount(), 2);
    controller.resume();
    QCOMPARE(controller.suspensionCount(), 1);
    QVERIFY(h.hotkey.current.isEmpty());
    controller.resume();
    QCOMPARE(controller.suspensionCount(), 0);
    QCOMPARE(h.hotkey.current, QStringLiteral("Ctrl+Alt+P"));
    const int callsAfterResume = h.hotkey.calls.size();
    controller.resume();
    QCOMPARE(h.hotkey.calls.size(), callsAfterResume);

    h.hotkey.results.insert(QStringLiteral("Ctrl+Alt+P"), HotkeyBindResult::Conflict);
    controller.suspend();
    controller.resume();
    QCOMPARE(controller.error(), Kivi::PasteLastText::bindConflictMessage());
    QVERIFY(h.hotkey.current.isEmpty());
    h.hotkey.results.remove(QStringLiteral("Ctrl+Alt+P"));
    QVERIFY(controller.bind(QStringLiteral("Ctrl+Alt+P")));

    QVERIFY(controller.beginInjectionHold());
    controller.suspend();
    controller.resume();
    QVERIFY(h.hotkey.current.isEmpty());
    controller.endInjectionHold();
    h.timer.fireNext();
    QCOMPARE(h.hotkey.current, QStringLiteral("Ctrl+Alt+P"));

    controller.suspend();
    controller.dispose();
    QVERIFY(h.hotkey.current.isEmpty());
    controller.resume();
    QCOMPARE(controller.suspensionCount(), 0);
    QVERIFY(h.hotkey.current.isEmpty());
}

void PasteLastTests::controllerEligibilityMatrix() {
    PasteHarness h;
    PasteLastController controller(h.deps());

    auto expectNotPermitted = [&](PasteLastEligibility eligibility) {
        h.eligibility = eligibility;
        h.snapshotCalls = 0;
        h.frontmostCalls = 0;
        h.insertCalls = 0;
        controller.paste();
        QVERIFY(controller.lastResult() == PasteLastResult::NotPermitted);
        QCOMPARE(h.snapshotCalls, 0);
        QCOMPARE(h.frontmostCalls, 0);
        QCOMPARE(h.insertCalls, 0);
        QVERIFY(controller.error().isEmpty());
    };

    expectNotPermitted(PasteLastEligibility{false, false, false, PasteLastTakePhase::Idle});
    expectNotPermitted(PasteLastEligibility{true, true, false, PasteLastTakePhase::Idle});
    expectNotPermitted(PasteLastEligibility{true, false, true, PasteLastTakePhase::Idle});
    for (PasteLastTakePhase phase :
         {PasteLastTakePhase::Busy}) {
        expectNotPermitted(PasteLastEligibility{true, false, false, phase});
    }
    auto checkPermitted = [&](PasteLastTakePhase phase) {
        h.eligibility = PasteLastEligibility{true, false, false, phase};
        h.snapshotCalls = 0;
        h.insertCalls = 0;
        controller.paste();
        QVERIFY(controller.lastResult() == PasteLastResult::Delivered);
        QCOMPARE(h.snapshotCalls, 1);
        QCOMPARE(h.insertCalls, 1);
        QVERIFY(controller.error().isEmpty());
        h.insertCalls = 0;
    };
    checkPermitted(PasteLastTakePhase::Rest);
    checkPermitted(PasteLastTakePhase::Idle);
    checkPermitted(PasteLastTakePhase::Done);
    checkPermitted(PasteLastTakePhase::EditDone);

    for (PasteLastTakePhase phase : {PasteLastTakePhase::Rest, PasteLastTakePhase::Idle,
                                      PasteLastTakePhase::Done, PasteLastTakePhase::EditDone}) {
        PasteLastEligibility allowed;
        allowed.signedIn = true;
        allowed.takePhase = phase;
        QVERIFY(allowed.permitted());
    }
    PasteLastEligibility busy;
    busy.signedIn = true;
    busy.takePhase = PasteLastTakePhase::Busy;
    QVERIFY(!busy.permitted());
    PasteLastEligibility signedOut;
    signedOut.takePhase = PasteLastTakePhase::Idle;
    QVERIFY(!signedOut.permitted());
    PasteLastEligibility replay;
    replay.signedIn = true;
    replay.takePhase = PasteLastTakePhase::Idle;
    replay.replayOpen = true;
    QVERIFY(!replay.permitted());
    PasteLastEligibility borrowed;
    borrowed.signedIn = true;
    borrowed.takePhase = PasteLastTakePhase::Idle;
    borrowed.borrowedInput = true;
    QVERIFY(!borrowed.permitted());
}

void PasteLastTests::controllerSnapshotAndForegroundRules() {
    PasteHarness h;
    PasteLastController controller(h.deps());

    h.snapshot = std::nullopt;
    controller.paste();
    QVERIFY(controller.lastResult() == PasteLastResult::StoreEmpty);
    QCOMPARE(h.snapshotCalls, 1);
    QCOMPARE(h.frontmostCalls, 0);
    QCOMPARE(h.insertCalls, 0);
    QVERIFY(controller.error().isEmpty());

    h.snapshot = KiviRingSnapshot{QString(), KiviRingToken{scopeA(), 1, 1}};
    controller.paste();
    QVERIFY(controller.lastResult() == PasteLastResult::StoreEmpty);
    QCOMPARE(h.insertCalls, 0);
    QVERIFY(controller.error().isEmpty());

    h.snapshot = snapshotFor(QStringLiteral("hello"));
    h.target = std::nullopt;
    controller.paste();
    QVERIFY(controller.lastResult() == PasteLastResult::Failed);
    QCOMPARE(h.frontmostCalls, 1);
    QCOMPARE(h.insertCalls, 0);
    QVERIFY(controller.error().isEmpty());

    PasteLastTarget own = validTarget();
    own.ownProcess = true;
    h.target = own;
    controller.paste();
    QVERIFY(controller.lastResult() == PasteLastResult::NotPermitted);
    QCOMPARE(h.insertCalls, 0);
    QVERIFY(controller.error().isEmpty());

    PasteLastTarget noWindow = validTarget();
    noWindow.windowId.clear();
    h.target = noWindow;
    controller.paste();
    QVERIFY(controller.lastResult() == PasteLastResult::Failed);
    QCOMPARE(h.insertCalls, 0);
    QVERIFY(controller.error().isEmpty());

    h.target = validTarget();
    h.current = false;
    controller.paste();
    QVERIFY(controller.lastResult() == PasteLastResult::Failed);
    QCOMPARE(h.insertCalls, 0);
    QVERIFY(controller.error().isEmpty());

    // Eligibility is rechecked after the snapshot and target are read.
    h.current = true;
    h.isCurrentCalls = 0;
    h.eligibilityCalls = 0;
    h.eligibility = PasteLastEligibility{true, false, false, PasteLastTakePhase::Idle};
    controller.paste();
    QVERIFY(controller.lastResult() == PasteLastResult::Delivered);
    QVERIFY(h.eligibilityCalls >= 2);
    QCOMPARE(h.isCurrentCalls, 1);

    h.eligibility = PasteLastEligibility{true, false, false, PasteLastTakePhase::Idle};
    PasteHarness flips;
    PasteLastController flipController(flips.deps());
    flips.current = false;
    flipController.paste();
    QVERIFY(flipController.lastResult() == PasteLastResult::Failed);
    QCOMPARE(flips.insertCalls, 0);
    QVERIFY(flipController.error().isEmpty());

    // Exceptions in eligibility, snapshot, frontmost or beforePaste all fail with the paste error.
    h.insertCalls = 0;
    h.throwSnapshot = true;
    controller.paste();
    QVERIFY(controller.lastResult() == PasteLastResult::Failed);
    QCOMPARE(controller.error(), Kivi::PasteLastText::pasteFailedMessage());
    QVERIFY(!controller.busy());
    QCOMPARE(h.insertCalls, 0);
    h.throwSnapshot = false;

    h.throwEligibility = true;
    controller.paste();
    QVERIFY(controller.lastResult() == PasteLastResult::Failed);
    QCOMPARE(controller.error(), Kivi::PasteLastText::pasteFailedMessage());
    h.throwEligibility = false;

    h.throwFrontmost = true;
    controller.paste();
    QVERIFY(controller.lastResult() == PasteLastResult::Failed);
    QCOMPARE(controller.error(), Kivi::PasteLastText::pasteFailedMessage());
    h.throwFrontmost = false;

    h.beforeCalls = 0;
    h.insertCalls = 0;
    h.beforeFn = [](const PasteLastTarget &) { throw std::runtime_error("hook failed"); };
    controller.paste();
    QVERIFY(controller.lastResult() == PasteLastResult::Delivered);
    QVERIFY(controller.error().isEmpty());
    QCOMPARE(h.beforeCalls, 1);
    QCOMPARE(h.insertCalls, 1);
    h.insertCalls = 0;
}

void PasteLastTests::controllerPasteOutcomesAndMessages() {
    auto runOutcome = [](PasteOutcome outcome) {
        PasteHarness h;
        PasteLastController controller(h.deps());
        QSignalSpy banner(&controller, &PasteLastController::manualCopyBannerRequested);
        QSignalSpy errorSpy(&controller, &PasteLastController::errorChanged);
        h.insertFn = [outcome](const QString &, const PasteLastTarget &,
                               std::function<void(PasteOutcome)> done) { done(outcome); };
        controller.paste();
        QVERIFY(!controller.busy());
        QCOMPARE(h.insertCalls, 1);
        QCOMPARE(h.insertedText, QStringLiteral("last words"));
        QCOMPARE(h.insertedTarget.windowId, QStringLiteral("0xabc"));
        QCOMPARE(h.beforeCalls, 1);
        switch (outcome) {
        case PasteOutcome::Delivered:
            QVERIFY(controller.lastResult() == PasteLastResult::Delivered);
            QVERIFY(controller.error().isEmpty());
            QCOMPARE(banner.count(), 0);
            break;
        case PasteOutcome::DeliveryUncertain: {
            QVERIFY(controller.lastResult() == PasteLastResult::ManualCopy);
            QCOMPARE(controller.error(), Kivi::PasteLastText::manualCopyBannerMessage());
            QCOMPARE(banner.count(), 1);
            QCOMPARE(banner.first().first().toString(), Kivi::PasteLastText::manualCopyBannerMessage());
            QVERIFY(errorSpy.count() >= 1);
            break;
        }
        case PasteOutcome::SwitchedOff:
            QVERIFY(controller.lastResult() == PasteLastResult::SwitchedOff);
            QCOMPARE(controller.error(), Kivi::PasteLastText::pasteSwitchedOffMessage());
            QCOMPARE(banner.count(), 0);
            break;
        case PasteOutcome::SecureFieldBlocked:
        case PasteOutcome::Failed:
            QVERIFY(controller.lastResult() == PasteLastResult::Failed);
            QCOMPARE(controller.error(), Kivi::PasteLastText::pasteFailedMessage());
            QCOMPARE(banner.count(), 0);
            break;
        }
    };
    runOutcome(PasteOutcome::Delivered);
    runOutcome(PasteOutcome::DeliveryUncertain);
    runOutcome(PasteOutcome::SwitchedOff);
    runOutcome(PasteOutcome::Failed);
    runOutcome(PasteOutcome::SecureFieldBlocked);

    // A delivered paste clears a previous error.
    PasteHarness h;
    PasteLastController controller(h.deps());
    h.insertFn = [](const QString &, const PasteLastTarget &, std::function<void(PasteOutcome)> done) {
        done(PasteOutcome::Failed);
    };
    controller.paste();
    QCOMPARE(controller.error(), Kivi::PasteLastText::pasteFailedMessage());
    h.insertFn = [](const QString &, const PasteLastTarget &, std::function<void(PasteOutcome)> done) {
        done(PasteOutcome::Delivered);
    };
    controller.paste();
    QVERIFY(controller.lastResult() == PasteLastResult::Delivered);
    QVERIFY(controller.error().isEmpty());

    // Exception in insert behaves like a failed paste and can recover.
    h.insertFn = [](const QString &, const PasteLastTarget &, std::function<void(PasteOutcome)>) {
        throw std::runtime_error("insert failed");
    };
    controller.paste();
    QVERIFY(controller.lastResult() == PasteLastResult::Failed);
    QCOMPARE(controller.error(), Kivi::PasteLastText::pasteFailedMessage());
    QVERIFY(!controller.busy());
    h.insertFn = [](const QString &, const PasteLastTarget &, std::function<void(PasteOutcome)> done) {
        done(PasteOutcome::Delivered);
    };
    controller.paste();
    QVERIFY(controller.lastResult() == PasteLastResult::Delivered);
    QVERIFY(controller.error().isEmpty());

    // Asynchronous completion keeps busy set and ignores a second trigger or duplicate completion.
    PasteHarness async;
    PasteLastController asyncController(async.deps());
    std::function<void(PasteOutcome)> pending;
    async.insertFn = [&pending](const QString &, const PasteLastTarget &,
                                std::function<void(PasteOutcome)> done) { pending = done; };
    asyncController.paste();
    QVERIFY(asyncController.busy());
    QCOMPARE(async.insertCalls, 1);
    asyncController.paste();
    QCOMPARE(async.insertCalls, 1);
    QVERIFY(asyncController.busy());
    QVERIFY(pending);
    pending(PasteOutcome::Delivered);
    QVERIFY(!asyncController.busy());
    QVERIFY(asyncController.lastResult() == PasteLastResult::Delivered);
    pending(PasteOutcome::Failed);
    QVERIFY(asyncController.lastResult() == PasteLastResult::Delivered);
    QVERIFY(asyncController.error().isEmpty());
}

void PasteLastTests::controllerNoDuplicateRingEntry() {
    RingProfile profile;
    KiviTextRing ring(profile.ringPath());
    ring.setCrypto(testCrypto());
    ring.setScope(scopeA());
    const KiviRingToken token = ring.captureToken();
    QVERIFY(ring.recordText(QStringLiteral("fresh text"), token));
    QCOMPARE(ring.count(), 1);

    PasteHarness h;
    PasteLastDeps deps = h.deps();
    deps.snapshot = [&ring]() { return ring.captureMostRecent(); };
    deps.isCurrent = [&ring](const KiviRingToken &value) { return ring.isCurrent(value); };
    PasteLastController controller(deps);
    QVERIFY(controller.error().isEmpty());
    controller.paste();
    QVERIFY(controller.lastResult() == PasteLastResult::Delivered);
    QCOMPARE(h.insertedText, QStringLiteral("fresh text"));
    QCOMPARE(ring.count(), 1);
    QCOMPARE(ring.entryTexts(), QStringList({QStringLiteral("fresh text")}));
    QCOMPARE(ring.mostRecent(), QStringLiteral("fresh text"));

    controller.paste();
    QVERIFY(controller.lastResult() == PasteLastResult::Delivered);
    QCOMPARE(ring.count(), 1);
    QCOMPARE(ring.entryTexts(), QStringList({QStringLiteral("fresh text")}));

    // If the owner changes between snapshot and paste, the current check rejects it.
    PasteHarness changing;
    PasteLastDeps changingDeps = changing.deps();
    changingDeps.snapshot = [&ring]() { return ring.captureMostRecent(); };
    changingDeps.isCurrent = [&ring](const KiviRingToken &value) { return ring.isCurrent(value); };
    changingDeps.frontmost = [&ring]() {
        ring.advanceEpoch();
        return std::optional<PasteLastTarget>(validTarget());
    };
    PasteLastController changingController(changingDeps);
    changingController.paste();
    QVERIFY(changingController.lastResult() == PasteLastResult::Failed);
    QCOMPARE(changing.insertCalls, 0);
    QVERIFY(changingController.error().isEmpty());
}

void PasteLastTests::settingsModelValidationBindAndReset() {
    PasteHarness h;
    PasteLastController controller(h.deps());
    PasteLastSettingsModel::Deps md;
    md.settings = &h.settings;
    md.controller = &controller;
    md.reserved = PasteLastReservedChords{QStringLiteral("Ctrl+Alt+Space"),
                                          QStringLiteral("Super+Alt+E"),
                                          QStringLiteral("Ctrl+Alt+H")};
    PasteLastSettingsModel model(md);
    QVERIFY(model.chord().isEmpty());
    QVERIFY(model.error().isEmpty());
    QVERIFY(!model.clearVisible());
    QVERIFY(!model.showsInShortcutsSheet());
    QVERIFY(model.formattedChord().isEmpty());
    QVERIFY(!model.sheetRow().visible);
    QVERIFY(model.sheetRow().title.isEmpty());
    QVERIFY(model.sheetRow().chord.isEmpty());
    QCOMPARE(model.reservedChords().talk, QStringLiteral("Ctrl+Alt+Space"));

    QSignalSpy chordSpy(&model, &PasteLastSettingsModel::chordChanged);
    QSignalSpy errorSpy(&model, &PasteLastSettingsModel::errorChanged);
    for (const QString &invalid :
         {QString(), QStringLiteral("P"), QStringLiteral("Ctrl+Alt"), QStringLiteral("Ctrl+A+B"),
          QStringLiteral("Ctrl+Alt+Space"), QStringLiteral("Ctrl+Alt+Shift+Space"),
          QStringLiteral("Super+Alt+E"), QStringLiteral("Ctrl+Alt+H")}) {
        QVERIFY(!model.submitChord(invalid));
        QCOMPARE(model.error(), Kivi::PasteLastText::invalidChordMessage());
        QVERIFY(model.chord().isEmpty());
        QVERIFY(h.settings.value.isEmpty());
        QVERIFY(h.hotkey.calls.isEmpty());
    }
    QVERIFY(errorSpy.count() >= 1);

    QVERIFY(model.submitChord(QStringLiteral("super+alt+p")));
    QCOMPARE(model.error(), QString());
    QCOMPARE(model.chord(), QStringLiteral("Super+Alt+P"));
    QCOMPARE(model.formattedChord(), QStringLiteral("Super+Alt+P"));
    QCOMPARE(h.settings.value, QStringLiteral("Super+Alt+P"));
    QCOMPARE(h.hotkey.current, QStringLiteral("Super+Alt+P"));
    QVERIFY(model.clearVisible());
    QVERIFY(model.showsInShortcutsSheet());
    const Kivi::PasteLastSheetRow row = model.sheetRow();
    QVERIFY(row.visible);
    QCOMPARE(row.title, QStringLiteral("Paste your last take"));
    QCOMPARE(row.chord, QStringLiteral("Super+Alt+P"));
    QCOMPARE(chordSpy.count(), 1);

    // Reserved overlaps fail validation and keep the existing chord bound and stored.
    for (const QString &overlap : {QStringLiteral("super+alt+e"), QStringLiteral("ctrl+alt+space"),
                                   QStringLiteral("ctrl+alt+h")}) {
        QVERIFY(!model.submitChord(overlap));
        QCOMPARE(model.error(), Kivi::PasteLastText::invalidChordMessage());
        QCOMPARE(model.chord(), QStringLiteral("Super+Alt+P"));
        QCOMPARE(h.settings.value, QStringLiteral("Super+Alt+P"));
        QCOMPARE(h.hotkey.current, QStringLiteral("Super+Alt+P"));
    }

    // Registration conflict reports the bind-failure copy and restores the old binding.
    h.hotkey.results.insert(QStringLiteral("Ctrl+Alt+Z"), HotkeyBindResult::Conflict);
    QVERIFY(!model.submitChord(QStringLiteral("Ctrl+Alt+Z")));
    QCOMPARE(model.error(), Kivi::PasteLastText::bindFailedMessage());
    QCOMPARE(model.chord(), QStringLiteral("Super+Alt+P"));
    QCOMPARE(h.settings.value, QStringLiteral("Super+Alt+P"));
    QCOMPARE(h.hotkey.current, QStringLiteral("Super+Alt+P"));
    QCOMPARE(chordSpy.count(), 1);

    // Unavailable backend reports its own copy.
    h.hotkey.results.insert(QStringLiteral("Ctrl+Alt+Y"), HotkeyBindResult::Unavailable);
    QVERIFY(!model.submitChord(QStringLiteral("Ctrl+Alt+Y")));
    QCOMPARE(model.error(), Kivi::PasteLastText::registrationUnavailableMessage());
    QCOMPARE(model.chord(), QStringLiteral("Super+Alt+P"));
    QCOMPARE(h.hotkey.current, QStringLiteral("Super+Alt+P"));

    // Dynamic reserved chords apply to the next submission.
    model.setReservedChords(PasteLastReservedChords{QStringLiteral("Ctrl+Alt+P"), QString(), QString()});
    QVERIFY(!model.submitChord(QStringLiteral("Ctrl+Alt+P")));
    QCOMPARE(model.error(), Kivi::PasteLastText::invalidChordMessage());
    QCOMPARE(model.chord(), QStringLiteral("Super+Alt+P"));
    model.setReservedChords(PasteLastReservedChords{});

    // Clear unbinds, stores null, hides the clear button and the sheet row.
    model.submitChord(QStringLiteral("Ctrl+Alt+P"));
    QVERIFY(model.error().isEmpty());
    const int chordChangesBeforeClear = chordSpy.count();
    model.clear();
    QCOMPARE(model.chord(), QString());
    QCOMPARE(model.error(), QString());
    QCOMPARE(h.settings.value, QString());
    QVERIFY(h.hotkey.current.isEmpty());
    QVERIFY(!model.clearVisible());
    QVERIFY(!model.showsInShortcutsSheet());
    QVERIFY(!model.sheetRow().visible);
    QCOMPARE(chordSpy.count(), chordChangesBeforeClear + 1);

    // Reset shortcuts clears paste-last the same way.
    QVERIFY(model.submitChord(QStringLiteral("Ctrl+Shift+P")));
    QVERIFY(model.clearVisible());
    model.reset();
    QVERIFY(model.chord().isEmpty());
    QVERIFY(model.error().isEmpty());
    QVERIFY(h.settings.value.isEmpty());
    QVERIFY(h.hotkey.current.isEmpty());
    QVERIFY(!model.clearVisible());
    QVERIFY(!model.showsInShortcutsSheet());

    // A missing controller behaves as unavailable and does not store the chord.
    FakeSettings standaloneSettings;
    PasteLastSettingsModel::Deps missing;
    missing.settings = &standaloneSettings;
    missing.reserved = md.reserved;
    PasteLastSettingsModel missingModel(missing);
    QVERIFY(!missingModel.submitChord(QStringLiteral("Ctrl+Alt+P")));
    QCOMPARE(missingModel.error(), Kivi::PasteLastText::registrationUnavailableMessage());
    QVERIFY(standaloneSettings.value.isEmpty());
    QVERIFY(missingModel.chord().isEmpty());

    // An invalid stored chord shows in the field but not in the sheet; a controller initial
    // bind failure surfaces through the model error.
    PasteHarness initialConflict;
    initialConflict.settings.value = QStringLiteral("Ctrl+Alt+P");
    initialConflict.hotkey.results.insert(QStringLiteral("Ctrl+Alt+P"), HotkeyBindResult::Conflict);
    PasteLastController conflictController(initialConflict.deps());
    PasteLastSettingsModel::Deps conflictModelDeps;
    conflictModelDeps.settings = &initialConflict.settings;
    conflictModelDeps.controller = &conflictController;
    PasteLastSettingsModel conflictModel(conflictModelDeps);
    QCOMPARE(conflictModel.error(), Kivi::PasteLastText::bindConflictMessage());
    QCOMPARE(conflictModel.chord(), QStringLiteral("Ctrl+Alt+P"));
    QVERIFY(conflictModel.clearVisible());
    QVERIFY(conflictModel.showsInShortcutsSheet());
    initialConflict.hotkey.results.remove(QStringLiteral("Ctrl+Alt+P"));
    QVERIFY(conflictModel.submitChord(QStringLiteral("Ctrl+Alt+P")));
    QVERIFY(conflictModel.error().isEmpty());
    QCOMPARE(initialConflict.hotkey.current, QStringLiteral("Ctrl+Alt+P"));

    FakeSettings invalidStored;
    invalidStored.value = QStringLiteral("not a chord");
    PasteLastSettingsModel::Deps invalidDeps;
    invalidDeps.settings = &invalidStored;
    PasteLastSettingsModel invalidModel(invalidDeps);
    QVERIFY(invalidModel.clearVisible());
    QVERIFY(!invalidModel.showsInShortcutsSheet());
    QVERIFY(!invalidModel.sheetRow().visible);
    QVERIFY(invalidModel.formattedChord().isEmpty());
}

void PasteLastTests::controllerSettingsPersistenceViaFileStore() {
    QTemporaryDir dir;
    const QString settingsPath = dir.path() + QStringLiteral("/config/settings.json");
    QVERIFY(writeBytes(settingsPath, R"({"languageHint":"hi-IN","autoPaste":false})"));
    PasteLastSettingsFile store(settingsPath);

    PasteHarness h;
    PasteLastDeps deps = h.deps();
    deps.settings = &store;
    PasteLastController controller(deps);
    QVERIFY(controller.error().isEmpty());
    QVERIFY(h.hotkey.calls.isEmpty());
    QVERIFY(controller.bind(QStringLiteral("Ctrl+Alt+P")));
    QCOMPARE(store.chord(), QStringLiteral("Ctrl+Alt+P"));
    QCOMPARE(h.hotkey.current, QStringLiteral("Ctrl+Alt+P"));
    QJsonObject object = QJsonDocument::fromJson(readBytes(settingsPath)).object();
    QCOMPARE(object.value(QStringLiteral("pasteLastChord")).toString(), QStringLiteral("Ctrl+Alt+P"));
    QCOMPARE(object.value(QStringLiteral("languageHint")).toString(), QStringLiteral("hi-IN"));

    // A fresh controller reads the stored chord and binds it on construction.
    PasteLastSettingsFile storeAgain(settingsPath);
    PasteHarness h2;
    PasteLastDeps deps2 = h2.deps();
    deps2.settings = &storeAgain;
    PasteLastController controllerAgain(deps2);
    QVERIFY(controllerAgain.error().isEmpty());
    QCOMPARE(h2.hotkey.current, QStringLiteral("Ctrl+Alt+P"));
    QCOMPARE(h2.hotkey.calls, QStringList({QStringLiteral("Ctrl+Alt+P")}));

    QVERIFY(controllerAgain.bind(QStringLiteral("Ctrl+Alt+Q")));
    QCOMPARE(storeAgain.chord(), QStringLiteral("Ctrl+Alt+Q"));
    QCOMPARE(h2.hotkey.current, QStringLiteral("Ctrl+Alt+Q"));

    QVERIFY(controllerAgain.bind(QString()));
    QVERIFY(storeAgain.chord().isEmpty());
    QVERIFY(h2.hotkey.current.isEmpty());
    object = QJsonDocument::fromJson(readBytes(settingsPath)).object();
    QVERIFY(object.value(QStringLiteral("pasteLastChord")).isNull());
    QCOMPARE(object.value(QStringLiteral("autoPaste")).toBool(), false);

    PasteLastSettingsFile clearedStore(settingsPath);
    PasteHarness h3;
    PasteLastDeps deps3 = h3.deps();
    deps3.settings = &clearedStore;
    PasteLastController clearedController(deps3);
    QVERIFY(clearedController.error().isEmpty());
    QVERIFY(h3.hotkey.calls.isEmpty());

    // Model + file store end to end.
    PasteLastSettingsModel::Deps modelDeps;
    modelDeps.settings = &storeAgain;
    modelDeps.controller = &controllerAgain;
    modelDeps.reserved = PasteLastReservedChords{QStringLiteral("Ctrl+Alt+Space"), QString(), QString()};
    PasteLastSettingsModel model(modelDeps);
    QVERIFY(model.submitChord(QStringLiteral("alt+shift+f5")));
    QCOMPARE(model.chord(), QStringLiteral("Alt+Shift+F5"));
    QCOMPARE(storeAgain.chord(), QStringLiteral("Alt+Shift+F5"));
    QCOMPARE(h2.hotkey.current, QStringLiteral("Alt+Shift+F5"));
    object = QJsonDocument::fromJson(readBytes(settingsPath)).object();
    QCOMPARE(object.value(QStringLiteral("pasteLastChord")).toString(), QStringLiteral("Alt+Shift+F5"));
    model.clear();
    QVERIFY(storeAgain.chord().isEmpty());
    QVERIFY(h2.hotkey.current.isEmpty());
    object = QJsonDocument::fromJson(readBytes(settingsPath)).object();
    QVERIFY(object.value(QStringLiteral("pasteLastChord")).isNull());
}

QTEST_GUILESS_MAIN(PasteLastTests)
#include "paste_last_tests.moc"
