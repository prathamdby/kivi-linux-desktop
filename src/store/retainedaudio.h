#pragma once

#include <QByteArray>
#include <QDateTime>
#include <QFile>
#include <QJsonObject>
#include <QString>
#include <QVariantList>
#include <QVector>
#include <QtGlobal>

namespace Kivi {

// Standalone retained-audio store for "Retry failed dictations" parity.
//
// Each take is stored as a canonical 16-bit PCM WAV file plus a sibling JSON
// metadata record. Both live directly under the store directory:
//
//   <directory>/<takeId>.wav   RIFF/WAVE, PCM format 1, 16-bit little-endian
//   <directory>/<takeId>.json  metadata (takeId, ownerId, createdAt, ...)
//
// takeId must be a safe identifier (ASCII letters/digits, '-' and '_', at most
// 128 characters). No path separators or traversal sequences are accepted, so
// untrusted ids can never escape the store directory.
//
// Capacity follows the reference store: at most 100 takes and 1 GiB of stored
// PCM in total. A new take is rejected when the limits are reached; existing
// recordings (resolved or not) are never silently deleted to make room. Saving
// again under an existing takeId replaces that take in place. Callers may
// explicitly drop takes marked resolved in metadata via pruneForLimit().
//
// Nothing here uses QObject, timers, or an event loop.
class RetainedAudioStore {
public:
    static constexpr int MaxTakes = 100;
    static constexpr qint64 MaxTotalBytes = 1024LL * 1024LL * 1024LL; // 1 GiB
    static constexpr qint64 MaxTakeBytes = MaxTotalBytes;
    static constexpr int FormatVersion = 1;

    explicit RetainedAudioStore(const QString &directory);

    QString directory() const;

    // Stores a complete take. `pcm16` must be non-empty 16-bit little-endian
    // PCM whose length is a multiple of 2 * channels. `sampleRate` must be in
    // 1..768000 and `channels` in 1..8. `meta` is merged into the metadata
    // record first; the reserved keys (takeId, ownerId, createdAt, durationMs,
    // sampleRate, channels, bytes, format, version) are then written from the
    // authoritative inputs. A valid ISO-8601 `meta["createdAt"]` is honored;
    // otherwise an overwrite keeps the existing timestamp and a new take uses
    // the current UTC time. Returns false and sets lastError() on any failure.
    bool save(const QString &takeId, const QString &ownerId,
              const QByteArray &pcm16, int sampleRate, int channels,
              const QJsonObject &meta = {});

    // Loads a take's PCM and/or metadata. The WAV stream is validated even
    // when only metadata is requested; corrupt or missing audio fails and sets
    // lastError(). If the metadata JSON is missing or unreadable, metadata is
    // synthesized from the WAV header and file timestamp rather than failing.
    // Output pointers are only written on success.
    bool load(const QString &takeId, QByteArray *pcm16 = nullptr,
              QJsonObject *meta = nullptr);

    // Metadata maps for `ownerId`, newest first (createdAt descending, takeId
    // ascending as tie-break). An empty ownerId lists every owner. Each map
    // carries at least takeId, ownerId, createdAt (UTC ISO-8601 with ms),
    // durationMs, sampleRate, channels and bytes (PCM payload bytes), plus any
    // caller-supplied metadata. Unreadable metadata or missing audio files are
    // skipped and noted in lastError().
    QVariantList list(const QString &ownerId = {}) const;

    // True when takeId is valid and its WAV file parses as 16-bit PCM.
    bool contains(const QString &takeId) const;

    // Deletes the take's audio and metadata. Missing files are not an error.
    bool remove(const QString &takeId);

    // Deletes every take owned by exactly `ownerId` (an empty id targets takes
    // saved with the signed-out owner). Returns false if any deletion failed.
    bool clearOwner(const QString &ownerId);

    // Deletes this owner's takes created strictly before `beforeUtc`, narrowed
    // to an org or workspace when one is given. Returns the number removed, or
    // -1 when one or more files could not be deleted (lastError explains which
    // failure; remaining files stay enumerable). `unreadable` gets the number of
    // recordings left alone because their date could not be read.
    int purgeBefore(const QString &ownerId, const QDateTime &beforeUtc, const QString &orgId = {},
                    const QString &workspaceId = {}, int *unreadable = nullptr);

    // Deletes every identifiable take in the store (turning retention off).
    bool clearAll();

    // Deletes resolved takes oldest-first until the store is strictly below
    // MaxTakes and MaxTotalBytes, leaving room for a new take. Only entries
    // whose metadata marks them resolved ("resolved": true, or state/status
    // "resolved", case-insensitive) are eligible; unresolved recordings are
    // never removed. When `ownerId` is non-empty only that owner's resolved
    // takes are candidates, while the limits themselves remain store-wide.
    // Returns the number of takes removed; if the store is still at or over
    // the limits (for example when every entry is unresolved), lastError()
    // explains that unresolved takes were preserved.
    int pruneForLimit(const QString &ownerId = {});

    // Total stored PCM payload bytes for `ownerId`, or for the whole store
    // when ownerId is empty.
    qint64 totalBytes(const QString &ownerId = {}) const;

    QString lastError() const;

    // True for 1..128 ASCII letters/digits followed by letters, digits, '-'
    // or '_' (a leading digit is allowed). Rejects separators and dots.
    static bool isValidTakeId(const QString &takeId);

    // Duration of 16-bit PCM in whole milliseconds, or 0 for invalid input.
    static qint64 durationMsFor(const QByteArray &pcm16, int sampleRate,
                                int channels);

private:
    struct Entry {
        QString takeId;
        QString ownerId;
        QDateTime createdAt;
        QJsonObject meta;
        qint64 bytes = 0;
        bool resolved = false;
    };

    static QVector<Entry> scanEntries(const QString &directory, int *skipped);
    static bool readMeta(const QString &path, const QString &expectedTakeId,
                         QJsonObject *meta, QString *error);
    static bool parseWavHeader(QFile &file, QString *error, int *sampleRate,
                               int *channels, qint64 *dataOffset,
                               qint64 *dataSize);
    static bool deleteTakeFiles(const QString &directory, const QString &takeId,
                                QString *error);

    bool ensureDirectory(QString *error) const;

    QString m_directory;
    mutable QString m_lastError;
};

} // namespace Kivi
