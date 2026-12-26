#pragma once

#include <QSet>
#include <QString>

namespace kivi::ui {

// The small pin file. The path is given; this class does not choose a directory.
// The file is read once. A pin that cannot be written still holds until exit.
class StylePins {
public:
    explicit StylePins(QString path);

    bool pinned(const QString &id) const;
    void pin(const QString &id);
    void unpin(const QString &id);

private:
    void save() const;

    QString m_path;
    QSet<QString> m_keys;
};

} // namespace kivi::ui
