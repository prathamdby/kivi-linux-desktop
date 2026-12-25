.pragma library

var TabKeys = ["dictate", "edit", "hey"];
var TabLabels = ["Dictate", "Voice edit", "Hey Kivi"];

// A logo or the word Win must not reach the screen. The chord itself comes
// from the shared source; this only rewrites those labels.
function linuxLabel(label) {
    return String(label).replace(/⊞\s*/g, "").replace(/\bWin\b/g, "Super");
}

function normalizeKeys(value) {
    if (!Array.isArray(value))
        return [];
    var keys = [];
    for (var i = 0; i < value.length; ++i) {
        var label = linuxLabel(value[i]).trim();
        if (label.length > 0)
            keys.push(label);
    }
    return keys;
}

// Missing keycaps stay empty. The screen fills them from the shared chord
// source before calling this, so this file never invents a shortcut.
function resolveKeys(kiviKeycaps, heyKiviKeycaps, holdable, escCancels) {
    return {
        kivi: normalizeKeys(kiviKeycaps),
        heyKivi: normalizeKeys(heyKiviKeycaps),
        holdable: holdable !== false,
        escCancels: escCancels !== false
    };
}

function keysText(keys) {
    return keys.join(" + ");
}

function stepText(step) {
    if (step.keys && step.keys.length > 0)
        return step.lead + " " + keysText(step.keys) + " " + step.tail;
    return step.lead + " " + step.tail;
}

function spoken(text) {
    return linuxLabel(text);
}

function stepAccessibleName(index, step) {
    return (index + 1) + ". " + spoken(stepText(step));
}

function pressStep(keys, after) {
    if (keys.heyKivi.length !== 0)
        return { lead: "Press", keys: keys.heyKivi.slice(), tail: after };
    return { lead: "Turn on", keys: null, tail: "the Hey Kivi key in Settings first." };
}

function finishStep(keys) {
    return {
        lead: "Tap",
        keys: keys.heyKivi.length > 0 ? keys.heyKivi.slice() : keys.kivi.slice(),
        tail: "to finish."
    };
}

function script(tab, keys) {
    if (tab === "dictate") {
        var steps = keys.holdable
                ? [
                    { lead: "Hold", keys: keys.kivi.slice(), tail: "and talk." },
                    { lead: "Let go", keys: null, tail: "and Kivi types it where your cursor is." }
                ]
                : [
                    { lead: "Tap", keys: keys.kivi.slice(), tail: "and talk." },
                    { lead: "Tap", keys: keys.kivi.slice(), tail: "again, and Kivi types it where your cursor is." }
                ];
        return {
            app: "Slack",
            icon: "slack",
            steps: steps,
            before: "",
            say: "Hey team, the build is on QA. I'll share the link by five.",
            after: "Hey team, the build is on QA. I'll share the link by 5."
        };
    }
    if (tab === "edit") {
        return {
            app: "Outlook",
            icon: "outlook",
            steps: [
                { lead: "Select", keys: null, tail: "the words to change." },
                pressStep(keys, "together."),
                { lead: "Say", keys: null, tail: "the change." },
                finishStep(keys)
            ],
            before: "hey can u send me the deck by tmrw? thx",
            say: "Make that sound a little warmer",
            after: "Hi Ananya, could you send me the deck by tomorrow? Thanks so much!"
        };
    }
    return {
        app: "Outlook",
        icon: "outlook",
        steps: [
            { lead: "Click", keys: null, tail: "where the words should go." },
            pressStep(keys, "with nothing selected."),
            { lead: "Say", keys: null, tail: "what you want." },
            finishStep(keys)
        ],
        before: "",
        say: "Email Maya for design feedback by Thursday. We start building on Monday.",
        after: "Hi Maya,\n\nCould you share your feedback on the designs by Thursday? We start building on Monday.\n\nThanks,\nPranav"
    };
}

function tip(tab, keys) {
    if (tab === "dictate") {
        var escRun = keys.escCancels
                ? [
                    { words: " To throw a take away, press ", keys: null },
                    { words: null, keys: ["esc"] },
                    { words: ".", keys: null }
                ]
                : [];
        if (keys.holdable) {
            var runs = [
                { words: "Or tap ", keys: null },
                { words: null, keys: keys.kivi.slice() },
                { words: " to start, then tap it again to stop.", keys: null }
            ];
            for (var i = 0; i < escRun.length; ++i)
                runs.push(escRun[i]);
            return runs;
        }
        if (!keys.escCancels)
            return [];
        return [
            { words: "To throw a take away, press ", keys: null },
            { words: null, keys: ["esc"] },
            { words: ".", keys: null }
        ];
    }
    if (tab === "edit") {
        return [{
            words: "With nothing selected, it changes the last thing Kivi typed for you in the past 15 minutes.",
            keys: null
        }];
    }
    return [{
        words: "Ask it anything. If Kivi typed here in the last 15 minutes, it edits that instead.",
        keys: null
    }];
}

function tipText(tab, keys) {
    var runs = tip(tab, keys);
    var out = "";
    for (var i = 0; i < runs.length; ++i) {
        if (runs[i].keys && runs[i].keys.length > 0)
            out += keysText(runs[i].keys);
        else if (runs[i].words !== null && runs[i].words !== undefined)
            out += runs[i].words;
    }
    return out;
}

function demoKeys(tab, keys, currentScript, step) {
    if (step >= 0 && step < currentScript.steps.length) {
        var stepKeys = currentScript.steps[step].keys;
        if (stepKeys && stepKeys.length > 0)
            return stepKeys.slice();
    }
    if (tab !== "dictate" && keys.heyKivi.length !== 0)
        return keys.heyKivi.slice();
    return keys.kivi.slice();
}

function pushWords(tokens, text, bold) {
    var chunks = text.match(/\S+\s*|\s+/g);
    if (!chunks)
        return;
    for (var i = 0; i < chunks.length; ++i) {
        tokens.push({ kind: "text", text: chunks[i], bold: bold === true });
    }
}

function stepTokens(step) {
    var tokens = [];
    pushWords(tokens, step.lead, true);
    if (step.keys && step.keys.length > 0) {
        pushWords(tokens, " ", false);
        for (var i = 0; i < step.keys.length; ++i) {
            if (i > 0)
                pushWords(tokens, " + ", false);
            tokens.push({ kind: "key", label: step.keys[i], bold: false, text: null });
        }
        pushWords(tokens, " " + step.tail, false);
    } else {
        pushWords(tokens, " " + step.tail, false);
    }
    return tokens;
}

function tipTokens(tab, keys) {
    var runs = tip(tab, keys);
    var tokens = [];
    for (var i = 0; i < runs.length; ++i) {
        var run = runs[i];
        if (run.keys && run.keys.length > 0) {
            for (var j = 0; j < run.keys.length; ++j) {
                if (j > 0)
                    pushWords(tokens, " + ", false);
                tokens.push({ kind: "key", label: run.keys[j], bold: false, text: null });
            }
        } else if (run.words !== null && run.words !== undefined) {
            pushWords(tokens, run.words, false);
        }
    }
    return tokens;
}

function tokensText(tokens) {
    var out = "";
    for (var i = 0; i < tokens.length; ++i)
        out += tokens[i].kind === "key" ? tokens[i].label : tokens[i].text;
    return out;
}
