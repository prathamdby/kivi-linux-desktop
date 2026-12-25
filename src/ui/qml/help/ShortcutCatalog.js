.pragma library

// Builds the shortcut sheet rows from live bindings and capability flags.
// Every gated row appears only when its capability is true, so the sheet never
// advertises a key the shell does not handle. Capability keys:
//   goToPage, settings, toggleSidebar, help, thisList,
//   historySearch, historyMove, historyOpenClose, historyCopy,
//   historyOriginalFinal, historyDelete, historyUndoDelete,
//   shortcutsNew, shortcutsSave, shortcutsDelete

var TalkingTitle = "Talking, in any app";
var KiviTitle = "In Kivi";
var HistoryTitle = "In History";
var ShortcutsTitle = "In Shortcuts";

var ModifierLabels = {
    ctrl: true,
    control: true,
    "right ctrl": true,
    "left ctrl": true,
    alt: true,
    option: true,
    "right alt": true,
    "left alt": true,
    shift: true,
    "right shift": true,
    "left shift": true,
    super: true,
    meta: true,
    win: true,
    "left win": true,
    "right win": true,
    "left super": true,
    "right super": true,
    "left meta": true,
    "right meta": true
};

function normalizeKeycaps(value) {
    if (value === undefined || value === null)
        return [];
    if (typeof value === "string") {
        var parts = value.split("+");
        var parsed = [];
        for (var j = 0; j < parts.length; ++j) {
            var part = parts[j].trim();
            if (part.length > 0)
                parsed.push(part);
        }
        return parsed;
    }
    if (typeof value.length === "number") {
        var list = [];
        for (var i = 0; i < value.length; ++i) {
            var item = value[i];
            if (item === undefined || item === null)
                continue;
            var label = String(item).trim();
            if (label.length > 0)
                list.push(label);
        }
        return list;
    }
    return [];
}

function sameKeys(first, second) {
    if (first.length !== second.length)
        return false;
    for (var i = 0; i < first.length; ++i) {
        if (first[i].toLowerCase() !== second[i].toLowerCase())
            return false;
    }
    return true;
}

function isModifier(label) {
    return ModifierLabels[String(label).trim().toLowerCase()] === true;
}

function validPasteLast(pasteLast, dictate, heyKivi) {
    var keys = normalizeKeycaps(pasteLast);
    if (keys.length < 2)
        return false;
    for (var i = 0; i < keys.length - 1; ++i) {
        if (!isModifier(keys[i]))
            return false;
    }
    if (isModifier(keys[keys.length - 1]))
        return false;
    if (String(keys[keys.length - 1]).trim().toLowerCase() === "f12")
        return false;
    if (sameKeys(keys, dictate) || (heyKivi.length > 0 && sameKeys(keys, heyKivi)))
        return false;
    return true;
}

function row(id, title, keys, note) {
    return {
        id: id,
        title: title,
        keys: keys.slice(),
        note: note === undefined ? null : note
    };
}

function group(id, title, rows) {
    return { id: id, title: title, rows: rows };
}

function groups(bindings, capabilities) {
    var source = bindings || {};
    var caps = capabilities || {};
    var dictate = normalizeKeycaps(source.dictate);
    var heyKivi = normalizeKeycaps(source.heyKivi);
    var holdable = source.holdable !== false;
    var escCancels = source.escCancels === true;
    var pasteLast = normalizeKeycaps(source.pasteLast);
    var sidebarCount = Number(source.sidebarSectionCount);
    if (!isFinite(sidebarCount) || sidebarCount < 0)
        sidebarCount = 0;
    var pageCount = Math.min(Math.floor(sidebarCount), 9);

    var talkingRows = [];
    if (dictate.length > 0) {
        talkingRows.push(row("dictate", "Dictate", dictate,
                             holdable ? "hold, or tap to start and stop" : "tap to start and stop"));
    }
    if (heyKivi.length > 0) {
        talkingRows.push(row("heyKivi", "Hey Kivi and voice edit", heyKivi,
                             heyKivi.length > 1 ? "together" : null));
    }
    if (escCancels)
        talkingRows.push(row("cancelTake", "Cancel a take", ["Esc"]));
    if (validPasteLast(source.pasteLast, dictate, heyKivi))
        talkingRows.push(row("pasteLast", "Paste your last take", pasteLast));

    var kiviRows = [];
    if (caps.goToPage === true && pageCount > 0)
        kiviRows.push(row("goToPage", "Go to a page", ["Ctrl", "1–" + pageCount], "in sidebar order"));
    if (caps.settings === true)
        kiviRows.push(row("settings", "Settings", ["Ctrl", ","]));
    if (caps.toggleSidebar === true)
        kiviRows.push(row("toggleSidebar", "Show or hide the sidebar", ["Ctrl", "\\"]));
    if (caps.help === true)
        kiviRows.push(row("help", "Help", ["Ctrl", "?"]));
    if (caps.thisList === true)
        kiviRows.push(row("thisList", "This list", ["Ctrl", "/"]));

    var historyRows = [];
    if (caps.historySearch === true)
        historyRows.push(row("search", "Search", ["Ctrl", "F"]));
    if (caps.historyMove === true)
        historyRows.push(row("moveBetweenTakes", "Move between takes", ["↑", "↓"]));
    if (caps.historyOpenClose === true)
        historyRows.push(row("openOrCloseTake", "Open or close a take", ["Space"]));
    if (caps.historyCopy === true)
        historyRows.push(row("copyTake", "Copy the take", ["Enter"], "or Ctrl+C"));
    if (caps.historyOriginalFinal === true)
        historyRows.push(row("originalOrFinalText", "Original or final text", ["←", "→"], "in an open take"));
    if (caps.historyDelete === true)
        historyRows.push(row("deleteTake", "Delete the take", ["Ctrl", "Backspace"]));
    if (caps.historyUndoDelete === true)
        historyRows.push(row("undoDelete", "Undo a delete", ["Ctrl", "Z"]));

    var shortcutRows = [];
    if (caps.shortcutsNew === true)
        shortcutRows.push(row("newShortcut", "New shortcut", ["Ctrl", "N"]));
    if (caps.shortcutsSave === true)
        shortcutRows.push(row("saveShortcut", "Save", ["Ctrl", "Enter"]));
    if (caps.shortcutsDelete === true)
        shortcutRows.push(row("deleteShortcut", "Delete the shortcut", ["Ctrl", "Backspace"], "Ctrl+Z undoes it"));

    var first = [];
    if (talkingRows.length > 0)
        first.push(group("talking", TalkingTitle, talkingRows));
    if (kiviRows.length > 0)
        first.push(group("kivi", KiviTitle, kiviRows));

    var second = [];
    if (historyRows.length > 0)
        second.push(group("history", HistoryTitle, historyRows));
    if (shortcutRows.length > 0)
        second.push(group("shortcuts", ShortcutsTitle, shortcutRows));

    var columns = [];
    if (first.length > 0)
        columns.push(first);
    if (second.length > 0)
        columns.push(second);
    return columns;
}

function spokenName(item) {
    var name = item.title + ", " + item.keys.join(" ");
    if (item.note !== null && item.note !== undefined && item.note !== "")
        name += ", " + item.note;
    return name;
}
