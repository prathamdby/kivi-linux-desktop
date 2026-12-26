#include "desktop/targets.h"

#include <QStringList>

#include <algorithm>

namespace kivi::desktop {

namespace {

bool containsAny(const QString &text, const QStringList &needles) {
    const QString lower = text.toLower();
    return std::any_of(needles.begin(), needles.end(),
                       [&](const QString &needle) { return lower.contains(needle); });
}

bool equalIgnoringCase(const QString &a, const QString &b) {
    return a.compare(b, Qt::CaseInsensitive) == 0;
}

bool isNamed(const FocusedWindow &window) {
    return !window.appId.isEmpty() || !window.title.isEmpty();
}

} // namespace

bool isTerminalApp(const QString &appId) {
    static const QStringList terminals{
        "kitty",   "alacritty",      "foot",         "wezterm",   "ghostty",    "xterm",
        "konsole", "gnome-terminal", "org.gnome.terminal",        "termite",    "st-256color",
        "urxvt",   "rxvt",           "tilix",        "sakura",    "terminator", "tabby",
        "console", "ptyxis",         "xfce4-terminal",            "qterminal",  "lxterminal",
        "mate-terminal",             "guake",        "tilda",     "yakuake",    "kgx",
        "blackbox",                  "io.elementary.terminal",    "terminal",  "dev.warp",
        "contour", "cool-retro-term", "waveterm",
    };
    // Too short to look for inside other names.
    static const QStringList exact{"rio", "hyper"};
    return containsAny(appId, terminals) || exact.contains(appId.toLower());
}

bool isKiviApp(const QString &appId) {
    return equalIgnoringCase(appId, QString::fromLatin1(kAppId)) || equalIgnoringCase(appId, QStringLiteral("kivi"));
}

bool isSensitiveWindow(const FocusedWindow &window) {
    static const QStringList apps{
        "keepass",   "bitwarden",        "1password",       "lastpass",     "protonpass",   "dashlane",
        "enpass",    "seahorse",         "kwallet",         "gnome-keyring", "pinentry",    "polkit",
        "hyprlock",  "swaylock",         "gtklock",         "i3lock",       "xscreensaver",
        "gnome-screensaver",             "xfce4-screensaver",              "remmina",      "freerdp",
        "virt-viewer", "virt-manager",   "looking-glass",   "gnucash",      "homebank",
        "remote-viewer",                 "proton-pass",     "me.proton.pass",              "gcr-prompter",
        "kscreenlocker",
    };
    static const QStringList titles{
        "password",        "passphrase",     "pin entry",        "unlock keyring",
        "private browsing", "private window", "incognito window", "credentials",
    };
    return containsAny(window.appId, apps) || containsAny(window.title, titles);
}

bool isSameApp(const FocusedWindow &expected, const FocusedWindow &current) {
    if (!isNamed(expected) || !isNamed(current))
        return false;
    if (expected.pid > 0 && current.pid > 0) {
        if (expected.pid != current.pid)
            return false;
        return expected.appId.isEmpty() || current.appId.isEmpty() || equalIgnoringCase(expected.appId, current.appId);
    }
    if (!expected.appId.isEmpty() && !current.appId.isEmpty()) {
        return equalIgnoringCase(expected.appId, current.appId)
               && (expected.title.isEmpty() || current.title.isEmpty() || expected.title == current.title);
    }
    return !expected.title.isEmpty() && expected.title == current.title;
}

bool isStillFocused(const FocusedWindow &expected, const FocusedWindow &current) {
    if (!expected.id.isEmpty() && !current.id.isEmpty() && !equalIgnoringCase(expected.id, current.id))
        return false;
    return isSameApp(expected, current);
}

bool isSameWindow(const FocusedWindow &expected, const FocusedWindow &current) {
    return !expected.id.isEmpty() && equalIgnoringCase(expected.id, current.id) && expected.pid > 0
           && expected.pid == current.pid && !expected.appId.isEmpty()
           && equalIgnoringCase(expected.appId, current.appId);
}

bool isSameView(const FocusedWindow &expected, const FocusedWindow &current) {
    return isSameWindow(expected, current) && !expected.title.isEmpty() && expected.title == current.title;
}

bool isVerifiable(const FocusedWindow &window) {
    return !window.id.isEmpty() && window.pid > 0 && !window.appId.isEmpty() && !window.title.isEmpty();
}

} // namespace kivi::desktop
