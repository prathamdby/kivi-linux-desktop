#pragma once

#include "core/types.h"

#include <QDateTime>
#include <QList>
#include <QString>

namespace kivi::store {

// The newest dictated text for one account. Kept even when clipboard history
// is off. It does not paste, watch keys, or read settings.
class TextRing {
public:
    static constexpr int kMaxChars = 100000;

    explicit TextRing(const QString &path);

    void setScope(const std::optional<AccountScope> &scope);
    void setIncognito(bool incognito);

    // Ignored when signed out, incognito, or blank. Longer text is cut.
    // `at` is the take's own time; an invalid time means now. The same text
    // at the same time is left as it is.
    void remember(const QString &text, const QDateTime &at = {});

    // The newest text for the current account, including text remembered
    // before incognito. Empty when signed out.
    QString latest() const;

    // Drops text the purge names. A purge with no time does nothing.
    bool purge(const DeletionPurge &purge);

private:
    struct Entry {
        AccountScope scope;
        QString text;
        QDateTime at;
    };

    void load();
    bool save();

    QString m_path;
    std::optional<AccountScope> m_scope;
    bool m_incognito = false;
    QString m_text;
    QList<Entry> m_entries;
};

} // namespace kivi::store
