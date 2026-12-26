#pragma once

#include "core/types.h"
#include "store/sealed_file.h"

#include <QDateTime>
#include <QList>
#include <QObject>
#include <QString>

namespace kivi::store {

// The newest dictated text for one account. Kept even when clipboard history
// is off. It does not paste, watch keys, or read settings.
class TextRing : public QObject {
    Q_OBJECT

public:
    static constexpr int kMaxChars = 100000;

    explicit TextRing(const QString &path, const Kivi::Timings &timings = Kivi::kTimings,
                      QObject *parent = nullptr);

    void setScope(const std::optional<AccountScope> &scope);
    void setIncognito(bool incognito);

    // Ignored when signed out, incognito, or blank. Longer text is cut.
    // `at` is the take's own time; an invalid time means now. The same text
    // at the same time is left as it is.
    void remember(const QString &text, const QDateTime &at = {});

    // The newest text for the current account, including text remembered
    // before incognito. Empty when signed out.
    QString latest() const;

    // Drops text the purge names. A purge with no time does nothing. False
    // while the file cannot be read or written, so the caller asks again.
    bool purge(const DeletionPurge &purge);

private:
    struct Entry {
        AccountScope scope;
        QString text;
        QDateTime at;
    };

    // Takes what the file holds under what has been remembered since. False
    // while the file cannot be read; it is then left as it is.
    bool catchUp();
    bool save();
    void retry();

    SealedFile m_file;
    std::optional<AccountScope> m_scope;
    bool m_incognito = false;
    // Memory holds something the file does not yet.
    bool m_behind = false;
    QList<Entry> m_entries;
};

} // namespace kivi::store
