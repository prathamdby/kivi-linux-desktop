#pragma once

#include <QByteArray>
#include <QDateTime>
#include <QJsonObject>
#include <QList>
#include <QObject>
#include <QString>
#include <QStringList>

#include <functional>
#include <optional>

namespace Kivi {

// Account identity for the kivi text ring. Uses the same scope fields stored
// on history rows (ownerId, orgId, workspaceId). An empty userId means signed
// out and disables recording and snapshots.
struct KiviRingScope {
    QString userId;
    QString orgId;
    QString workspaceId;

    bool isEmpty() const { return userId.isEmpty(); }
    bool operator==(const KiviRingScope &other) const {
        return userId == other.userId && orgId == other.orgId && workspaceId == other.workspaceId;
    }
    bool operator!=(const KiviRingScope &other) const { return !(*this == other); }
};

// Captured ring state used for recording and paste-last snapshots. A token is
// accepted only while the same scope, epoch and generation are still current,
// so work started under an earlier account or after a clear is rejected.
struct KiviRingToken {
    KiviRingScope scope;
    quint64 epoch = 0;
    quint64 generation = 0;

    bool isValid() const { return epoch != 0 && !scope.userId.isEmpty(); }
    bool operator==(const KiviRingToken &other) const {
        return scope == other.scope && epoch == other.epoch && generation == other.generation;
    }
    bool operator!=(const KiviRingToken &other) const { return !(*this == other); }
};

struct KiviRingSnapshot {
    QString text;
    KiviRingToken token;
};

// One finished take row considered by recordLatestDictation(). Field names
// follow history rows (ownerId/orgId/workspaceId, mode, text, status); the
// captureMode values are dictate, edit and dictateEdit.
struct KiviRingDictationRow {
    QString ownerId;
    QString orgId;
    QString workspaceId;
    QString captureMode;
    QString text;
    QString status;
};

// Replacement encryption for tests. Unset functions use SecureStore with the
// same dataKey("clipboard") as ClipboardHistory, so both files share a key.
struct KiviRingCrypto {
    std::function<QByteArray(const QByteArray &)> encrypt;
    std::function<bool(const QByteArray &, QByteArray *)> decrypt;
    std::function<bool(const QByteArray &)> isEncrypted;
};

// The Windows kivi text ring and lastKivi model, persisted to the encrypted
// sidecar "clipboard-history.json.kivi" beside clipboard-history.json.
//
// The ring stores only texts produced by Kivi (finished dictations and edits),
// never system clipboard clips. It is independent of ClipboardHistory's
// enabled switch: callers load it on every account boundary and write it on
// every accepted kivi record even while clipboard history is off. Clearing
// visible clipboard history does not touch this sidecar; only clear() (sign-out
// and account-wide forget) or a content-deletion purge removes it.
//
// Limits mirror Windows: exact-text dedupe removes every equal entry before
// inserting newest at position 0, at most 50 entries and 2,000,000 UTF-8 bytes
// total (the tail is trimmed), and lastKivi plus each entry keep up to 100,000
// characters. The visible clipboard ring still truncates kivi text to 20,000
// characters; that remains ClipboardHistory's job.
//
// Texts are normalized with Unicode FormC and trailing whitespace removed, the
// same normalization ClipboardHistory applies to visible clips.
class KiviTextRing : public QObject {
    Q_OBJECT

public:
    static constexpr int Capacity = 50;
    static constexpr qint64 MaxTotalBytes = 2000000;
    static constexpr int MaxTextLength = 100000;
    static constexpr int VisibleTextLength = 20000;
    static constexpr int FormatVersion = 1;

    explicit KiviTextRing(const QString &storagePath, QObject *parent = nullptr);

    // Sidecar path for a visible clipboard-history.json path.
    static QString sidecarPathFor(const QString &clipboardHistoryPath);

    // Test hooks. An empty crypto struct keeps SecureStore; an empty clock
    // uses the current UTC time.
    void setCrypto(const KiviRingCrypto &crypto);
    void setClock(std::function<QDateTime()> now);

    // Account boundary. A different scope clears ring and lastKivi, bumps
    // epoch and generation, then loads the sidecar (even when clipboard
    // history is off) if its saved owner and scope fields match. Repeating the
    // same scope while loaded is a no-op. An empty scope clears memory without
    // deleting the file; clear() deletes it for sign-out.
    void setScope(const KiviRingScope &scope);
    KiviRingScope scope() const;

    // Windows parity: incognito rejects new records, but the last pre-incognito
    // kivi text stays available through mostRecent()/captureMostRecent() so
    // paste-last still works.
    void setIncognito(bool incognito);
    bool incognito() const;

    // Current token, or an invalid token while signed out or after clear().
    KiviRingToken captureToken() const;
    bool isCurrent(const KiviRingToken &token) const;

    // Advances the epoch when the account changes without a scope change.
    // Tokens captured earlier stop recording; snapshots taken afterwards carry
    // the new epoch.
    void advanceEpoch();
    quint64 epoch() const;
    quint64 generation() const;

    // Normalizes and records a kivi text. Rejects incognito, empty or
    // whitespace-only text, and a stale or wrong-owner token. Text longer than
    // 100,000 characters is truncated there. The sidecar is encrypted and
    // saved on every accepted record; persistenceError() reports a failed
    // save while the ring keeps the text in memory. Returns true when the ring
    // accepted the text.
    bool recordText(const QString &text, const KiviRingToken &token);

    // Windows selection rule: takes the first row in the token's scope whose
    // captureMode is dictate, edit or dictateEdit, whose text is not
    // whitespace-only and whose status is neither rawOnly nor audioPending,
    // then records its text as kivi. Returns true when a row was recorded.
    bool recordLatestDictation(const QList<KiviRingDictationRow> &rows,
                               const KiviRingToken &token);

    // Newest kivi text while the sidecar is loaded for the current scope;
    // empty when none. This is never the system clipboard.
    QString mostRecent() const;
    std::optional<KiviRingSnapshot> captureMostRecent() const;

    int count() const;
    QStringList entryTexts() const;
    QString persistenceError() const;

    // Content deletion for the loaded scope. Removes entries created strictly
    // before beforeUtc, moves lastKivi to the newest kept entry when its entry
    // was removed, drops a lastKivi that has no dated backing entry, and
    // deletes the sidecar when nothing remains.
    void purgeBefore(const QDateTime &beforeUtc);

    // Owed deletion retry for any saved owner/scope, loaded or not. Removes
    // entries created strictly before beforeUtc and rewrites or deletes the
    // sidecar. With accountWide the saved org/workspace are ignored; otherwise
    // they must match. Another owner's sidecar is left untouched and returns
    // true. Invalid arguments, undecryptable or corrupt files, and encryption
    // or write failures return false without changing the file.
    bool purgeOwnerBefore(const QString &ownerId, const QDateTime &beforeUtc,
                          const QString &orgId = {}, const QString &workspaceId = {},
                          bool accountWide = false);

    // Sign-out and account-wide forget. Clears ring and lastKivi in memory,
    // bumps epoch and generation, and deletes the encrypted sidecar and any
    // leftover .tmp file. Linux's stronger sign-out rule deletes both clipboard
    // files; this is the kivi sidecar half and is never called by
    // ClipboardHistory::clear().
    void clear();

    // FormC normalization with trailing whitespace removed.
    static QString normalizeText(const QString &text);

signals:
    void changed();

private:
    struct Entry {
        QString id;
        QString text;
        QDateTime createdAt;
    };

    KiviRingCrypto resolvedCrypto() const;
    QDateTime nowUtc() const;
    void load();
    bool save();
    bool writePayload(const QJsonObject &root);

    QString m_path;
    KiviRingScope m_scope;
    bool m_scopeAssigned = false;
    bool m_loaded = false;
    bool m_incognito = false;
    quint64 m_epoch = 0;
    quint64 m_generation = 0;
    KiviRingCrypto m_crypto;
    std::function<QDateTime()> m_now;
    QString m_lastKivi;
    QString m_persistenceError;
    QList<Entry> m_entries;
};

} // namespace Kivi
