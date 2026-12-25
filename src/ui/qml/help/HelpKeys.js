.pragma library

// Help keys mirror the Windows HelpKeys rules: the slash key with exactly Ctrl
// opens the shortcut sheet, with exactly Ctrl and Shift toggles the Help menu,
// and Ctrl with comma opens Settings. Nothing is matched while a hotkey capture
// field is capturing, and no other modifier combination does anything. Escape
// is reported separately so menus and dialogs can close without swallowing the
// window's own cancel handling.

var Shortcuts = "shortcuts";
var Menu = "menu";
var Settings = "settings";

var ShortcutsSequence = "Ctrl+/";
var MenuSequence = "Ctrl+Shift+/";
var SettingsSequence = "Ctrl+,";
var MenuHint = "Ctrl+?";

// Qt::KeyboardModifiers values, accepted directly from QML key events.
var SHIFT_MODIFIER = 0x02000000;
var CONTROL_MODIFIER = 0x04000000;
var ALT_MODIFIER = 0x08000000;
var META_MODIFIER = 0x10000000;

var KEY_SLASH = 0x2f;
var KEY_QUESTION = 0x3f;
var KEY_COMMA = 0x2c;
var KEY_ESCAPE = 0x01000000;

function modifierState(modifiers) {
    if (typeof modifiers === "number") {
        return {
            ctrl: (modifiers & CONTROL_MODIFIER) !== 0,
            shift: (modifiers & SHIFT_MODIFIER) !== 0,
            alt: (modifiers & ALT_MODIFIER) !== 0,
            meta: (modifiers & META_MODIFIER) !== 0
        };
    }
    if (typeof modifiers === "string") {
        var parts = modifiers.split("+");
        var state = { ctrl: false, shift: false, alt: false, meta: false };
        for (var i = 0; i < parts.length; ++i) {
            var part = parts[i].trim().toLowerCase();
            if (part === "ctrl" || part === "control")
                state.ctrl = true;
            else if (part === "shift")
                state.shift = true;
            else if (part === "alt" || part === "option")
                state.alt = true;
            else if (part === "meta" || part === "super" || part === "win")
                state.meta = true;
        }
        return state;
    }
    var source = modifiers || {};
    return {
        ctrl: source.ctrl === true || source.control === true,
        shift: source.shift === true,
        alt: source.alt === true,
        meta: source.meta === true || source.super === true || source.win === true
    };
}

function keyName(key) {
    if (key === KEY_SLASH || key === "/")
        return "/";
    if (key === KEY_COMMA || key === ",")
        return ",";
    if (key === KEY_QUESTION || key === "?")
        return "/";
    if (key === KEY_ESCAPE || key === "Escape" || key === "Esc")
        return "Escape";
    return key;
}

function target(key, modifiers, capturing) {
    if (capturing === true)
        return "";
    var mods = modifierState(modifiers);
    if (mods.alt || mods.meta)
        return "";
    var name = keyName(key);
    if (name === "/") {
        if (mods.ctrl && mods.shift)
            return Menu;
        if (mods.ctrl && !mods.shift)
            return Shortcuts;
        return "";
    }
    if (name === ",") {
        if (mods.ctrl && !mods.shift)
            return Settings;
        return "";
    }
    return "";
}

function closesDialog(key, modifiers) {
    if (keyName(key) !== "Escape")
        return false;
    var mods = modifierState(modifiers);
    return !mods.ctrl && !mods.shift && !mods.alt && !mods.meta;
}
