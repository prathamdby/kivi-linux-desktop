#include "ui/tray/sni_item.h"

#include <QDBusMetaType>
#include <QImage>
#include <QtEndian>

namespace Kivi::Tray {

namespace {

QList<SniPixmap> appIcon() {
    QList<SniPixmap> pixmaps;
    for (const int size : {16, 24, 32, 48, 64}) {
        const QImage image = QImage(QStringLiteral(":/tray/icons/kivi-%1.png").arg(size))
                                 .convertToFormat(QImage::Format_ARGB32);
        if (image.isNull())
            continue;
        SniPixmap pixmap{image.width(), image.height(), QByteArray(image.width() * image.height() * 4, '\0')};
        for (int y = 0; y < image.height(); ++y)
            qToBigEndian<quint32>(image.constScanLine(y), image.width(), pixmap.data.data() + y * image.width() * 4);
        pixmaps.append(pixmap);
    }
    return pixmaps;
}

} // namespace

QDBusArgument &operator<<(QDBusArgument &argument, const SniPixmap &pixmap) {
    argument.beginStructure();
    argument << pixmap.width << pixmap.height << pixmap.data;
    argument.endStructure();
    return argument;
}

const QDBusArgument &operator>>(const QDBusArgument &argument, SniPixmap &pixmap) {
    argument.beginStructure();
    argument >> pixmap.width >> pixmap.height >> pixmap.data;
    argument.endStructure();
    return argument;
}

QDBusArgument &operator<<(QDBusArgument &argument, const SniToolTip &toolTip) {
    argument.beginStructure();
    argument << toolTip.iconName << toolTip.iconPixmap << toolTip.title << toolTip.description;
    argument.endStructure();
    return argument;
}

const QDBusArgument &operator>>(const QDBusArgument &argument, SniToolTip &toolTip) {
    argument.beginStructure();
    argument >> toolTip.iconName >> toolTip.iconPixmap >> toolTip.title >> toolTip.description;
    argument.endStructure();
    return argument;
}

void registerSniTypes() {
    qDBusRegisterMetaType<SniPixmap>();
    qDBusRegisterMetaType<QList<SniPixmap>>();
    qDBusRegisterMetaType<SniToolTip>();
}

SniItem::SniItem(const QString &menuPath, QObject *parent)
    : QObject(parent), m_menu(menuPath), m_pixmaps(appIcon()) {}

SniToolTip SniItem::toolTip() const {
    return {iconName(), m_pixmaps, title(), QString()};
}

void SniItem::Activate(int x, int y) {
    if (activated)
        activated(QPoint(x, y));
}

// A middle click does nothing, as on Windows.
void SniItem::SecondaryActivate(int, int) {}

// Only hosts that don't draw the menu themselves call this for a right click.
void SniItem::ContextMenu(int x, int y) {
    Activate(x, y);
}

void SniItem::Scroll(int, const QString &) {}

} // namespace Kivi::Tray
