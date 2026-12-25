#pragma once

#include "desktop/style_apps.h"

#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
#include <QSet>
#include <QVariantMap>

namespace Kivi {

// The data behind one voice's Apps panel (Windows StylesV3AppsPanel and
// StylesV3Store.AssignAppAsync).
//
// Feed it each snapshot with load(). When assignRequested fires, send
// PUT v2/persona-styles/apps/assignment and report with assigned() or
// assignFailed(). refreshNeeded asks for a new GET v2/persona-styles.
class StyleAppsModel : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantMap state READ state NOTIFY changed)

public:
    // cachePath is the styles cache file. Pins are cachePath + ".pinned".
    // An empty path keeps the set in memory and writes no file.
    StyleAppsModel(const QString &personaSlug, const QList<StyleInstalledApp> &installed,
                   const QString &cachePath = {}, QObject *parent = nullptr);

    // fresh is false for a cached snapshot, which cannot be written over.
    void load(const QJsonObject &snapshot, bool fresh);

    // {voiceTitle, addedTitle, addedCount, added, othersTitle, othersCount,
    // others, noMatch, chooseTitle}; a row is {bundleId, name, icon, caption,
    // action, assigning, error}. An added row's action is "Remove" or empty.
    // noMatch is empty unless a search finds nothing; chooseTitle is the title
    // of the "Choose another app…" dialog.
    QVariantMap state() const;

    // Filters both sections by app name.
    Q_INVOKABLE void setSearch(const QString &query);

    // Add, or move here from another voice.
    Q_INVOKABLE void add(const QString &bundleId);
    Q_INVOKABLE void remove(const QString &bundleId);
    // A file from the "Choose another app…" dialog.
    Q_INVOKABLE void chooseFile(const QString &path);
    Q_INVOKABLE void clearError();

    void assigned(const QString &bundleId, const QString &personaSlug);
    void assignFailed(const QString &bundleId, int status, const QByteArray &body = QByteArray(),
                      bool offline = false);

signals:
    void changed();
    void assignRequested(const QString &bundleId, const QString &targetSlug,
                         const QString &expectedSlug);
    void refreshNeeded();
    void notice(const QString &message);

private:
    enum class Verb { Add, Move, Remove };
    struct App {
        QString bundleId;
        QString name;
        QString slug;
        QString placement;
        bool suggested = false;
        bool hasOwnStyle = false;
        qint64 useCount = 0;
        QString lastSeen;
        QString ownNote;
    };
    struct Pending {
        QString rowId;
        QString name;
        Verb verb;
    };

    QList<App> shownApps() const;
    const StyleInstalledApp *installedFor(const QString &bundleId) const;
    QString nameOf(const QString &bundleId, const QString &serverName) const;
    QJsonObject persona(const QString &slug) const;
    QString globalSlug() const;
    QString ownNote(const QJsonObject &app) const;
    bool released(const App &app) const;
    void setPinned(const QString &bundleId, bool pinned);
    QVariantMap sections() const; // {voiceTitle, added, others}, unfiltered
    void assign(const QString &rowId, const QString &name, const QString &target, Verb verb);

    const QString m_slug;
    const QList<StyleInstalledApp> m_installed;
    QJsonArray m_personas;
    QList<App> m_apps;
    bool m_fresh = false;
    bool m_hasRules = false;
    QString m_search;
    QHash<QString, Pending> m_pending; // by sent bundle id, lowercased
    QSet<QString> m_pins; // styleAppKey values kept after a global assign
    QString m_cachePath;
    QString m_errorId;
    QString m_error;
};

} // namespace Kivi
