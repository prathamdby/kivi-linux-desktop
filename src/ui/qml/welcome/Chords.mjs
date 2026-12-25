// Key chords as the walkthrough shows and checks them, written "Ctrl + Alt + E".

const portalDesktop = desktop => desktop === "kde" || desktop === "gnome";

export const defaultTalk = desktop => portalDesktop(desktop) ? "Ctrl + Alt + Space" : "Right Alt";
export const defaultHeyKivi = desktop => portalDesktop(desktop) ? "Ctrl + Alt + E" : "Super + Alt + E";

export const keys = chord => chord.split(" + ");

const holds = chord => keys(chord).some(key => /^(Right |Left )?(Ctrl|Alt|Super)$/.test(key));
const within = (part, whole) => keys(part).every(key => keys(whole).includes(key));

// Why a captured chord cannot be used, or "" when it can.
export function refusal(candidate, heyKivi, other, desktop) {
    if (!holds(candidate)) {
        return heyKivi
            ? "Pick a shortcut with Ctrl, Alt or Super, like " + defaultHeyKivi(desktop)
              + ". A lone key stops typing in other apps."
            : "Pick a key you can hold, like Right Ctrl or " + defaultTalk(desktop)
              + ". A lone key stops typing in other apps.";
    }
    const talk = heyKivi ? other : candidate;
    const edit = heyKivi ? candidate : other;
    if (within(talk, edit) && within(edit, talk)) {
        return heyKivi ? "That's your talk hotkey (" + talk + "). Pick a different key."
                       : "That's your Hey Kivi key (" + edit + "). Pick a different key.";
    }
    if (within(edit, talk)) {
        return heyKivi
            ? "Hey Kivi would fire every time you press your Kivi key (" + talk + "). Pick a different key."
            : "Every press would also fire Hey Kivi (" + edit + "), so it could never dictate. Pick a different key.";
    }
    return "";
}

// X keysyms tell the two sides of a modifier apart.
const SIDED = {
    0xffe3: "Left Ctrl", 0xffe4: "Right Ctrl", 0xffe9: "Left Alt", 0xffea: "Right Alt",
    0xfe03: "Right Alt", 0xffeb: "Left Super", 0xffec: "Right Super",
};

const modifierName = key => ({
    [Qt.Key_Control]: "Ctrl", [Qt.Key_Alt]: "Alt", [Qt.Key_AltGr]: "Right Alt", [Qt.Key_Meta]: "Super",
    [Qt.Key_Super_L]: "Super", [Qt.Key_Super_R]: "Super", [Qt.Key_Shift]: "Shift",
})[key] || "";

export const isModifier = key => modifierName(key) !== "";

function keyName(key) {
    if (key >= Qt.Key_F1 && key <= Qt.Key_F35)
        return "F" + (key - Qt.Key_F1 + 1);
    switch (key) {
    case Qt.Key_Space: return "Space";
    case Qt.Key_Return:
    case Qt.Key_Enter: return "Enter";
    case Qt.Key_Tab: return "Tab";
    case Qt.Key_Backspace: return "Backspace";
    case Qt.Key_Insert: return "Insert";
    case Qt.Key_Delete: return "Del";
    }
    return key > 0x20 && key < 0x7f ? String.fromCharCode(key) : "";
}

// The chord a key event completes: modifiers held plus this key.
export function captured(key, modifiers, nativeKey) {
    const own = SIDED[nativeKey] || modifierName(key);
    const held = [[Qt.ControlModifier, "Ctrl"], [Qt.MetaModifier, "Super"], [Qt.AltModifier, "Alt"],
                  [Qt.ShiftModifier, "Shift"]]
        .filter(([bit, name]) => modifiers & bit && !own.endsWith(name))
        .map(([, name]) => name);
    const last = own || keyName(key);
    return last ? held.concat(last).join(" + ") : "";
}
