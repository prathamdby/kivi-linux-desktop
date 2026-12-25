#include "ui/kivi_theme.h"

#include "core/timings.h"
#include "desktop/compositor/compositor.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>

#include <cmath>

namespace kivi::ui {

namespace {

QColor argb(int r, int g, int b, int a = 255) {
    return QColor(r, g, b, a);
}

const QHash<QString, QColor> &darkPalette() {
    static const QHash<QString, QColor> colors{
        {QStringLiteral("background"), QColor("#0C0E0C")},
        {QStringLiteral("foreground"), QColor("#E9E7DD")},
        {QStringLiteral("accent"), QColor("#BBD987")},
        {QStringLiteral("accentForeground"), QColor("#06070E")},
        {QStringLiteral("accentText"), QColor("#BBD987")},
        {QStringLiteral("accentWash"), argb(0x90, 0xC4, 0x6A, 0x1F)},
        {QStringLiteral("surface1"), QColor("#18191A")},
        {QStringLiteral("surface2"), QColor("#1E1E1E")},
        {QStringLiteral("sideBackground"), QColor("#000000")},
        {QStringLiteral("sideRowSelected"), QColor("#262626")},
        {QStringLiteral("sideRowHover"), QColor("#191919")},
        {QStringLiteral("sideText"), QColor("#F5F5F5")},
        {QStringLiteral("sideSecondary"), QColor("#B3B3B3")},
        {QStringLiteral("muted"), QColor("#A7A99E")},
        {QStringLiteral("inkSecondary"), QColor("#A7A99E")},
        {QStringLiteral("inkTertiary"), QColor("#84887D")},
        {QStringLiteral("selection"), QColor("#262626")},
        {QStringLiteral("lighter_background"), QColor("#18191A")},
        {QStringLiteral("border1"), QColor("#2C2C2E")},
        {QStringLiteral("border2"), QColor("#3A3A3C")},
        {QStringLiteral("hairline"), argb(255, 255, 255, 0x14)},
        {QStringLiteral("stateListening"), QColor("#F8A86C")},
        {QStringLiteral("stateProcessing"), QColor("#788CFF")},
        {QStringLiteral("stateSettled"), QColor("#8FCE6E")},
        {QStringLiteral("stateError"), QColor("#F0716F")},
        {QStringLiteral("error"), QColor("#F0716F")},
        {QStringLiteral("danger"), QColor("#FC5130")},
        {QStringLiteral("red"), QColor("#FC5130")},
        {QStringLiteral("green"), QColor("#90C46A")},
        {QStringLiteral("yellow"), QColor("#D8B85C")},
        {QStringLiteral("orange"), QColor("#F8A86C")},
        {QStringLiteral("blue"), QColor("#788CFF")},
        {QStringLiteral("magenta"), QColor("#E08A76")},
        {QStringLiteral("cyan"), QColor("#788CFF")},
    };
    return colors;
}

const QHash<QString, QColor> &lightPalette() {
    static const QHash<QString, QColor> colors{
        {QStringLiteral("background"), QColor("#F6F3EA")},
        {QStringLiteral("foreground"), QColor("#20241F")},
        {QStringLiteral("accent"), QColor("#3F6220")},
        {QStringLiteral("accentForeground"), QColor("#FFFFFF")},
        {QStringLiteral("accentText"), QColor("#254922")},
        {QStringLiteral("accentWash"), QColor("#E3EFD2")},
        {QStringLiteral("surface1"), QColor("#FCFAF3")},
        {QStringLiteral("surface2"), QColor("#FFFFFF")},
        {QStringLiteral("sideBackground"), QColor("#F0ECE1")},
        {QStringLiteral("sideRowSelected"), QColor("#E2DCCF")},
        {QStringLiteral("sideRowHover"), QColor("#E8E2D6")},
        {QStringLiteral("sideText"), QColor("#1A1D18")},
        {QStringLiteral("sideSecondary"), QColor("#5F6558")},
        {QStringLiteral("muted"), QColor("#5C6454")},
        {QStringLiteral("inkSecondary"), QColor("#5C6454")},
        {QStringLiteral("inkTertiary"), QColor("#666D5F")},
        {QStringLiteral("selection"), QColor("#E2DCCF")},
        {QStringLiteral("lighter_background"), QColor("#FCFAF3")},
        {QStringLiteral("border1"), QColor("#D4CDBD")},
        {QStringLiteral("border2"), QColor("#BDB49F")},
        {QStringLiteral("hairline"), argb(0x24, 0x24, 0x1F, 0x38)},
        {QStringLiteral("stateListening"), QColor("#B54A14")},
        {QStringLiteral("stateProcessing"), QColor("#303CC8")},
        {QStringLiteral("stateSettled"), QColor("#47643A")},
        {QStringLiteral("stateError"), QColor("#780000")},
        {QStringLiteral("error"), QColor("#780000")},
        {QStringLiteral("danger"), QColor("#B23A22")},
        {QStringLiteral("red"), QColor("#B23A22")},
        {QStringLiteral("green"), QColor("#177423")},
        {QStringLiteral("yellow"), QColor("#8A6419")},
        {QStringLiteral("orange"), QColor("#B54A14")},
        {QStringLiteral("blue"), QColor("#303CC8")},
        {QStringLiteral("magenta"), QColor("#9C3D2C")},
        {QStringLiteral("cyan"), QColor("#303CC8")},
    };
    return colors;
}

double luminance(const QColor &c) {
    auto linear = [](double v) { return v <= .04045 ? v / 12.92 : std::pow((v + .055) / 1.055, 2.4); };
    return .2126 * linear(c.redF()) + .7152 * linear(c.greenF()) + .0722 * linear(c.blueF());
}

// A missing colors.toml is not light, so "system" on a desktop without Omarchy is Kivi's dark palette.
bool lightModeFromColorsToml(const QString &path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return false;
    static const QRegularExpression entry(R"re(^\s*([a-z0-9_]+)\s*=\s*(["']?)(#[0-9a-fA-F]{6}|light|dark)\2\s*(#.*)?$)re");
    QHash<QString, QString> modes;
    QColor background;
    while (!file.atEnd()) {
        const auto match = entry.match(QString::fromUtf8(file.readLine()).trimmed());
        if (!match.hasMatch())
            continue;
        const QString key = match.captured(1);
        const QString value = match.captured(3);
        if (value.startsWith('#')) {
            if (key == QLatin1String("background") || key == QLatin1String("bg"))
                background = QColor(value);
        } else {
            modes.insert(key, value);
        }
    }
    QString mode = modes.value(QStringLiteral("mode"), modes.value(QStringLiteral("theme_type")));
    if (mode.isEmpty() && QFileInfo::exists(QFileInfo(path).absolutePath() + "/light.mode"))
        mode = QStringLiteral("light");
    if (mode.isEmpty() && background.isValid())
        mode = luminance(background) > .179 ? QStringLiteral("light") : QStringLiteral("dark");
    return mode == QLatin1String("light");
}

} // namespace

Theme::Theme(QObject *parent) : QObject(parent), m_owned(desktop::makeCompositor()) {
    m_compositor = m_owned.get();
    start({});
}

Theme::Theme(const QString &directory, desktop::Compositor *compositor, QObject *parent)
    : QObject(parent), m_compositor(compositor) {
    start(directory);
}

Theme::~Theme() {
    if (m_compositor)
        disconnect(m_compositor, nullptr, this, nullptr);
}

void Theme::start(const QString &directory) {
    m_directory = directory.isEmpty() ? QDir::homePath() + "/.local/state/omarchy/current" : directory;
    m_debounce.setSingleShot(true);
    m_debounce.setInterval(Kivi::kTimings.ui.reload);
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, this, [this] { m_debounce.start(); });
    connect(&m_watcher, &QFileSystemWatcher::fileChanged, this, [this] { m_debounce.start(); });
    connect(&m_debounce, &QTimer::timeout, this, &Theme::reload);
    if (m_compositor)
        connect(m_compositor, &desktop::Compositor::cornerRadiusChanged, this, &Theme::changed);
    reload();
}

void Theme::setAppearance(const QString &appearance) {
    QString normalized = appearance.trimmed().toLower();
    if (normalized != QLatin1String("light") && normalized != QLatin1String("dark"))
        normalized = QStringLiteral("system");
    if (normalized == m_appearance)
        return;
    m_appearance = normalized;
    reload();
    emit changed();
}

int Theme::radius() const {
    return m_compositor ? m_compositor->cornerRadius() : 0;
}

QColor Theme::color(const QString &key) const {
    if (const auto it = m_colors.constFind(key); it != m_colors.constEnd())
        return *it;
    return darkPalette().value(key, darkPalette().value(QStringLiteral("foreground")));
}

QVariantMap Theme::colors() const {
    QVariantMap colors;
    const QHash<QString, QColor> &palette = m_light ? lightPalette() : darkPalette();
    for (auto it = palette.begin(); it != palette.end(); ++it)
        colors.insert(it.key(), it.value());
    return colors;
}

void Theme::reload() {
    const auto paths = m_watcher.files() + m_watcher.directories();
    if (!paths.isEmpty())
        m_watcher.removePaths(paths);

    // A theme switch replaces symlinks and files, so watch the parents too and
    // re-arm after every change. Watching the nearest existing ancestor means
    // installing Omarchy later works without restarting the app.
    QString ancestor = m_directory;
    while (!QFileInfo::exists(ancestor) && ancestor != "/")
        ancestor = QFileInfo(ancestor).absolutePath();
    QStringList candidates{ancestor, QFileInfo(ancestor).absolutePath(), m_directory, m_directory + "/theme",
                           m_directory + "/theme/colors.toml"};
    candidates.removeDuplicates();
    for (const auto &path : candidates)
        if (QFileInfo::exists(path))
            m_watcher.addPath(path);

    bool light = false;
    if (m_appearance == QLatin1String("light"))
        light = true;
    else if (m_appearance == QLatin1String("dark"))
        light = false;
    else
        light = lightModeFromColorsToml(m_directory + "/theme/colors.toml");
    const QHash<QString, QColor> &palette = light ? lightPalette() : darkPalette();
    if (palette != m_colors || light != m_light) {
        m_colors = palette;
        m_light = light;
        emit changed();
    }
}

} // namespace kivi::ui
