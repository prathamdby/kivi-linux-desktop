#include "desktop/input/wtype.h"

#include "core/timings.h"
#include "desktop/loop.h"

#include <QStandardPaths>
#include <QStringList>

#include <linux/input-event-codes.h>

namespace kivi::desktop {

namespace {

// wtype numbers keys from evdev code 1 in order of first use, so releasing
// never-pressed placeholders first puts the key on its usual code, which
// XWayland needs. GTK 3 ignores the last code, so VoidSymbol follows the key.
// Adapted from Hex; see NOTICE.
bool send(const QStringList &modifiers, const QString &key, int evdevCode) {
    const QStringList arguments = wtypeArguments(modifiers, key, evdevCode);
    return run(QStringLiteral("wtype"), arguments, Kivi::kTimings.desktop.wtypeCommand).has_value();
}

QStringList chordModifiers(bool shift) {
    return shift ? QStringList{QStringLiteral("ctrl"), QStringLiteral("shift")} : QStringList{QStringLiteral("ctrl")};
}

class WtypeKeys : public KeySender {
public:
    bool ready(Message *why) override {
        if (!QStandardPaths::findExecutable(QStringLiteral("wtype")).isEmpty())
            return true;
        if (why)
            why->source = QT_TRANSLATE_NOOP("Desktop", "Install wtype so Kivi can paste.");
        return false;
    }
    bool paste(const std::optional<FocusedWindow> &, bool terminal) override {
        return send(chordModifiers(terminal), QStringLiteral("v"), KEY_V);
    }
    bool copy(const FocusedWindow &, bool terminal) override {
        return send(chordModifiers(terminal), QStringLiteral("c"), KEY_C);
    }
    bool pressReturn(const FocusedWindow &) override { return send({}, QStringLiteral("Return"), KEY_ENTER); }
};

} // namespace

QStringList wtypeArguments(const QStringList &modifiers, const QString &key, int evdevCode) {
    QStringList args;
    for (int code = 1; code < evdevCode; ++code)
        args << QStringLiteral("-p") << QStringLiteral("U%1").arg(0x2460 + code - 1, 0, 16);
    for (const QString &modifier : modifiers)
        args << QStringLiteral("-M") << modifier;
    args << QStringLiteral("-k") << key;
    for (auto modifier = modifiers.crbegin(); modifier != modifiers.crend(); ++modifier)
        args << QStringLiteral("-m") << *modifier;
    args << QStringLiteral("-p") << QStringLiteral("VoidSymbol");
    return args;
}

std::unique_ptr<KeySender> makeWtypeKeys() {
    return std::make_unique<WtypeKeys>();
}

} // namespace kivi::desktop
