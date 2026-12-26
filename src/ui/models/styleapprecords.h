#pragma once

#include "core/types.h"
#include "desktop/style_apps.h"
#include "ui/models/stylevoices.h"

#include <QDateTime>
#include <QJsonObject>
#include <QList>
#include <QString>
#include <QVector>

#include <optional>

namespace kivi::ui {

enum class StylePlacement { Assigned, Suggested, Other };

// One app as the styles server holds it.
struct StyleAppRecord {
    QString id;
    QString name; // the server's, may be empty
    QString slug;
    QString card; // its own tone card, empty while it follows its style
    QDateTime lastSeen;
    qint64 useCount = 0;
    StylePlacement placement = StylePlacement::Assigned;
    bool ownStyle = false;
    bool ownRules = false;
    bool exclusions = false;
};

// The styles snapshot as the Apps panel and an app's card read it, and the changes
// they can make to it before the next read.
class StyleAppRecords {
public:
    StyleAppRecords() = default;
    explicit StyleAppRecords(QJsonObject page) : m_page(std::move(page)) {}

    const QJsonObject &page() const { return m_page; }
    bool hasRules() const;
    QVector<StyleAppRecord> all() const;
    std::optional<StyleAppRecord> find(const QString &id) const;

    QString globalSlug() const; // empty when the snapshot has no global style
    bool hasPersona(const QString &slug) const;
    StyleVoice voiceOf(const QString &slug) const;
    QString cardOf(const QString &slug) const;
    // What an app does differently from its style; empty when nothing.
    Message ownNote(const StyleAppRecord &app) const;

    void place(const QString &id, const QString &name, const QString &slug);
    void setCard(const QString &id, const QString &card);
    void clearOwnStyle(const QString &id);

private:
    QJsonObject persona(const QString &slug) const;
    template <typename Change>
    bool change(const QString &id, const Change &change);

    QJsonObject m_page;
};

const kivi::desktop::StyleInstalledApp *styleInstalledFor(const QList<kivi::desktop::StyleInstalledApp> &installed,
                                                          const QString &id);
QString styleAppDisplayName(const StyleAppRecord &app, const QList<kivi::desktop::StyleInstalledApp> &installed);
// The installed name, else the server's, else one made from the id and capitalised, as Styles shows it.
QString styleAppName(const QString &installed, const QString &saved, const QString &id);
// What a sentence calls an app that has no name.
Message styleUnnamedApp();

} // namespace kivi::ui
