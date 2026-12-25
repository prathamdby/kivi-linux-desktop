#pragma once

#include <QByteArray>
#include <QDBusArgument>
#include <QDBusObjectPath>
#include <QList>
#include <QObject>
#include <QPoint>
#include <QString>

#include <functional>

namespace Kivi::Tray {

// An icon as StatusNotifierItem carries it: ARGB32 in network byte order.
struct SniPixmap {
    int width = 0;
    int height = 0;
    QByteArray data;
};

struct SniToolTip {
    QString iconName;
    QList<SniPixmap> iconPixmap;
    QString title;
    QString description;
};

QDBusArgument &operator<<(QDBusArgument &argument, const SniPixmap &pixmap);
const QDBusArgument &operator>>(const QDBusArgument &argument, SniPixmap &pixmap);
QDBusArgument &operator<<(QDBusArgument &argument, const SniToolTip &toolTip);
const QDBusArgument &operator>>(const QDBusArgument &argument, SniToolTip &toolTip);

void registerSniTypes();

// The org.kde.StatusNotifierItem object. Nothing about it changes while Kivi
// runs; what does change is in the menu it points to.
class SniItem : public QObject {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.kde.StatusNotifierItem")
    Q_PROPERTY(QString Category READ category)
    Q_PROPERTY(QString Id READ id)
    Q_PROPERTY(QString Title READ title)
    Q_PROPERTY(QString Status READ status)
    Q_PROPERTY(int WindowId READ windowId)
    Q_PROPERTY(QString IconName READ iconName)
    Q_PROPERTY(QList<Kivi::Tray::SniPixmap> IconPixmap READ iconPixmap)
    Q_PROPERTY(Kivi::Tray::SniToolTip ToolTip READ toolTip)
    Q_PROPERTY(bool ItemIsMenu READ itemIsMenu)
    Q_PROPERTY(QDBusObjectPath Menu READ menu)

public:
    explicit SniItem(const QString &menuPath, QObject *parent = nullptr);

    QString category() const { return QStringLiteral("ApplicationStatus"); }
    QString id() const { return QStringLiteral("kivi"); }
    QString title() const { return QStringLiteral("Kivi"); }
    QString status() const { return QStringLiteral("Active"); }
    int windowId() const { return 0; }
    QString iconName() const { return QStringLiteral("kivi"); }
    QList<SniPixmap> iconPixmap() const { return m_pixmaps; }
    SniToolTip toolTip() const;
    bool itemIsMenu() const { return false; }
    QDBusObjectPath menu() const { return m_menu; }

    std::function<void(const QPoint &pointer)> activated;

public slots:
    void Activate(int x, int y);
    void SecondaryActivate(int x, int y);
    void ContextMenu(int x, int y);
    void Scroll(int delta, const QString &orientation);

private:
    QDBusObjectPath m_menu;
    QList<SniPixmap> m_pixmaps;
};

} // namespace Kivi::Tray

Q_DECLARE_METATYPE(Kivi::Tray::SniPixmap)
Q_DECLARE_METATYPE(Kivi::Tray::SniToolTip)
