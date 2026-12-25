#pragma once

#include <QString>
#include <QStringList>
#include <QtGlobal>

#include <optional>

namespace kivi::core {

// A chord stored as readable tokens joined by "+", never as numeric key codes.
// A modifier without a side stands for either side. This file has no sentences.
struct HotkeyChord {
    QStringList tokens;

    bool contains(const QString &token) const { return tokens.contains(token); }
    QString storage() const { return tokens.join(QLatin1Char('+')); }
    bool operator==(const HotkeyChord &other) const { return tokens == other.tokens; }
    bool operator!=(const HotkeyChord &other) const { return tokens != other.tokens; }
};

std::optional<HotkeyChord> makeHotkeyChord(const QStringList &tokens);
std::optional<HotkeyChord> parseHotkeyChord(const QString &storage);
QString hotkeyKeyLabel(const QString &token);
QString hotkeyTokenForKey(int key, quint32 nativeScanCode);
// Every key that is not a modifier, in the order a fallback tries them.
const QStringList &hotkeyKeys();

HotkeyChord defaultTalkChord();
HotkeyChord defaultHeyKiviChord();

} // namespace kivi::core
