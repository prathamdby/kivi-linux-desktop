#pragma once

#include <QString>
#include <QStringList>
#include <optional>

// Linux hotkey chords. A chord is stored as readable tokens joined by "+",
// such as "Ctrl+Alt+Space" or "Alt_R", never as Windows virtual-key codes.
// A modifier without a side ("Ctrl") stands for either side.
namespace Kivi {

struct HotkeyChord {
    QStringList tokens;

    bool contains(const QString &token) const { return tokens.contains(token); }
    QString describe() const;
    QString storage() const { return tokens.join(QLatin1Char('+')); }
    bool operator==(const HotkeyChord &other) const { return tokens == other.tokens; }
    bool operator!=(const HotkeyChord &other) const { return tokens != other.tokens; }
};

std::optional<HotkeyChord> makeHotkeyChord(const QStringList &tokens);
std::optional<HotkeyChord> parseHotkeyChord(const QString &storage);
QString hotkeyKeyLabel(const QString &token);

// Maps a Qt key press to a chord token. The native scan code (XKB keycode)
// tells left and right modifiers apart. Empty means the key cannot be bound.
QString hotkeyTokenForKey(int key, quint32 nativeScanCode);

HotkeyChord defaultTalkChord();
HotkeyChord defaultHeyKiviChord();

enum class HotkeyRisk { Ok, Warn, Blocked };

struct HotkeyVerdict {
    HotkeyRisk risk = HotkeyRisk::Ok;
    QString message;
};

QString hotkeySettingsRefusal(const HotkeyChord &talk, const HotkeyChord &heyKivi, bool editingHeyKivi);
QString hotkeyOverlapWarning(const HotkeyChord &talk, const HotkeyChord &heyKivi);
HotkeyChord heyKiviFallback(const HotkeyChord &talk, const HotkeyChord &defaultHeyKivi = defaultHeyKiviChord());
QString knownLinuxShortcutClash(const HotkeyChord &chord);
HotkeyVerdict assessHotkeyChord(const HotkeyChord &chord, const HotkeyChord &defaultTalk = defaultTalkChord(),
                                const HotkeyChord &defaultHeyKivi = defaultHeyKiviChord());

// Paste last needs a modifier plus one key that does not also press a talk chord.
bool isValidPasteLastChord(const HotkeyChord &paste, const HotkeyChord &talk,
                           const std::optional<HotkeyChord> &heyKivi);
QString pasteLastHeadsUp(const QString &storage);

// A stored Hey Kivi value of nullopt means the default and "" means off.
struct HeyKiviBinding {
    std::optional<HotkeyChord> chord;
    std::optional<QString> stored;
    bool repaired = false;
};

// Loads the stored Hey Kivi key, replacing one that collides with the talk key.
HeyKiviBinding loadHeyKiviBinding(const std::optional<QString> &stored, const HotkeyChord &talk,
                                  const HotkeyChord &defaultHeyKivi = defaultHeyKiviChord());
QString heyKiviMovedNotice(const HotkeyChord &moved);

} // namespace Kivi
