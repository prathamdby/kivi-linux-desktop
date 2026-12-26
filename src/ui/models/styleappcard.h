#pragma once

#include "core/timings.h"
#include "desktop/style_apps.h"
#include "ui/models/styleapprecords.h"

#include <QHash>
#include <QList>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QVariantMap>

namespace kivi::ui {

// The card of the app that is open, and the changes to an app's own style that are
// on their way, have failed, or can still be undone.
class StyleAppCard : public QObject {
    Q_OBJECT

public:
    explicit StyleAppCard(const Kivi::Timings &timings, QObject *parent = nullptr);

    QString openApp() const { return m_openApp; }
    void open(const QString &appId);
    QVariantMap map(const StyleAppRecords &records, const QList<kivi::desktop::StyleInstalledApp> &installed,
                    bool fresh) const;

    // The newest tone asked for shows until every request is answered.
    QString shownCard(const StyleAppRecords &records, const StyleAppRecord &app) const;
    void toneSent(const QString &appId, const QString &card);
    QString toneAnswered(const QString &appId); // the card that was asked, empty if none was
    bool toneWaiting(const QString &appId) const;
    void toneFailed(const QString &appId, const QString &error);

    // A reset or its undo. False while the app already has one on the way.
    bool begin(const QString &appId);
    bool busy(const QString &appId) const;
    // Ends it. True when the person has not looked away since it began.
    bool end(const QString &appId);
    void resetFailed(const QString &appId, const QString &error);

    void showNotice(const QString &appId, bool undoAvailable);
    void dismissNotice();
    QString noticeApp() const { return m_noticeApp; }
    bool undoAvailable() const { return m_undoAvailable; }
    void closeUndo();
    void clearErrors();

signals:
    void undoClosed();

private:
    QString m_openApp;
    QHash<QString, QStringList> m_tones;
    QHash<QString, QString> m_toneErrors;
    QHash<QString, bool> m_busy; // whether its notice is still wanted
    QHash<QString, QString> m_resetErrors;
    QString m_noticeApp;
    bool m_undoAvailable = false;
    QTimer m_undoWindow;
};

} // namespace kivi::ui
