#include "core/hotkey_chords.h"

#include <QHash>
#include <QKeyEvent>

using namespace Qt::StringLiterals;

namespace kivi::core {

namespace {

const QStringList &modifierOrder() {
    static const QStringList order = {
        u"Ctrl_L"_s, u"Ctrl_R"_s, u"Ctrl"_s, u"Super_L"_s, u"Super_R"_s, u"Super"_s,
        u"Alt_L"_s,  u"Alt_R"_s,  u"Alt"_s,  u"Shift_L"_s, u"Shift_R"_s, u"Shift"_s,
    };
    return order;
}

QString canonicalToken(const QString &raw) {
    const QString trimmed = raw.trimmed();
    for (const QStringList *names : {&modifierOrder(), &hotkeyKeys()}) {
        for (const QString &name : *names) {
            if (trimmed.compare(name, Qt::CaseInsensitive) == 0)
                return name;
        }
    }
    return {};
}

bool isModifierKey(int key) {
    return key == Qt::Key_Control || key == Qt::Key_Shift || key == Qt::Key_Alt || key == Qt::Key_AltGr
        || key == Qt::Key_Meta || key == Qt::Key_Super_L || key == Qt::Key_Super_R;
}

QString modifierToken(int key, quint32 nativeScanCode) {
    switch (nativeScanCode) {
    case 37: return u"Ctrl_L"_s;
    case 105: return u"Ctrl_R"_s;
    case 64: return u"Alt_L"_s;
    case 108: return u"Alt_R"_s;
    case 50: return u"Shift_L"_s;
    case 62: return u"Shift_R"_s;
    case 133: return u"Super_L"_s;
    case 134: return u"Super_R"_s;
    default: break;
    }
    switch (key) {
    case Qt::Key_Control: return u"Ctrl"_s;
    case Qt::Key_Shift: return u"Shift"_s;
    case Qt::Key_Alt: return u"Alt"_s;
    case Qt::Key_AltGr: return u"Alt_R"_s;
    case Qt::Key_Super_L: return u"Super_L"_s;
    case Qt::Key_Super_R: return u"Super_R"_s;
    default: return u"Super"_s;
    }
}

QString namedToken(int key) {
    switch (key) {
    case Qt::Key_Space: return u"Space"_s;
    case Qt::Key_Return:
    case Qt::Key_Enter: return u"Enter"_s;
    case Qt::Key_Backspace: return u"Backspace"_s;
    case Qt::Key_Escape: return u"Esc"_s;
    case Qt::Key_Tab:
    case Qt::Key_Backtab: return u"Tab"_s;
    case Qt::Key_Delete: return u"Delete"_s;
    case Qt::Key_Insert: return u"Insert"_s;
    case Qt::Key_Home: return u"Home"_s;
    case Qt::Key_End: return u"End"_s;
    case Qt::Key_PageUp: return u"PageUp"_s;
    case Qt::Key_PageDown: return u"PageDown"_s;
    case Qt::Key_Up: return u"Up"_s;
    case Qt::Key_Down: return u"Down"_s;
    case Qt::Key_Left: return u"Left"_s;
    case Qt::Key_Right: return u"Right"_s;
    case Qt::Key_Print:
    case Qt::Key_SysReq: return u"PrintScreen"_s;
    case Qt::Key_Pause: return u"Pause"_s;
    case Qt::Key_CapsLock: return u"CapsLock"_s;
    case Qt::Key_NumLock: return u"NumLock"_s;
    case Qt::Key_ScrollLock: return u"ScrollLock"_s;
    case Qt::Key_Plus: return u"Plus"_s;
    case Qt::Key_Minus: return u"Minus"_s;
    case Qt::Key_Comma: return u"Comma"_s;
    case Qt::Key_Period: return u"Period"_s;
    case Qt::Key_Slash: return u"Slash"_s;
    case Qt::Key_Semicolon: return u"Semicolon"_s;
    case Qt::Key_Apostrophe: return u"Quote"_s;
    case Qt::Key_BracketLeft: return u"BracketLeft"_s;
    case Qt::Key_BracketRight: return u"BracketRight"_s;
    case Qt::Key_Backslash: return u"Backslash"_s;
    case Qt::Key_QuoteLeft: return u"Backquote"_s;
    case Qt::Key_Equal: return u"Equal"_s;
    default: return {};
    }
}

// Shift turns a US punctuation key into another symbol. The keycode says which key it is.
QString unshiftedToken(int key, quint32 nativeScanCode) {
    struct Shifted {
        int key;
        quint32 scanCode;
        const char *token;
    };
    static constexpr Shifted kShifted[] = {
        {Qt::Key_Underscore, 20, "Minus"},     {Qt::Key_Plus, 21, "Equal"},
        {Qt::Key_BraceLeft, 34, "BracketLeft"}, {Qt::Key_BraceRight, 35, "BracketRight"},
        {Qt::Key_Colon, 47, "Semicolon"},       {Qt::Key_QuoteDbl, 48, "Quote"},
        {Qt::Key_AsciiTilde, 49, "Backquote"},  {Qt::Key_Bar, 51, "Backslash"},
        {Qt::Key_Less, 59, "Comma"},            {Qt::Key_Greater, 60, "Period"},
        {Qt::Key_Question, 61, "Slash"},
    };
    for (const Shifted &shifted : kShifted) {
        if (key == shifted.key && nativeScanCode == shifted.scanCode)
            return QString::fromLatin1(shifted.token);
    }
    return {};
}

} // namespace

const QStringList &hotkeyKeys() {
    static const QStringList keys = [] {
        QStringList all{u"Backspace"_s, u"Tab"_s,  u"Enter"_s,       u"Pause"_s,  u"CapsLock"_s, u"Esc"_s,
                        u"Space"_s,     u"PageUp"_s, u"PageDown"_s,  u"End"_s,    u"Home"_s,     u"Left"_s,
                        u"Up"_s,        u"Right"_s,  u"Down"_s,      u"PrintScreen"_s, u"Insert"_s, u"Delete"_s};
        for (char key = '0'; key <= '9'; ++key)
            all.append(QString(QLatin1Char(key)));
        for (char key = 'A'; key <= 'Z'; ++key)
            all.append(QString(QLatin1Char(key)));
        all.append(u"Plus"_s);
        for (int number = 1; number <= 24; ++number)
            all.append(u"F%1"_s.arg(number));
        all.append({u"NumLock"_s, u"ScrollLock"_s, u"Semicolon"_s, u"Equal"_s, u"Comma"_s, u"Minus"_s, u"Period"_s,
                    u"Slash"_s, u"Backquote"_s, u"BracketLeft"_s, u"Backslash"_s, u"BracketRight"_s, u"Quote"_s});
        return all;
    }();
    return keys;
}

QString hotkeyKeyLabel(const QString &token) {
    static const QHash<QString, QString> labels = {
        {u"Ctrl_L"_s, u"L Ctrl"_s},   {u"Ctrl_R"_s, u"R Ctrl"_s},   {u"Alt_L"_s, u"L Alt"_s},
        {u"Alt_R"_s, u"R Alt"_s},     {u"Shift_L"_s, u"L Shift"_s}, {u"Shift_R"_s, u"R Shift"_s},
        {u"Super_L"_s, u"Super"_s},   {u"Super_R"_s, u"Super"_s},   {u"Delete"_s, u"Del"_s},
        {u"PageUp"_s, u"PgUp"_s},     {u"PageDown"_s, u"PgDn"_s},   {u"Plus"_s, u"+"_s},
        {u"Minus"_s, u"-"_s},         {u"Comma"_s, u","_s},         {u"Period"_s, u"."_s},
        {u"Slash"_s, u"/"_s},         {u"Semicolon"_s, u";"_s},     {u"Quote"_s, u"'"_s},
        {u"BracketLeft"_s, u"["_s},   {u"BracketRight"_s, u"]"_s},  {u"Backslash"_s, u"\\"_s},
        {u"Backquote"_s, u"`"_s},     {u"Equal"_s, u"="_s},
    };
    return labels.value(token, token);
}

std::optional<HotkeyChord> makeHotkeyChord(const QStringList &rawTokens) {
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
        if (!modifierOrder().contains(token))
            others.append(token);
    }
    others.sort(Qt::CaseInsensitive);
    chord.tokens.append(others);
    return chord;
}

std::optional<HotkeyChord> parseHotkeyChord(const QString &storage) {
    if (storage.trimmed().isEmpty())
        return std::nullopt;
    return makeHotkeyChord(storage.split(u'+'));
}

QString hotkeyTokenForKey(int key, quint32 nativeScanCode) {
    if (isModifierKey(key))
        return modifierToken(key, nativeScanCode);
    // The digit row keeps its digit while Shift turns the key into punctuation.
    if (nativeScanCode >= 10 && nativeScanCode <= 19)
        return QString::number((nativeScanCode - 9) % 10);
    if ((key >= Qt::Key_A && key <= Qt::Key_Z) || (key >= Qt::Key_0 && key <= Qt::Key_9))
        return QString(QChar(key));
    if (key >= Qt::Key_F1 && key <= Qt::Key_F24)
        return u"F%1"_s.arg(key - Qt::Key_F1 + 1);
    const QString punctuation = unshiftedToken(key, nativeScanCode);
    return punctuation.isEmpty() ? namedToken(key) : punctuation;
}

HotkeyChord defaultTalkChord() {
    return *makeHotkeyChord({u"Ctrl"_s, u"Alt"_s, u"Space"_s});
}

HotkeyChord defaultHeyKiviChord() {
    return *makeHotkeyChord({u"Super"_s, u"Alt"_s, u"E"_s});
}

} // namespace kivi::core
