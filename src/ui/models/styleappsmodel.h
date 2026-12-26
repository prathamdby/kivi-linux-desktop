#pragma once

#include "core/timings.h"
#include "desktop/style_apps.h"
#include "ui/models/styleappcard.h"
#include "ui/models/styleapplist.h"
#include "ui/models/styleapprecords.h"
#include "ui/models/stylepins.h"

#include <QHash>
#include <QJsonObject>
#include <QList>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>

#include <optional>

namespace kivi::ui {

// The Apps panel and the card of one app. A snapshot and the installed apps come in.
// Requests go out as signals, and each is answered by the method named after it.
class StyleAppsModel : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList added READ added NOTIFY changed)
    Q_PROPERTY(QVariantList other READ other NOTIFY changed)
    Q_PROPERTY(QVariantMap panel READ panel NOTIFY changed)
    Q_PROPERTY(QString query READ query WRITE setQuery NOTIFY changed)
    Q_PROPERTY(QString voice READ voice WRITE setVoice NOTIFY changed)
    Q_PROPERTY(QString openApp READ openApp WRITE setOpenApp NOTIFY changed)
    Q_PROPERTY(QVariantMap card READ card NOTIFY changed)
    Q_PROPERTY(bool undoAvailable READ undoAvailable NOTIFY changed)

public:
    StyleAppsModel(QString pinPath, const Kivi::Timings &timings, QObject *parent = nullptr);

    QVariantList added() const { return m_added; }
    QVariantList other() const { return m_other; }
    QVariantMap panel() const;
    QString query() const { return m_query; }
    void setQuery(const QString &query);
    QString voice() const { return m_voice; } // a persona slug
    void setVoice(const QString &slug);
    QString openApp() const { return m_card.openApp(); }
    void setOpenApp(const QString &appId); // empty closes the card
    QVariantMap card() const { return m_card.map(m_records, m_installed, m_fresh); }
    bool undoAvailable() const { return m_card.undoAvailable(); }

    // fresh is false for a saved snapshot, which nothing may be written over.
    void setSnapshot(const QJsonObject &snapshot, bool fresh = true);
    void setInstalled(const QList<kivi::desktop::StyleInstalledApp> &apps);

    Q_INVOKABLE void assign(const QString &appId); // add, or move here
    Q_INVOKABLE void remove(const QString &appId);
    Q_INVOKABLE void chooseFile(const QString &path);
    Q_INVOKABLE void clearError(); // the panel closed
    // The chip after a style's apps, when `hidden` of them did not fit.
    Q_INVOKABLE QVariantMap addChip(int hidden) const;
    Q_INVOKABLE void setTone(const QString &appId, const QString &tone);
    Q_INVOKABLE void reset(const QString &appId);
    Q_INVOKABLE void undoReset();

    // status is 0 when no reply arrived, and offline then says why.
    void assigned(const QString &appId, const QString &personaSlug);
    void assignFailed(const QString &appId, int status, const QString &serverText, bool offline = false);
    void toneSaved(const QString &appId);
    void toneFailed(const QString &appId, int status, const QString &serverText, bool offline = false);
    void resetDone(const QString &appId, bool undoAvailable);
    void resetFailed(const QString &appId, int status, const QString &serverText, bool offline = false);
    void undoDone(const QString &appId);
    void undoFailed(const QString &appId, int status, const QString &serverText, bool offline = false);

signals:
    void changed();
    void assignRequested(const QString &appId, const QString &personaSlug, const QString &expectedSlug);
    void toneRequested(const QString &appId, const QString &personaSlug, const QString &card);
    void resetRequested(const QString &appId);
    void undoResetRequested(const QString &appId);
    void refreshNeeded();
    void notice(const QString &message);

private:
    enum class Verb { Add, Move, Remove };
    struct Assigning {
        QString panel;
        QString name;
        Verb verb = Verb::Add;
    };
    struct Failed {
        QString appId;
        QString sentence;
    };

    std::optional<StyleAppRow> row(const QString &appId, bool added) const;
    // Marks one assignment as under way. The result is what to ask for.
    std::optional<QStringList> begin(const QString &appId, const QString &name, const QString &target, Verb verb);
    void ask(const QList<QStringList> &assignments);
    void rebuild();
    void publish(bool refresh = false);

    StylePins m_pins;
    StyleAppRecords m_records;
    QList<kivi::desktop::StyleInstalledApp> m_installed;
    bool m_fresh = false;
    QString m_query;
    QString m_voice = QStringLiteral("global");
    QVector<StyleAppRow> m_rows;
    QVariantList m_added;
    QVariantList m_other;
    QHash<QString, Assigning> m_assigning; // by lower-case app id
    QHash<QString, Failed> m_failed;       // by persona slug
    StyleAppCard m_card;
};

} // namespace kivi::ui
