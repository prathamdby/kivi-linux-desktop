#pragma once

#include <QColor>
#include <QFileSystemWatcher>
#include <QHash>
#include <QObject>
#include <QString>
#include <QTimer>
#include <QVariantMap>

#include <memory>

namespace kivi::desktop {
class Compositor;
}

namespace kivi::ui {

// Kivi's official branding palette. The current Omarchy appearance selects
// Kivi's dark or light palette. Window rounding comes from the compositor.
class Theme : public QObject {
    Q_OBJECT
    Q_PROPERTY(QColor accent READ accent NOTIFY changed)
    Q_PROPERTY(QColor accentForeground READ accentForeground NOTIFY changed)
    Q_PROPERTY(QColor background READ background NOTIFY changed)
    Q_PROPERTY(QColor foreground READ foreground NOTIFY changed)
    Q_PROPERTY(QVariantMap colors READ colors NOTIFY changed)
    Q_PROPERTY(bool light READ light NOTIFY changed)
    Q_PROPERTY(QString appearance READ appearance WRITE setAppearance NOTIFY changed)
    Q_PROPERTY(int radius READ radius NOTIFY changed)
    Q_PROPERTY(QString displayFont READ displayFont CONSTANT)
    Q_PROPERTY(QString readingFont READ readingFont CONSTANT)

public:
    explicit Theme(QObject *parent = nullptr);
    // Tests pass a palette directory and a compositor. A null compositor gives
    // no rounding and does not talk to this session.
    Theme(const QString &directory, kivi::desktop::Compositor *compositor, QObject *parent = nullptr);
    ~Theme() override;

    QColor accent() const { return color(QStringLiteral("accent")); }
    QColor accentForeground() const { return color(QStringLiteral("accentForeground")); }
    QColor background() const { return color(QStringLiteral("background")); }
    QColor foreground() const { return color(QStringLiteral("foreground")); }
    QVariantMap colors() const;
    bool light() const { return m_light; }
    QString appearance() const { return m_appearance; }
    void setAppearance(const QString &appearance);
    int radius() const;
    QString displayFont() const { return QStringLiteral("Space Grotesk SemiBold"); }
    QString readingFont() const { return QStringLiteral("Kivi Reading"); }

signals:
    void changed();

private:
    void start(const QString &directory);
    QColor color(const QString &key) const;
    void reload();

    std::unique_ptr<kivi::desktop::Compositor> m_owned;
    kivi::desktop::Compositor *m_compositor = nullptr;
    QString m_directory;
    QHash<QString, QColor> m_colors;
    bool m_light = false;
    QString m_appearance = QStringLiteral("system");
    QFileSystemWatcher m_watcher;
    QTimer m_debounce;
};

} // namespace kivi::ui
