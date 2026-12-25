#include "ui/tray/dbus_menu.h"

#include <QDBusMetaType>

namespace Kivi::Tray {

namespace {

QVariantMap propertiesOf(const MenuEntry &entry, const QStringList &only) {
    QVariantMap properties;
    if (!entry.command) {
        properties.insert(QStringLiteral("type"), QStringLiteral("separator"));
    } else {
        properties.insert(QStringLiteral("label"), entry.label);
        properties.insert(QStringLiteral("enabled"), entry.enabled);
    }
    if (!only.isEmpty()) {
        for (const QString &name : properties.keys()) {
            if (!only.contains(name))
                properties.remove(name);
        }
    }
    return properties;
}

} // namespace

QDBusArgument &operator<<(QDBusArgument &argument, const DbusMenuItemProperties &item) {
    argument.beginStructure();
    argument << item.id << item.properties;
    argument.endStructure();
    return argument;
}

const QDBusArgument &operator>>(const QDBusArgument &argument, DbusMenuItemProperties &item) {
    argument.beginStructure();
    argument >> item.id >> item.properties;
    argument.endStructure();
    return argument;
}

QDBusArgument &operator<<(QDBusArgument &argument, const DbusMenuRemovedProperties &item) {
    argument.beginStructure();
    argument << item.id << item.names;
    argument.endStructure();
    return argument;
}

const QDBusArgument &operator>>(const QDBusArgument &argument, DbusMenuRemovedProperties &item) {
    argument.beginStructure();
    argument >> item.id >> item.names;
    argument.endStructure();
    return argument;
}

QDBusArgument &operator<<(QDBusArgument &argument, const DbusMenuLayoutItem &item) {
    argument.beginStructure();
    argument << item.id << item.properties << item.children;
    argument.endStructure();
    return argument;
}

const QDBusArgument &operator>>(const QDBusArgument &argument, DbusMenuLayoutItem &item) {
    argument.beginStructure();
    argument >> item.id >> item.properties >> item.children;
    argument.endStructure();
    return argument;
}

QDBusArgument &operator<<(QDBusArgument &argument, const DbusMenuEvent &event) {
    argument.beginStructure();
    argument << event.id << event.eventId << event.data << event.timestamp;
    argument.endStructure();
    return argument;
}

const QDBusArgument &operator>>(const QDBusArgument &argument, DbusMenuEvent &event) {
    argument.beginStructure();
    argument >> event.id >> event.eventId >> event.data >> event.timestamp;
    argument.endStructure();
    return argument;
}

void registerDbusMenuTypes() {
    qDBusRegisterMetaType<DbusMenuItemProperties>();
    qDBusRegisterMetaType<QList<DbusMenuItemProperties>>();
    qDBusRegisterMetaType<DbusMenuRemovedProperties>();
    qDBusRegisterMetaType<QList<DbusMenuRemovedProperties>>();
    qDBusRegisterMetaType<DbusMenuLayoutItem>();
    qDBusRegisterMetaType<DbusMenuEvent>();
    qDBusRegisterMetaType<QList<DbusMenuEvent>>();
}

void DbusMenu::setEntries(const QList<MenuEntry> &entries) {
    if (entries == m_entries)
        return;
    QList<DbusMenuItemProperties> updated;
    for (const MenuEntry &next : entries) {
        const MenuEntry *old = entry(next.id);
        if (old && !(*old == next))
            updated.append({next.id, propertiesOf(next, {})});
    }
    m_entries = entries;
    ++m_revision;
    if (!updated.isEmpty())
        emit ItemsPropertiesUpdated(updated, {});
    emit LayoutUpdated(m_revision, 0);
}

const MenuEntry *DbusMenu::entry(int id) const {
    for (const MenuEntry &candidate : m_entries) {
        if (candidate.id == id)
            return &candidate;
    }
    return nullptr;
}

uint DbusMenu::GetLayout(int parentId, int recursionDepth, const QStringList &propertyNames,
                         DbusMenuLayoutItem &layout) {
    layout = {parentId, {}, {}};
    if (parentId == 0) {
        layout.properties.insert(QStringLiteral("children-display"), QStringLiteral("submenu"));
        if (recursionDepth != 0) {
            for (const MenuEntry &item : std::as_const(m_entries))
                layout.children.append(QVariant::fromValue(
                    QDBusVariant(QVariant::fromValue(DbusMenuLayoutItem{item.id, propertiesOf(item, propertyNames), {}}))));
        }
    } else if (const MenuEntry *item = entry(parentId)) {
        layout.properties = propertiesOf(*item, propertyNames);
    }
    return m_revision;
}

QList<DbusMenuItemProperties> DbusMenu::GetGroupProperties(const QList<int> &ids,
                                                           const QStringList &propertyNames) {
    QList<DbusMenuItemProperties> result;
    for (const MenuEntry &item : std::as_const(m_entries)) {
        if (ids.isEmpty() || ids.contains(item.id))
            result.append({item.id, propertiesOf(item, propertyNames)});
    }
    return result;
}

QDBusVariant DbusMenu::GetProperty(int id, const QString &name) {
    const MenuEntry *item = entry(id);
    const QVariant value = item ? propertiesOf(*item, {}).value(name) : QVariant();
    return QDBusVariant(value.isValid() ? value : QVariant(QString()));
}

void DbusMenu::Event(int id, const QString &eventId, const QDBusVariant &, uint) {
    const MenuEntry *item = entry(id);
    if (eventId == QLatin1String("clicked") && item && item->command && item->enabled && commandChosen)
        commandChosen(*item->command);
}

QList<int> DbusMenu::EventGroup(const QList<DbusMenuEvent> &events) {
    QList<int> unknown;
    for (const DbusMenuEvent &event : events) {
        if (!entry(event.id))
            unknown.append(event.id);
        Event(event.id, event.eventId, event.data, event.timestamp);
    }
    return unknown;
}

bool DbusMenu::AboutToShow(int) {
    return false;
}

QList<int> DbusMenu::AboutToShowGroup(const QList<int> &ids, QList<int> &idErrors) {
    for (const int id : ids) {
        if (id != 0 && !entry(id))
            idErrors.append(id);
    }
    return {};
}

} // namespace Kivi::Tray
