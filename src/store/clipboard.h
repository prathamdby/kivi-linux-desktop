#pragma once

#include "store/sealed_file.h"

#include <QDateTime>
#include <QList>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariantList>

namespace Kivi {

// Local, text-only, account-scoped clipboard history.
// No clipboard access, timers, or daemon dependencies live here; callers push
// text in through recordText() and read it back through rows().
class ClipboardHistory : public QObject {
    Q_OBJECT

public:
    static constexpr int Capacity = 100;
    static constexpr int MaxTextLength = 20000;
    static constexpr int ClubWindowSeconds = 600;

    explicit ClipboardHistory(const QString &storagePath, const Timings &timings = kTimings,
                              QObject *parent = nullptr);

    // Account boundary: drops in-memory rows and reloads only entries saved for
    // this owner. An empty id is a valid (signed-out) owner.
    void setOwner(const QString &userId);
    QString owner() const;

    // Off stops capture and clears visible rows while keeping the file on disk;
    // re-enabling reloads the owner's saved history.
    void setEnabled(bool enabled);
    bool enabled() const;

    // While incognito, recordText() is ignored; existing rows stay visible.
    void setIncognito(bool incognito);
    bool incognito() const;

    // source must be "kivi" or "general". General text over 20,000 chars is
    // rejected; kivi text is truncated to 20,000 chars.
    void recordText(const QString &text, const QString &source = QStringLiteral("general"));

    // Removes every entry whose normalized text matches.
    void removeText(const QString &text);

    // Forgets all entries and deletes the history file.
    void clear();

    // Removes entries created strictly before `beforeUtc` (content deletion).
    void purgeBefore(const QDateTime &beforeUtc);
    // Purges entries for `owner`, even when that owner is not the currently
    // loaded clipboard account (used for owed deletion retries at startup).
    bool purgeOwnerBefore(const QString &owner, const QDateTime &beforeUtc);

    // Newest first. filter is "all", "kivi", or "general". Adjacent kivi and
    // general entries with the same normalized text within 600 seconds are
    // collapsed into one row with source "clubbed".
    QVariantList rows(const QString &filter = QStringLiteral("all"),
                      const QString &query = {}) const;

    int count() const;
    QString persistenceError() const;

signals:
    void changed();

private:
    struct Entry {
        QString id;
        QString text;
        QString source;
        QDateTime createdAt;
    };

    static QString normalize(const QString &text);
    static QStringList validSources();

    void load();
    bool save();
    // Brings in what the file holds once it can be read again. False while it
    // cannot.
    bool catchUp();
    // Another try at what a keyring that had failed left undone.
    void retry();
    // purgeOwnerBefore() without saying so.
    bool purge(const QString &owner, bool current, const QDateTime &beforeUtc);

    QString m_path;
    QString m_owner;
    bool m_ownerAssigned = false;
    bool m_enabled = true;
    bool m_incognito = false;
    // While it is unreadable, what it holds is not in m_entries.
    kivi::store::SealedFile m_file;
    QString m_persistenceError;
    QList<Entry> m_entries;
};

} // namespace Kivi
