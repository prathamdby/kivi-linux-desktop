#include "core/hotkey_chords.h"

#include <QHash>
#include <QSet>
#include <algorithm>

namespace Kivi {

namespace {

const QStringList &modifierOrder()
{
    static const QStringList order = {
        QStringLiteral("Ctrl_L"), QStringLiteral("Ctrl_R"), QStringLiteral("Ctrl"),
        QStringLiteral("Super_L"), QStringLiteral("Super_R"), QStringLiteral("Super"),
        QStringLiteral("Alt_L"), QStringLiteral("Alt_R"), QStringLiteral("Alt"),
        QStringLiteral("Shift_L"), QStringLiteral("Shift_R"), QStringLiteral("Shift"),
    };
    return order;
}

const QStringList &namedKeys()
{
    static const QStringList names = {
        QStringLiteral("Space"), QStringLiteral("Enter"), QStringLiteral("Backspace"), QStringLiteral("Esc"),
        QStringLiteral("Tab"), QStringLiteral("Delete"), QStringLiteral("Insert"), QStringLiteral("Home"),
        QStringLiteral("End"), QStringLiteral("PageUp"), QStringLiteral("PageDown"), QStringLiteral("Up"),
        QStringLiteral("Down"), QStringLiteral("Left"), QStringLiteral("Right"), QStringLiteral("PrintScreen"),
        QStringLiteral("Pause"), QStringLiteral("CapsLock"), QStringLiteral("NumLock"),
        QStringLiteral("ScrollLock"), QStringLiteral("Plus"), QStringLiteral("Minus"), QStringLiteral("Comma"),
        QStringLiteral("Period"), QStringLiteral("Slash"), QStringLiteral("Semicolon"), QStringLiteral("Quote"),
        QStringLiteral("BracketLeft"), QStringLiteral("BracketRight"), QStringLiteral("Backslash"),
        QStringLiteral("Backquote"), QStringLiteral("Equal"),
    };
    return names;
}

// The stored spelling of a token, or empty when it names no key.
QString canonicalToken(const QString &raw)
{
    const QString trimmed = raw.trimmed();
    for (const QStringList *names : {&modifierOrder(), &namedKeys()}) {
        for (const QString &name : *names) {
            if (trimmed.compare(name, Qt::CaseInsensitive) == 0)
                return name;
        }
    }
    if (trimmed.size() == 1 && trimmed.at(0).isLetterOrNumber())
        return trimmed.toUpper();
    bool ok = false;
    const int number = trimmed.mid(1).toInt(&ok);
    if (ok && number >= 1 && number <= 24 && trimmed.startsWith(QLatin1Char('f'), Qt::CaseInsensitive))
        return QStringLiteral("F%1").arg(number);
    return {};
}

QString modifierFamily(const QString &token)
{
    for (const char *family : {"Ctrl", "Alt", "Shift", "Super"}) {
        if (token == QLatin1String(family) || token.startsWith(QLatin1String(family) + QLatin1Char('_')))
            return QString::fromLatin1(family);
    }
    return {};
}

QStringList otherKeys(const HotkeyChord &chord)
{
    QStringList keys;
    for (const QString &token : chord.tokens) {
        if (modifierFamily(token).isEmpty())
            keys.append(token);
    }
    return keys;
}

QSet<QString> families(const HotkeyChord &chord)
{
    QSet<QString> found;
    for (const QString &token : chord.tokens) {
        const QString family = modifierFamily(token);
        if (!family.isEmpty())
            found.insert(family);
    }
    return found;
}

// Whether one physical key can produce both tokens.
bool compatible(const QString &a, const QString &b)
{
    if (a == b)
        return true;
    const QString family = modifierFamily(a);
    return !family.isEmpty() && family == modifierFamily(b) && (a == family || b == family);
}

// Each token of `part` can be matched by its own token of `whole`.
bool fitsInside(const HotkeyChord &part, const HotkeyChord &whole)
{
    QStringList free = whole.tokens;
    QStringList pending;
    for (const QString &token : part.tokens) {
        if (!free.removeOne(token))
            pending.append(token);
    }
    for (const QString &token : pending) {
        const auto match = std::find_if(free.begin(), free.end(),
                                        [&](const QString &other) { return compatible(token, other); });
        if (match == free.end())
            return false;
        free.erase(match);
    }
    return true;
}

bool sameKeys(const HotkeyChord &a, const HotkeyChord &b)
{
    return a.tokens.size() == b.tokens.size() && fitsInside(a, b);
}

// Pressing `whole` is certain to press every key of `part`.
bool alwaysPresses(const HotkeyChord &whole, const HotkeyChord &part)
{
    for (const QString &token : part.tokens) {
        const bool pressed = std::any_of(whole.tokens.begin(), whole.tokens.end(), [&](const QString &other) {
            return other == token || modifierFamily(other) == token;
        });
        if (!pressed)
            return false;
    }
    return true;
}

struct KnownShortcut {
    const char *keys;
    const char *name;
};

const KnownShortcut kKnownLinuxShortcuts[] = {
    {"Ctrl+C", "Copy"},
    {"Ctrl+V", "Paste"},
    {"Ctrl+X", "Cut"},
    {"Ctrl+A", "Select All"},
    {"Ctrl+Z", "Undo"},
    {"Alt+Tab", "the app switcher"},
    {"Alt+F4", "Close Window"},
    {"Ctrl+Alt+T", "Open Terminal"},
};

QString modifierOnlyWarning(const HotkeyChord &chord)
{
    QStringList set = families(chord).values();
    set.sort();
    const QString key = set.join(QLatin1Char('+'));
    if (key == QLatin1String("Ctrl"))
        return QStringLiteral("may clash with Copy (Ctrl + C), Paste (Ctrl + V) and Undo (Ctrl + Z)");
    if (key == QLatin1String("Alt")) {
        if (chord.contains(QStringLiteral("Alt_R")) && !chord.contains(QStringLiteral("Alt_L")))
            return QStringLiteral("may clash with AltGr characters like @ on many keyboards, and the app switcher (Alt + Tab)");
        return QStringLiteral("may clash with the app switcher (Alt + Tab) and Close Window (Alt + F4)");
    }
    if (key == QLatin1String("Shift"))
        return QStringLiteral("may clash with typing capital letters (Shift + a letter)");
    if (key == QLatin1String("Alt+Ctrl"))
        return QStringLiteral("may clash with AltGr characters like @, which many keyboards type with Ctrl + Alt");
    if (key == QLatin1String("Ctrl+Shift"))
        return QStringLiteral("may clash with Redo in some apps (Ctrl + Shift + Z)");
    if (key == QLatin1String("Alt+Shift"))
        return QStringLiteral("may clash with the keyboard layout switch (Alt + Shift)");
    return {};
}

} // namespace

QString HotkeyChord::describe() const
{
    QStringList caps;
    for (const QString &token : tokens)
        caps.append(hotkeyKeyLabel(token));
    return caps.join(QStringLiteral(" + "));
}

QString hotkeyKeyLabel(const QString &token)
{
    static const QHash<QString, QString> labels = {
        {QStringLiteral("Ctrl_L"), QStringLiteral("L Ctrl")},   {QStringLiteral("Ctrl_R"), QStringLiteral("R Ctrl")},
        {QStringLiteral("Alt_L"), QStringLiteral("L Alt")},     {QStringLiteral("Alt_R"), QStringLiteral("R Alt")},
        {QStringLiteral("Shift_L"), QStringLiteral("L Shift")}, {QStringLiteral("Shift_R"), QStringLiteral("R Shift")},
        {QStringLiteral("Super_L"), QStringLiteral("Super")},   {QStringLiteral("Super_R"), QStringLiteral("Super")},
        {QStringLiteral("Delete"), QStringLiteral("Del")},      {QStringLiteral("PageUp"), QStringLiteral("PgUp")},
        {QStringLiteral("PageDown"), QStringLiteral("PgDn")},   {QStringLiteral("Plus"), QStringLiteral("+")},
        {QStringLiteral("Minus"), QStringLiteral("-")},         {QStringLiteral("Comma"), QStringLiteral(",")},
        {QStringLiteral("Period"), QStringLiteral(".")},        {QStringLiteral("Slash"), QStringLiteral("/")},
        {QStringLiteral("Semicolon"), QStringLiteral(";")},     {QStringLiteral("Quote"), QStringLiteral("'")},
        {QStringLiteral("BracketLeft"), QStringLiteral("[")},   {QStringLiteral("BracketRight"), QStringLiteral("]")},
        {QStringLiteral("Backslash"), QStringLiteral("\\")},    {QStringLiteral("Backquote"), QStringLiteral("`")},
        {QStringLiteral("Equal"), QStringLiteral("=")},
    };
    return labels.value(token, token);
}

std::optional<HotkeyChord> makeHotkeyChord(const QStringList &rawTokens)
{
    QStringList normalized;
    for (const QString &raw : rawTokens) {
        const QString token = canonicalToken(raw);
        if (token.isEmpty())
            return std::nullopt;
        if (!normalized.contains(token))
            normalized.append(token);
    }
    if (normalized.isEmpty())
        return std::nullopt;
    HotkeyChord chord;
    for (const QString &modifier : modifierOrder()) {
        if (normalized.contains(modifier))
            chord.tokens.append(modifier);
    }
    QStringList others;
    for (const QString &token : std::as_const(normalized)) {
        if (modifierFamily(token).isEmpty())
            others.append(token);
    }
    others.sort(Qt::CaseInsensitive);
    chord.tokens.append(others);
    return chord;
}

std::optional<HotkeyChord> parseHotkeyChord(const QString &storage)
{
    if (storage.trimmed().isEmpty())
        return std::nullopt;
    return makeHotkeyChord(storage.split(QLatin1Char('+')));
}

QString hotkeyTokenForKey(int key, quint32 nativeScanCode)
{
    const bool modifier = key == Qt::Key_Control || key == Qt::Key_Shift || key == Qt::Key_Alt
        || key == Qt::Key_AltGr || key == Qt::Key_Meta || key == Qt::Key_Super_L || key == Qt::Key_Super_R;
    if (modifier) {
        switch (nativeScanCode) {
        case 37: return QStringLiteral("Ctrl_L");
        case 105: return QStringLiteral("Ctrl_R");
        case 64: return QStringLiteral("Alt_L");
        case 108: return QStringLiteral("Alt_R");
        case 50: return QStringLiteral("Shift_L");
        case 62: return QStringLiteral("Shift_R");
        case 133: return QStringLiteral("Super_L");
        case 134: return QStringLiteral("Super_R");
        default: break;
        }
        switch (key) {
        case Qt::Key_Control: return QStringLiteral("Ctrl");
        case Qt::Key_Shift: return QStringLiteral("Shift");
        case Qt::Key_Alt: return QStringLiteral("Alt");
        case Qt::Key_AltGr: return QStringLiteral("Alt_R");
        case Qt::Key_Super_L: return QStringLiteral("Super_L");
        case Qt::Key_Super_R: return QStringLiteral("Super_R");
        default: return QStringLiteral("Super");
        }
    }
    // The digit row keeps its digit while Shift turns the key into punctuation.
    if (nativeScanCode >= 10 && nativeScanCode <= 19)
        return QString::number((nativeScanCode - 9) % 10);
    if ((key >= Qt::Key_A && key <= Qt::Key_Z) || (key >= Qt::Key_0 && key <= Qt::Key_9))
        return QString(QChar(key));
    if (key >= Qt::Key_F1 && key <= Qt::Key_F24)
        return QStringLiteral("F%1").arg(key - Qt::Key_F1 + 1);
    switch (key) {
    case Qt::Key_Space: return QStringLiteral("Space");
    case Qt::Key_Return:
    case Qt::Key_Enter: return QStringLiteral("Enter");
    case Qt::Key_Backspace: return QStringLiteral("Backspace");
    case Qt::Key_Escape: return QStringLiteral("Esc");
    case Qt::Key_Tab:
    case Qt::Key_Backtab: return QStringLiteral("Tab");
    case Qt::Key_Delete: return QStringLiteral("Delete");
    case Qt::Key_Insert: return QStringLiteral("Insert");
    case Qt::Key_Home: return QStringLiteral("Home");
    case Qt::Key_End: return QStringLiteral("End");
    case Qt::Key_PageUp: return QStringLiteral("PageUp");
    case Qt::Key_PageDown: return QStringLiteral("PageDown");
    case Qt::Key_Up: return QStringLiteral("Up");
    case Qt::Key_Down: return QStringLiteral("Down");
    case Qt::Key_Left: return QStringLiteral("Left");
    case Qt::Key_Right: return QStringLiteral("Right");
    case Qt::Key_Print:
    case Qt::Key_SysReq: return QStringLiteral("PrintScreen");
    case Qt::Key_Pause: return QStringLiteral("Pause");
    case Qt::Key_CapsLock: return QStringLiteral("CapsLock");
    case Qt::Key_NumLock: return QStringLiteral("NumLock");
    case Qt::Key_ScrollLock: return QStringLiteral("ScrollLock");
    case Qt::Key_Plus: return QStringLiteral("Plus");
    case Qt::Key_Minus: return QStringLiteral("Minus");
    case Qt::Key_Comma: return QStringLiteral("Comma");
    case Qt::Key_Period: return QStringLiteral("Period");
    case Qt::Key_Slash: return QStringLiteral("Slash");
    case Qt::Key_Semicolon: return QStringLiteral("Semicolon");
    case Qt::Key_Apostrophe: return QStringLiteral("Quote");
    case Qt::Key_BracketLeft: return QStringLiteral("BracketLeft");
    case Qt::Key_BracketRight: return QStringLiteral("BracketRight");
    case Qt::Key_Backslash: return QStringLiteral("Backslash");
    case Qt::Key_QuoteLeft: return QStringLiteral("Backquote");
    case Qt::Key_Equal: return QStringLiteral("Equal");
    default: return {};
    }
}

HotkeyChord defaultTalkChord()
{
    return *makeHotkeyChord({QStringLiteral("Ctrl"), QStringLiteral("Alt"), QStringLiteral("Space")});
}

HotkeyChord defaultHeyKiviChord()
{
    return *makeHotkeyChord({QStringLiteral("Super"), QStringLiteral("Alt"), QStringLiteral("E")});
}

QString hotkeySettingsRefusal(const HotkeyChord &talk, const HotkeyChord &heyKivi, bool editingHeyKivi)
{
    if (sameKeys(talk, heyKivi)) {
        if (!editingHeyKivi)
            return QStringLiteral("That's your Hey Kivi key (%1). Pick a different key.").arg(heyKivi.describe());
        return QStringLiteral("That's your talk hotkey (%1). Pick a different key.").arg(talk.describe());
    }
    if (heyKivi.tokens.size() < talk.tokens.size() && fitsInside(heyKivi, talk)) {
        if (!editingHeyKivi) {
            return QStringLiteral("Every press would also fire Hey Kivi (%1), so it could never dictate. Pick a different key.")
                .arg(heyKivi.describe());
        }
        return QStringLiteral("Hey Kivi would fire every time you press your Kivi key (%1). Pick a different key.")
            .arg(talk.describe());
    }
    return {};
}

QString hotkeyOverlapWarning(const HotkeyChord &talk, const HotkeyChord &heyKivi)
{
    if (talk.tokens.size() >= heyKivi.tokens.size() || !alwaysPresses(heyKivi, talk))
        return {};
    QStringList extra = heyKivi.tokens;
    for (const QString &token : talk.tokens) {
        const auto match = std::find_if(extra.begin(), extra.end(), [&](const QString &other) {
            return other == token || modifierFamily(other) == token;
        });
        if (match != extra.end())
            extra.erase(match);
    }
    const std::optional<HotkeyChord> keys = makeHotkeyChord(extra);
    if (!keys)
        return {};
    return QStringLiteral("Heads up: Hey Kivi starts with your Kivi key. Press %1 within half a second to switch to Hey Kivi; later, Kivi keeps dictating.")
        .arg(keys->describe());
}

HotkeyChord heyKiviFallback(const HotkeyChord &talk, const HotkeyChord &defaultHeyKivi)
{
    if (hotkeySettingsRefusal(talk, defaultHeyKivi, true).isEmpty())
        return defaultHeyKivi;
    const bool talkUsesAll = families(talk).size() == 4;
    QStringList additions = {QStringLiteral("Ctrl"), QStringLiteral("Shift"), QStringLiteral("Super"),
                             QStringLiteral("Alt")};
    for (int number = 13; number <= 24; ++number)
        additions.append(QStringLiteral("F%1").arg(number));
    for (const QString &addition : std::as_const(additions)) {
        if (talk.contains(addition) || families(talk).contains(addition))
            continue;
        const std::optional<HotkeyChord> chord = makeHotkeyChord(talk.tokens + QStringList{addition});
        if (!chord || (!talkUsesAll && families(*chord).size() == 4))
            continue;
        return *chord;
    }
    return defaultHeyKivi;
}

QString knownLinuxShortcutClash(const HotkeyChord &chord)
{
    for (const KnownShortcut &entry : kKnownLinuxShortcuts) {
        const HotkeyChord known = *parseHotkeyChord(QString::fromLatin1(entry.keys));
        if (sameKeys(chord, known))
            return QStringLiteral("%1 (%2)").arg(QString::fromLatin1(entry.name), known.describe());
    }
    return {};
}

HotkeyVerdict assessHotkeyChord(const HotkeyChord &chord, const HotkeyChord &defaultTalk,
                                const HotkeyChord &defaultHeyKivi)
{
    const QSet<QString> set = families(chord);
    const QStringList others = otherKeys(chord);
    const bool ctrlAlt = set.contains(QStringLiteral("Ctrl")) && set.contains(QStringLiteral("Alt"));
    if (ctrlAlt && chord.contains(QStringLiteral("Delete"))) {
        return {HotkeyRisk::Blocked,
                QStringLiteral("Ctrl + Alt + Del is reserved for logging out on most desktops, so Kivi can never use it.")};
    }
    if (ctrlAlt && chord.contains(QStringLiteral("Backspace"))) {
        return {HotkeyRisk::Blocked,
                QStringLiteral("Ctrl + Alt + Backspace can restart the display server, so Kivi can never use it.")};
    }
    if (set.contains(QStringLiteral("Super")) && chord.contains(QStringLiteral("L"))) {
        return {HotkeyRisk::Blocked,
                QStringLiteral("Super + L locks your screen, so every press would lock it. Pick something else.")};
    }
    if (!others.isEmpty() && set.isEmpty())
        return {HotkeyRisk::Warn, QStringLiteral("a lone key stops typing in other apps. Add a modifier.")};
    const QString clash = knownLinuxShortcutClash(chord);
    if (!clash.isEmpty())
        return {HotkeyRisk::Warn, QStringLiteral("may clash with ") + clash};
    if (chord == defaultTalk || chord == defaultHeyKivi || (others.isEmpty() && chord.tokens.size() == 1))
        return {};
    if (others.isEmpty()) {
        const QString warning = modifierOnlyWarning(chord);
        if (!warning.isEmpty())
            return {HotkeyRisk::Warn, warning};
    }
    if (set.contains(QStringLiteral("Super"))) {
        return {HotkeyRisk::Warn,
                QStringLiteral("may clash with a desktop shortcut. Most Super + key combos are taken.")};
    }
    if (chord.contains(QStringLiteral("F12")))
        return {HotkeyRisk::Warn, QStringLiteral("may clash with developer tools (F12) in browsers")};
    if (chord.contains(QStringLiteral("PrintScreen")))
        return {HotkeyRisk::Warn, QStringLiteral("may clash with screenshots (PrintScreen)")};
    return {};
}

bool isValidPasteLastChord(const HotkeyChord &paste, const HotkeyChord &talk,
                           const std::optional<HotkeyChord> &heyKivi)
{
    const QStringList others = otherKeys(paste);
    if (families(paste).isEmpty() || others.size() != 1 || others.first() == QLatin1String("F12"))
        return false;
    return !fitsInside(talk, paste) && !(heyKivi && fitsInside(*heyKivi, paste));
}

QString pasteLastHeadsUp(const QString &storage)
{
    const std::optional<HotkeyChord> chord = parseHotkeyChord(storage);
    const QString clash = chord ? knownLinuxShortcutClash(*chord) : QString();
    return clash.isEmpty() ? QString() : QStringLiteral("Heads up: may clash with ") + clash;
}

HeyKiviBinding loadHeyKiviBinding(const std::optional<QString> &stored, const HotkeyChord &talk,
                                  const HotkeyChord &defaultHeyKivi)
{
    HeyKiviBinding binding;
    binding.stored = stored;
    if (stored && stored->isEmpty())
        return binding;
    const std::optional<HotkeyChord> parsed = stored ? parseHotkeyChord(*stored) : std::nullopt;
    const HotkeyChord current = parsed ? *parsed : defaultHeyKivi;
    if (hotkeySettingsRefusal(talk, current, true).isEmpty()) {
        binding.chord = current;
        return binding;
    }
    const HotkeyChord fallback = heyKiviFallback(talk, defaultHeyKivi);
    binding.chord = fallback;
    binding.stored = fallback == defaultHeyKivi ? std::nullopt : std::optional<QString>(fallback.storage());
    binding.repaired = true;
    return binding;
}

QString heyKiviMovedNotice(const HotkeyChord &moved)
{
    return QStringLiteral("Your Hey Kivi key clashed with your Kivi key, so Kivi changed it to %1.")
        .arg(moved.describe());
}

} // namespace Kivi
