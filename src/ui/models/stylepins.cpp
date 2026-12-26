#include "ui/models/stylepins.h"

#include "desktop/style_apps.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSaveFile>

namespace kivi::ui {

namespace {

constexpr qint64 kMaxPinFileBytes = 65536;

QSet<QString> readPins(const QString &path) {
    QFile file(path);
    if (path.isEmpty() || !QFileInfo(path).isFile() || file.size() >= kMaxPinFileBytes
        || !file.open(QIODevice::ReadOnly))
        return {};
    QSet<QString> keys;
    for (const QJsonValue &entry : QJsonDocument::fromJson(file.readAll()).array()) {
        const QString key = kivi::desktop::styleAppKey(entry.toString());
        if (!key.isEmpty())
            keys.insert(key);
    }
    return keys;
}

} // namespace

StylePins::StylePins(QString path) : m_path(std::move(path)), m_keys(readPins(m_path)) {}

bool StylePins::pinned(const QString &id) const {
    return m_keys.contains(kivi::desktop::styleAppKey(id));
}

void StylePins::pin(const QString &id) {
    const QString key = kivi::desktop::styleAppKey(id);
    if (key.isEmpty() || m_keys.contains(key))
        return;
    m_keys.insert(key);
    save();
}

void StylePins::unpin(const QString &id) {
    if (m_keys.remove(kivi::desktop::styleAppKey(id)))
        save();
}

void StylePins::save() const {
    if (m_path.isEmpty() || !QDir().mkpath(QFileInfo(m_path).absolutePath()))
        return;
    QStringList keys(m_keys.begin(), m_keys.end());
    keys.sort();
    QSaveFile file(m_path);
    if (!file.open(QIODevice::WriteOnly))
        return;
    file.write(QJsonDocument(QJsonArray::fromStringList(keys)).toJson(QJsonDocument::Compact));
    file.commit();
}

} // namespace kivi::ui
