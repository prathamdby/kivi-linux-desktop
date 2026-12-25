#pragma once

#include "ui/tray/tray_menu.h"

#include <QDBusArgument>
#include <QDBusVariant>
#include <QList>
#include <QObject>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>

#include <functional>

namespace Kivi::Tray {

// The structures of com.canonical.dbusmenu.
struct DbusMenuItemProperties { // (ia{sv})
    int id = 0;
    QVariantMap properties;
};

struct DbusMenuRemovedProperties { // (ias)
    int id = 0;
    QStringList names;
};

struct DbusMenuLayoutItem { // (ia{sv}av)
    int id = 0;
    QVariantMap properties;
    QVariantList children;
};

struct DbusMenuEvent { // (isvu)
    int id = 0;
    QString eventId;
    QDBusVariant data;
    uint timestamp = 0;
};

QDBusArgument &operator<<(QDBusArgument &argument, const DbusMenuItemProperties &item);
const QDBusArgument &operator>>(const QDBusArgument &argument, DbusMenuItemProperties &item);
QDBusArgument &operator<<(QDBusArgument &argument, const DbusMenuRemovedProperties &item);
const QDBusArgument &operator>>(const QDBusArgument &argument, DbusMenuRemovedProperties &item);
QDBusArgument &operator<<(QDBusArgument &argument, const DbusMenuLayoutItem &item);
const QDBusArgument &operator>>(const QDBusArgument &argument, DbusMenuLayoutItem &item);
QDBusArgument &operator<<(QDBusArgument &argument, const DbusMenuEvent &event);
const QDBusArgument &operator>>(const QDBusArgument &argument, DbusMenuEvent &event);

void registerDbusMenuTypes();

// Serves a flat list of MenuEntry over com.canonical.dbusmenu. The slot
// signatures spell out their namespace because QtDBus looks types up by name.
class DbusMenu : public QObject {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "com.canonical.dbusmenu")
    Q_PROPERTY(uint Version READ version)
    Q_PROPERTY(QString TextDirection READ textDirection)
    Q_PROPERTY(QString Status READ status)
    Q_PROPERTY(QStringList IconThemePath READ iconThemePath)

public:
    using QObject::QObject;

    void setEntries(const QList<MenuEntry> &entries);

    uint version() const { return 3; }
    QString textDirection() const { return QStringLiteral("ltr"); }
    QString status() const { return QStringLiteral("normal"); }
    QStringList iconThemePath() const { return {}; }

    std::function<void(Command command)> commandChosen;

public slots:
    uint GetLayout(int parentId, int recursionDepth, const QStringList &propertyNames,
                   Kivi::Tray::DbusMenuLayoutItem &layout);
    QList<Kivi::Tray::DbusMenuItemProperties> GetGroupProperties(const QList<int> &ids,
                                                                 const QStringList &propertyNames);
    QDBusVariant GetProperty(int id, const QString &name);
    void Event(int id, const QString &eventId, const QDBusVariant &data, uint timestamp);
    QList<int> EventGroup(const QList<Kivi::Tray::DbusMenuEvent> &events);
    bool AboutToShow(int id);
    QList<int> AboutToShowGroup(const QList<int> &ids, QList<int> &idErrors);

signals:
    void LayoutUpdated(uint revision, int parent);
    void ItemsPropertiesUpdated(const QList<Kivi::Tray::DbusMenuItemProperties> &updated,
                                const QList<Kivi::Tray::DbusMenuRemovedProperties> &removed);

private:
    const MenuEntry *entry(int id) const;

    QList<MenuEntry> m_entries;
    uint m_revision = 0;
};

} // namespace Kivi::Tray

Q_DECLARE_METATYPE(Kivi::Tray::DbusMenuItemProperties)
Q_DECLARE_METATYPE(Kivi::Tray::DbusMenuRemovedProperties)
Q_DECLARE_METATYPE(Kivi::Tray::DbusMenuLayoutItem)
Q_DECLARE_METATYPE(Kivi::Tray::DbusMenuEvent)
