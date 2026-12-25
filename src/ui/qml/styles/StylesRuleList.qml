import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import ".."

Item {
    id: root
    objectName: "stylesRuleList"
    implicitWidth: 640
    implicitHeight: Math.max(1, column.implicitHeight)

    property var rules: []
    property var suggestions: null
    property string scope: "persona"
    property string voice: ""
    property string label: ""
    property string info: ""
    property string suggestLabel: ""
    property int suggestLimit: -2
    property string newRulePlaceholder: ""
    property string appName: "this app"
    property string placeName: ""
    property int ruleLimit: 6
    property int characterLimit: 750
    property bool readable: true
    property bool canWrite: true
    property bool saving: false
    property string addingSuggestionId: ""
    property bool savedAsTyped: false
    property bool compileFallback: false
    property string errorKind: ""
    property string serviceMessage: ""
    property string causeKind: ""
    property string listMessage: ""
    property var unsafeParts: []
    property var notRuleParts: []
    property string refusal: ""
    property bool canToggleInherited: true

    signal add(string text, string ruleId, string suggestionId)
    signal remove(string ruleId)
    signal toggle(string ruleId, bool enabled)
    signal accept(string suggestionId, string text)

    property bool draftOpen: false
    property string draftRuleId: ""
    property string draftText: ""
    property string confirmingId: ""
    property bool deletedElsewhere: false
    property bool advancedOpen: false
    property bool marksStale: false

    readonly property int ruleCount: listedCount()
    readonly property bool atLimit: ruleCount >= ruleLimit
    readonly property bool addEnabled: readable && canWrite && !saving && !atLimit
            && !(draftOpen && draftRuleId.length === 0)
    readonly property string addToolTip: atLimit ? phrases.tooManyMessage() : ""
    readonly property string countText: "(" + ruleCount + "/" + ruleLimit + ")"
    readonly property string countAccessible: ruleCount + " of " + ruleLimit + " rules"
    readonly property string resolvedLabel: label.length > 0 ? label
            : (scope === "global" ? "Global custom rules" : "Custom rules")
    readonly property string resolvedInfo: info.length > 0 ? info : defaultInfo()
    readonly property string resolvedSuggestLabel: suggestLabel.length > 0 ? suggestLabel
            : (scope === "global" ? "Suggested custom rules" : "Suggested rules")
    readonly property var shownRules: ownRuleList()
    readonly property var shownSuggestions: offeredSuggestions()
    readonly property var shownInherited: inheritedRuleList()
    readonly property bool suggestionsEnabled: readable && canWrite && !saving && !draftOpen
            && !atLimit && addingSuggestionId.length === 0
    readonly property bool draftTooLong: draftOpen && isRuleTooLong(
            draftText.trim(), draftRuleId.length > 0 ? originalText(draftRuleId) : null)
    readonly property bool saveEnabled: draftOpen && readable && canWrite && !saving
            && draftText.trim().length > 0 && !draftTooLong
            && draftText.trim() !== (draftRuleId.length > 0 ? originalText(draftRuleId) : "")
    readonly property string editorMessage: editorLine()
    readonly property string marksHelp: activeMarks().help
    readonly property var markRanges: activeMarks().ranges

    onErrorKindChanged: marksStale = false
    onUnsafePartsChanged: marksStale = false
    onNotRulePartsChanged: marksStale = false
    onRefusalChanged: marksStale = false
    readonly property string changedElsewhere: changedElsewhereText()

    function builtInCatalog() {
        return {
            "global": [
                {
                    "id": "card_31",
                    "name": "Fix my grammar",
                    "shortName": "Fix my grammar",
                    "text": "Correct my English grammar only. Preserve meaning, uncertainty, questions, tone, language "
                        + "mix and formatting. Keep names, technical terms, code, paths, exact quotes and spelling "
                        + "style unchanged. Do not paraphrase.",
                    "before": "I has sent the files yesterday, did you got them?",
                    "after": "I sent the files yesterday. Did you get them?",
                    "beforeChanged": [
                        "has sent",
                        ", did",
                        "got"
                    ],
                    "afterChanged": [
                        "sent",
                        ". Did",
                        "get"
                    ]
                },
                {
                    "id": "card_30",
                    "name": "Use inclusive pronouns",
                    "shortName": "Use inclusive pronouns",
                    "text": "When I refer to someone whose gender I haven't said (like the user, a candidate, the "
                        + "customer, someone), use they/them instead of he/him or she/her. Keep he/she for named "
                        + "people and anyone whose gender I stated.",
                    "before": "If a customer calls, ask him for the order ID",
                    "after": "If a customer calls, ask them for the order ID",
                    "beforeChanged": [
                        "him"
                    ],
                    "afterChanged": [
                        "them"
                    ]
                },
                {
                    "id": "card_02",
                    "name": "Remove em dashes from my writing",
                    "shortName": "No em dashes",
                    "text": "Replace em dashes with commas, full stops or parentheses. Otherwise keep the words and "
                        + "their order. Leave literal quotations, code and ordinary hyphens unchanged.",
                    "before": "The build passed — finally — so we can ship.",
                    "after": "The build passed, finally, so we can ship.",
                    "beforeChanged": [
                        "— finally —"
                    ],
                    "afterChanged": [
                        ", finally,"
                    ]
                },
                {
                    "id": "card_01",
                    "name": "Use a fixed date and time format (10 October 2026, 8:00 PM)",
                    "shortName": "Fixed dates and times",
                    "text": "Use dates like 13 October 2026 and times like 8:00 PM, using only supplied parts. An "
                        + "unlabeled time such as eleven stays 11; add AM/PM only when that same time explicitly "
                        + "includes AM/PM, morning or evening. Keep relative dates and other numbers unchanged.",
                    "before": "Call on the 13th of October at eight pm",
                    "after": "Call on 13 October at 8:00 PM",
                    "beforeChanged": [
                        "the 13th of October at eight pm"
                    ],
                    "afterChanged": [
                        "13 October at 8:00 PM"
                    ]
                }
            ],
            "developer": [
                {
                    "id": "card_06",
                    "name": "Format change requests as target, before and after",
                    "shortName": "Target, before, after",
                    "text": "Format ONLY requests with both old and new values as Target: [object], Before: [old], "
                        + "After: [new], on separate lines. With a missing value, keep prose even if it starts Change "
                        + "or Replace: “Change the label to Next” stays “Change the label to Next.” Reports (“was 5, "
                        + "now 10”) and questions stay prose. Preserve exact values, scope, timing and all "
                        + "restrictions.",
                    "before": "Change the button colour from grey to green",
                    "after": "Target: button colour\nBefore: grey\nAfter: green",
                    "beforeChanged": [],
                    "afterChanged": [
                        "Target:",
                        "Before:",
                        "After:"
                    ]
                },
                {
                    "id": "card_08",
                    "name": "Group tasks by agent",
                    "shortName": "Group by agent",
                    "text": "Group tasks by the explicitly named agent, with one named block per agent or shared "
                        + "group. Gather their tasks without changing owners, deadlines, conditions or words like "
                        + "could and maybe. Keep shared work together. If owners are unclear or tasks are only "
                        + "tentative, leave the prose alone.",
                    "before": "Claude, fix the test. Codex, update the docs. Claude, bump the version.",
                    "after": "Claude: fix the test, bump the version.\nCodex: update the docs.",
                    "beforeChanged": [],
                    "afterChanged": [
                        "Claude:",
                        "Codex:"
                    ]
                },
                {
                    "id": "card_07",
                    "name": "State my decision before my explanation",
                    "shortName": "Decision first",
                    "text": "Put my stated decision first, with its full condition, then its reasons. Move the "
                        + "existing sentences without rewriting them. Keep questions as questions; if there is no "
                        + "decision, leave the message alone.",
                    "before": "The API is flaky and we’re short on time, so let’s ship without it.",
                    "after": "Let’s ship without it. The API is flaky and we’re short on time.",
                    "beforeChanged": [
                        "so let’s ship without it"
                    ],
                    "afterChanged": [
                        "Let’s ship without it."
                    ]
                },
                {
                    "id": "card_11",
                    "name": "Recognise technical jargon like Git, npm and Claude Code",
                    "shortName": "Tech words spelt right",
                    "text": "Use the standard spellings for code words and developer tools I clearly mean, such as "
                        + "Git, npm, Claude Code and Codex. If a word could be something else, keep it as I said it. "
                        + "Preserve identifiers and spellings shown on screen.",
                    "before": "Push it to get hub and run n p m install",
                    "after": "Push it to GitHub and run npm install",
                    "beforeChanged": [
                        "get hub",
                        "n p m"
                    ],
                    "afterChanged": [
                        "GitHub",
                        "npm"
                    ]
                }
            ],
            "work": [
                {
                    "id": "card_13",
                    "name": "Make my requests more direct",
                    "shortName": "Direct requests",
                    "text": "- Change only requests addressed to “you” into polite direct asks: “I was wondering if "
                        + "you could send it” → “Please send it.”\n- Leave statements about someone else, tentative "
                        + "suggestions and availability questions unchanged. Preserve all conditions.",
                    "before": "I was wondering if you could send the deck",
                    "after": "Please send the deck.",
                    "beforeChanged": [
                        "I was wondering if you could"
                    ],
                    "afterChanged": [
                        "Please"
                    ]
                },
                {
                    "id": "card_12",
                    "name": "Less softening",
                    "shortName": "Less softening",
                    "text": "Remove only empty lead-ins, such as “I just wanted to ask” or “I wanted to mention”. Keep "
                        + "the rest of the message as it is, including uncertainty and questions. Never round, "
                        + "reconcile or drop numbers, even when a later number is approximate. Without an empty "
                        + "lead-in, make no additional edits.",
                    "before": "I just wanted to ask, is the review done?",
                    "after": "Is the review done?",
                    "beforeChanged": [
                        "I just wanted to ask,"
                    ],
                    "afterChanged": []
                },
                {
                    "id": "card_17",
                    "name": "Group tasks and messages by person",
                    "shortName": "Group by person",
                    "text": "Group clear assignments by their explicitly named recipient, with one paragraph per "
                        + "person or shared group. Move whole task sentences and keep them separate, preserving "
                        + "owners, deadlines and conditions. Keep Everyone when spoken; do not assign unclear Both or "
                        + "They to anyone. Leave reports and tentative suggestions unchanged.",
                    "before": "Priya, send the deck. Arjun, book the room. Priya, invite Sam too.",
                    "after": "Priya, send the deck. Priya, invite Sam too.\nArjun, book the room.",
                    "beforeChanged": [],
                    "afterChanged": []
                }
            ],
            "personal": [
                {
                    "id": "card_20",
                    "name": "Spell reactions expressively (yesss, awww)",
                    "shortName": "Expressive reactions",
                    "text": "- Stretch a reaction only for clear celebration or affection: “Yes! We won!” → “Yesss! We "
                        + "won!”, “Aww, adorable!” → “Awww, adorable!”\n- Leave routine confirmations, scheduling, "
                        + "health and serious messages unchanged. “Yes, the appointment is at six” stays ordinary. "
                        + "Keep oh and no unchanged.",
                    "before": "Yes! We won!",
                    "after": "Yesss! We won!",
                    "beforeChanged": [
                        "Yes!"
                    ],
                    "afterChanged": [
                        "Yesss!"
                    ]
                },
                {
                    "id": "card_18",
                    "name": "Use common slang",
                    "shortName": "Common slang",
                    "text": "- Keep serious/sensitive messages, quotes and titles unchanged.\n- In friendly chat, "
                        + "shorten only ONE phrase: by the way → BTW, not gonna lie → NGL, existing laughter → lol.\n- "
                        + "“By the way, not gonna lie, that was fun” → “BTW, not gonna lie, that was fun”. Add no "
                        + "laughter.",
                    "before": "By the way, that was fun",
                    "after": "BTW, that was fun",
                    "beforeChanged": [
                        "By the way"
                    ],
                    "afterChanged": [
                        "BTW"
                    ]
                },
                {
                    "id": "card_22",
                    "name": "Use my emojis",
                    "shortName": "My emojis",
                    "text": "Add at most one emoji for an explicitly expressed feeling: laughing 😂, warm thanks 🫶, "
                        + "affection ❤️, excitement 🤩, celebration 🎉, relief 😮‍💨. "
                        + "Use 😅, 🥲, 🫠 and 🤦 only when I explicitly request that emoji. Add none to "
                        + "neutral questions, routine updates, anger, "
                        + "serious news or instructions about writing a message. Keep my words and existing emojis.",
                    "before": "Thank you so much for the flowers",
                    "after": "Thank you so much for the flowers 🫶",
                    "beforeChanged": [],
                    "afterChanged": [
                        "🫶"
                    ]
                }
            ],
            "email": [
                {
                    "id": "card_23",
                    "name": "Number my questions",
                    "shortName": "Numbered questions",
                    "text": "- When an email asks at least two independent questions, number them so the recipient can "
                        + "answer point by point.\n- Keep a dependent follow-up or condition with its main question. A "
                        + "question with alternatives is one item, not several.\n- Preserve greeting, context and "
                        + "sign-off. Do not invent questions or number statements and single connected questions.",
                    "before": "Can you share the budget? And when is the launch?",
                    "after": "1. Can you share the budget?\n2. When is the launch?",
                    "beforeChanged": [],
                    "afterChanged": [
                        "1.",
                        "2."
                    ]
                },
                {
                    "id": "card_25",
                    "name": "Group by topic",
                    "shortName": "Group by topic",
                    "text": "Group interleaved email topics under short plain-text headings, in order of first "
                        + "mention. Put each topic’s facts and requests together once, even across sentence "
                        + "boundaries. Preserve details, conditions, greetings and sign-offs. Leave one-topic emails "
                        + "alone.",
                    "before": "The venue is booked. Send the slides. The venue needs a deposit.",
                    "after": "Venue\nThe venue is booked. The venue needs a deposit.\n\nSlides\nSend the slides.",
                    "beforeChanged": [],
                    "afterChanged": [
                        "Venue",
                        "Slides"
                    ]
                },
                {
                    "id": "card_27",
                    "name": "Attachment guide",
                    "shortName": "Attachment list",
                    "text": "For two or more files, make a Files: bullet list. Copy each purpose word for word, "
                        + "especially “only for comparison” and “only for your records”. Keep names, versions and "
                        + "sending plans. Explicitly retain whether files are attached, not attached or will be sent "
                        + "later; add no status that was not stated.",
                    "before": "I’ve attached the contract, and the old invoice only for your records",
                    "after": "Files:\n- Contract\n- Old invoice, only for your records",
                    "beforeChanged": [],
                    "afterChanged": [
                        "Files:"
                    ]
                }
            ]
        }
    }
    function runeLength(text) {
        const value = String(text || "")
        let count = 0
        for (let i = 0; i < value.length; ++i) {
            const code = value.charCodeAt(i)
            if (code >= 0xD800 && code <= 0xDBFF && i + 1 < value.length) {
                const next = value.charCodeAt(i + 1)
                if (next >= 0xDC00 && next <= 0xDFFF) {
                    count++
                    i++
                    continue
                }
            }
            count++
        }
        return count
    }

    function isRuleTooLong(text, was) {
        const length = runeLength(text)
        if (length <= characterLimit)
            return false
        if (was !== undefined && was !== null)
            return length > runeLength(was)
        return true
    }

    function voiceTitle() {
        switch (voice) {
        case "personal": return "Personal messaging"
        case "work": return "Work messaging"
        case "email": return "Email"
        case "developer": return "Developer"
        default: return "Other apps"
        }
    }

    function appsPhrase() {
        if (voice === "developer")
            return "Developer apps"
        if (voice === "other" || voice.length === 0)
            return "all other apps"
        return voiceTitle().toLowerCase() + " apps"
    }

    function defaultInfo() {
        if (scope === "global")
            return "Custom rules that apply in every app on top of each style\u2019s own rules."
        const place = placeName.length > 0 ? placeName : (scope === "app" ? appName : appsPhrase())
        return "Specific instructions for Kivi\u2019s writing style in " + place
                + ".\nFor example, \u201cNever use exclamation marks.\u201d"
    }

    function placeholderFor(isNew) {
        if (!isNew)
            return "Rule"
        if (newRulePlaceholder.length > 0)
            return newRulePlaceholder
        if (scope === "global")
            return "e.g. never use exclamation marks"
        return "e.g. keep messages short, skip sign-offs"
    }

    function ownRuleList() {
        const source = rules || []
        const out = []
        for (let i = 0; i < source.length; ++i) {
            if (source[i] && !source[i].inherited)
                out.push(source[i])
        }
        return out
    }

    function listedCount() {
        return ownRuleList().length
    }

    function inheritedRuleList() {
        const source = rules || []
        const out = []
        for (let i = 0; i < source.length; ++i) {
            if (source[i] && source[i].inherited)
                out.push(source[i])
        }
        return out
    }

    function findRule(id) {
        const source = rules || []
        for (let i = 0; i < source.length; ++i) {
            if (source[i] && source[i].id === id)
                return source[i]
        }
        return null
    }

    function originalText(id) {
        const rule = findRule(id)
        return rule ? String(rule.text || "") : ""
    }

    function catalogVoice() {
        if (scope === "global")
            return "global"
        if (scope === "app")
            return ""
        return voice
    }

    function allSuggestions() {
        const data = builtInCatalog()
        const out = []
        const keys = ["global", "developer", "work", "personal", "email"]
        for (let k = 0; k < keys.length; ++k) {
            const group = data[keys[k]] || []
            for (let i = 0; i < group.length; ++i)
                out.push(group[i])
        }
        return out
    }

    function sourceFor(rule) {
        if (!rule)
            return null
        const id = rule.suggestionId || rule.suggestion_id || ""
        const all = allSuggestions()
        if (id.length > 0) {
            for (let i = 0; i < all.length; ++i) {
                if (all[i].id === id)
                    return all[i]
            }
        }
        const text = String(rule.text || "").trim()
        for (let i = 0; i < all.length; ++i) {
            if (String(all[i].text || "").trim() === text)
                return all[i]
        }
        return null
    }

    function displayTextFor(rule) {
        const source = sourceFor(rule)
        return source ? source.name : String(rule.text || "")
    }

    function keptSuggestionId(rule, editedText) {
        if (!rule)
            return ""
        const id = rule.suggestionId || rule.suggestion_id || ""
        if (!id)
            return ""
        const known = sourceFor({ suggestionId: id })
        const original = known ? String(known.text || "") : String(rule.text || "")
        if (original.trim() !== String(editedText || "").trim())
            return ""
        return id
    }

    function suggestionPool() {
        if (suggestions !== null && suggestions !== undefined)
            return suggestions
        const data = builtInCatalog()
        return data[catalogVoice()] || []
    }

    function resolvedSuggestLimit() {
        if (suggestLimit >= -1)
            return suggestLimit
        if (scope === "app")
            return 0
        if (scope === "global")
            return -1
        return 3
    }

    function isAdded(suggestion, listed) {
        for (let i = 0; i < listed.length; ++i) {
            const source = sourceFor(listed[i])
            if (source && source.id === suggestion.id)
                return true
        }
        return false
    }

    function offeredSuggestions() {
        const pool = suggestionPool()
        const listed = ownRuleList()
        const limit = resolvedSuggestLimit()
        const out = []
        for (let i = 0; i < pool.length; ++i) {
            if (isAdded(pool[i], listed))
                continue
            out.push(pool[i])
            if (limit >= 0 && out.length >= limit)
                break
        }
        return out
    }

    function warningCodeFor(rule) {
        if (!rule)
            return ""
        if (rule.notApplied || rule.applied === false)
            return "not_applied"
        let dropped = rule.dropped || []
        if (rule.origin === "legacy") {
            const text = String(rule.text || "")
            const kept = []
            for (let i = 0; i < dropped.length; ++i) {
                const piece = String((dropped[i] && dropped[i].text) || "")
                if (piece.length > 0 && text.toLowerCase().indexOf(piece.toLowerCase()) >= 0)
                    kept.push(dropped[i])
            }
            dropped = kept
        }
        if (!dropped.length)
            return ""
        const code = String((dropped[0].reason || dropped[0].reasonCode || "")).toLowerCase()
        if (code === "answer" || code === "internals" || code === "wrapper" || code === "abuse")
            return code
        return "dropped"
    }

    function warningTextFor(rule) {
        const code = warningCodeFor(rule)
        return code.length > 0 ? phrases.messageForWarning(code) : ""
    }

    function editorLine() {
        if (!draftOpen)
            return ""
        if (draftTooLong)
            return phrases.tooLongMessage()
        if (deletedElsewhere)
            return phrases.deletedElsewhereMessage()
        if (errorKind.length > 0)
            return phrases.messageForKind(errorKind)
        return ""
    }

    function wholeRule(text) {
        const value = String(text || "")
        let start = 0
        while (start < value.length && /\s/.test(value.charAt(start)))
            start++
        if (start === value.length)
            return null
        let end = value.length - 1
        while (end >= start && /\s/.test(value.charAt(end)))
            end--
        return { start: start, length: end + 1 - start, end: end + 1 }
    }

    function codePointAt(text, index) {
        const code = text.charCodeAt(index)
        if (code >= 0xD800 && code <= 0xDBFF && index + 1 < text.length) {
            const next = text.charCodeAt(index + 1)
            if (next >= 0xDC00 && next <= 0xDFFF)
                return { cp: (code - 0xD800) * 0x400 + (next - 0xDC00) + 0x10000, size: 2 }
        }
        return { cp: code, size: 1 }
    }

    function lastCodePoint(text) {
        if (!text || text.length === 0)
            return 0
        let index = text.length - 1
        const code = text.charCodeAt(index)
        if (code >= 0xDC00 && code <= 0xDFFF && index > 0) {
            const prev = text.charCodeAt(index - 1)
            if (prev >= 0xD800 && prev <= 0xDBFF)
                return codePointAt(text, index - 1).cp
        }
        return code
    }

    function isWordRune(cp) {
        if ((cp >= 48 && cp <= 57) || (cp >= 65 && cp <= 90) || (cp >= 97 && cp <= 122))
            return true
        if (cp < 128)
            return false
        return /\p{L}|\p{N}|\p{M}/u.test(String.fromCodePoint(cp))
    }

    function isPunctuation(cp) {
        if ((cp >= 33 && cp <= 47) || (cp >= 58 && cp <= 64) || (cp >= 91 && cp <= 96) || (cp >= 123 && cp <= 126))
            return true
        if (cp < 128)
            return false
        return /\p{P}/u.test(String.fromCodePoint(cp))
    }

    function isSpaceCp(cp) {
        return cp === 9 || cp === 10 || cp === 11 || cp === 12 || cp === 13 || cp === 32 || cp === 0xA0
                || cp === 0x1680 || (cp >= 0x2000 && cp <= 0x200A) || cp === 0x2028 || cp === 0x2029
                || cp === 0x202F || cp === 0x205F || cp === 0x3000
    }

    function wordRuneAt(text, index) {
        if (index < 0 || index >= text.length)
            return false
        return isWordRune(codePointAt(text, index).cp)
    }

    function wordRuneBefore(text, index) {
        if (index <= 0)
            return false
        let at = index - 1
        const code = text.charCodeAt(at)
        if (code >= 0xDC00 && code <= 0xDFFF && at > 0) {
            const prev = text.charCodeAt(at - 1)
            if (prev >= 0xD800 && prev <= 0xDBFF)
                at -= 1
        }
        return isWordRune(codePointAt(text, at).cp)
    }

    function fold(value) {
        return String(value || "").toLowerCase()
    }

    function findToken(text, token, from) {
        const want = fold(token)
        const last = text.length - token.length
        for (let i = from; i <= last; ++i) {
            if (fold(text.slice(i, i + token.length)) === want)
                return i
        }
        return -1
    }

    function matchTokens(text, tokens, start) {
        let cursor = start + tokens[0].length
        for (let i = 1; i < tokens.length; ++i) {
            if (cursor >= text.length || !isSpaceCp(text.charCodeAt(cursor)))
                return -1
            while (cursor < text.length && isSpaceCp(text.charCodeAt(cursor)))
                cursor++
            if (cursor + tokens[i].length > text.length)
                return -1
            if (fold(text.slice(cursor, cursor + tokens[i].length)) !== fold(tokens[i]))
                return -1
            cursor += tokens[i].length
        }
        return cursor
    }

    function allMatches(part, text) {
        const tokens = String(part).split(/\s+/).filter(function(token) { return token.length > 0 })
        if (tokens.length === 0 || text.length === 0)
            return []
        const firstWord = isWordRune(codePointAt(part, 0).cp)
        const lastWord = isWordRune(lastCodePoint(part))
        const out = []
        let from = 0
        while (from < text.length) {
            const at = findToken(text, tokens[0], from)
            if (at < 0)
                break
            const end = firstWord && wordRuneBefore(text, at) ? -1 : matchTokens(text, tokens, at)
            if (end > at && !(lastWord && wordRuneAt(text, end))) {
                out.push({ start: at, length: end - at, end: end })
                from = end
            } else {
                from = at + 1
            }
        }
        return out
    }

    function trimSpaceAndPunctuation(value) {
        let start = 0
        let end = value.length
        while (start < end) {
            const point = codePointAt(value, start)
            if (!isSpaceCp(point.cp) && !isPunctuation(point.cp))
                break
            start += point.size
        }
        while (end > start) {
            let index = end - 1
            const code = value.charCodeAt(index)
            if (code >= 0xDC00 && code <= 0xDFFF && index > start) {
                const prev = value.charCodeAt(index - 1)
                if (prev >= 0xD800 && prev <= 0xDBFF)
                    index -= 1
            }
            const point = codePointAt(value, index)
            if (!isSpaceCp(point.cp) && !isPunctuation(point.cp))
                break
            end = index
        }
        return value.slice(start, end)
    }

    function rangesOf(part, text) {
        const needle = String(part || "").trim()
        const value = String(text || "")
        if (needle.length === 0 || value.length === 0)
            return []
        const found = allMatches(needle, value)
        if (found.length > 0)
            return found
        const trimmed = trimSpaceAndPunctuation(needle)
        if (trimmed.length === 0 || trimmed === needle)
            return []
        return allMatches(trimmed, value)
    }

    function rangesFromParts(parts, text) {
        const found = []
        const list = parts || []
        for (let i = 0; i < list.length; ++i) {
            const part = list[i]
            if (!part)
                continue
            if (typeof part.start === "number") {
                const length = part.length || 0
                if (length > 0 && part.start >= 0 && part.start + length <= text.length)
                    found.push({ start: part.start, length: length, end: part.start + length })
                continue
            }
            const matches = rangesOf(part.text || part.Text || "", text)
            for (let j = 0; j < matches.length; ++j)
                found.push(matches[j])
        }
        if (found.length > 0)
            return found
        if (!list.length)
            return []
        const whole = wholeRule(text)
        return whole ? [whole] : []
    }

    function filterRanges(ranges, text) {
        const out = []
        const list = ranges || []
        for (let i = 0; i < list.length; ++i) {
            const range = list[i]
            if (!range)
                continue
            const length = range.length || 0
            const start = range.start || 0
            if (length > 0 && start >= 0 && start + length <= text.length)
                out.push({ start: start, length: length, end: start + length })
        }
        return out
    }

    function subtractRanges(cut, ranges, text) {
        let source = filterRanges(ranges, text)
        const holes = filterRanges(cut, text)
        for (let h = 0; h < holes.length; ++h) {
            const hole = holes[h]
            const next = []
            for (let p = 0; p < source.length; ++p) {
                const piece = source[p]
                if (Math.min(piece.end, hole.end) - Math.max(piece.start, hole.start) <= 0) {
                    next.push(piece)
                    continue
                }
                if (hole.start > piece.start)
                    next.push({ start: piece.start, length: hole.start - piece.start, end: hole.start })
                if (piece.end > hole.end)
                    next.push({ start: hole.end, length: piece.end - hole.end, end: piece.end })
            }
            source = next
        }
        const out = []
        for (let i = 0; i < source.length; ++i) {
            const piece = source[i]
            if (piece.start < 0 || piece.end > text.length)
                continue
            const inner = wholeRule(text.slice(piece.start, piece.end))
            if (!inner)
                continue
            out.push({
                start: piece.start + inner.start,
                length: inner.length,
                end: piece.start + inner.start + inner.length
            })
        }
        out.sort(function(a, b) { return a.start - b.start || a.length - b.length })
        return out
    }

    function accessibilityHelp(text, unsafeRanges, notRuleRanges) {
        const value = String(text || "")
        const unsafe = filterRanges(unsafeRanges, value)
        const caution = subtractRanges(unsafe, notRuleRanges, value)
        function quoted(list) {
            const bits = []
            for (let i = 0; i < list.length; ++i)
                bits.push("\"" + value.slice(list[i].start, list[i].end) + "\"")
            return bits.join(", ")
        }
        const lines = []
        if (unsafe.length > 0)
            lines.push("Kivi can't use " + quoted(unsafe) + ".")
        if (caution.length > 0)
            lines.push("Not a rule: " + quoted(caution) + ".")
        return lines.join(" ")
    }

    function rangeModels(ranges, unsafe) {
        const out = []
        for (let i = 0; i < ranges.length; ++i)
            out.push({
                start: ranges[i].start,
                end: ranges[i].end,
                length: ranges[i].length,
                unsafe: unsafe
            })
        return out
    }

    function activeMarks() {
        if (!draftOpen || marksStale)
            return { help: "", ranges: [] }
        const text = draftText
        let kind = refusal
        if (kind.length === 0) {
            if (errorKind === "rule_unsafe"
                    || (errorKind === "rule_not_a_rule" && unsafeParts && unsafeParts.length > 0))
                kind = "unsafe"
            else if (errorKind === "rule_not_a_rule")
                kind = "not_a_rule"
        }
        if (kind === "unsafe") {
            const unsafe = rangesFromParts(unsafeParts, text)
            return { help: accessibilityHelp(text, unsafe, []), ranges: rangeModels(unsafe, true) }
        }
        if (kind === "not_a_rule") {
            const caution = rangesFromParts(notRuleParts, text)
            return { help: accessibilityHelp(text, [], caution), ranges: rangeModels(caution, false) }
        }
        return { help: "", ranges: [] }
    }

    function changedElsewhereText() {
        if (!draftOpen || draftRuleId.length === 0)
            return ""
        const rule = findRule(draftRuleId)
        return rule && rule.changedElsewhere ? String(rule.changedElsewhere) : ""
    }

    function closeDraft() {
        draftOpen = false
        draftRuleId = ""
        draftText = ""
        deletedElsewhere = false
    }

    function beginAdd() {
        if (!addEnabled)
            return
        confirmingId = ""
        deletedElsewhere = false
        marksStale = false
        draftRuleId = ""
        draftText = ""
        draftOpen = true
    }

    function beginEdit(id) {
        const rule = findRule(id)
        if (!rule || saving || !canWrite || !readable)
            return
        confirmingId = ""
        deletedElsewhere = false
        marksStale = false
        draftRuleId = id
        draftText = String(rule.text || "")
        draftOpen = true
    }

    function commitDraft() {
        if (!saveEnabled)
            return false
        const text = draftText.trim()
        if (draftRuleId.length === 0) {
            const listed = ownRuleList()
            for (let i = 0; i < listed.length; ++i) {
                if (String(listed[i].text || "").trim() === text) {
                    closeDraft()
                    return true
                }
            }
            add(text, "", "")
            closeDraft()
            return true
        }
        const rule = findRule(draftRuleId)
        if (!rule) {
            deletedElsewhere = true
            draftRuleId = ""
            return false
        }
        const kept = keptSuggestionId(rule, text)
        add(text, rule.id, kept)
        closeDraft()
        return true
    }

    function askDelete(id) {
        if (saving || !canWrite || !readable)
            return
        closeDraft()
        confirmingId = id
    }

    function commitDelete(id) {
        if (saving)
            return
        remove(id)
        if (confirmingId === id)
            confirmingId = ""
    }

    function acceptSuggestion(suggestion) {
        if (!suggestionsEnabled || !suggestion)
            return
        if (isAdded(suggestion, ownRuleList()))
            return
        confirmingId = ""
        accept(suggestion.id, suggestion.text || "")
    }

    function inheritedGroups() {
        const style = []
        const global = []
        const listed = shownInherited
        for (let i = 0; i < listed.length; ++i) {
            if (listed[i].source === "global")
                global.push(listed[i])
            else
                style.push(listed[i])
        }
        const groups = []
        if (style.length > 0)
            groups.push({ key: "style", title: "From " + voiceTitle(), rules: style })
        if (global.length > 0)
            groups.push({ key: "global", title: "From global rules", rules: global })
        return groups
    }

    function inheritedIntro() {
        const listed = shownInherited
        let hasStyle = false
        let hasGlobal = false
        for (let i = 0; i < listed.length; ++i) {
            if (listed[i].source === "global")
                hasGlobal = true
            else
                hasStyle = true
        }
        const bits = []
        if (hasGlobal)
            bits.push("global")
        if (hasStyle)
            bits.push(voiceTitle().toLowerCase())
        const value = bits.join(" and ")
        return "Toggle on and off specific " + value + " custom rules. These toggles apply in " + appName + " only."
    }

    function offLabelFor(rule) {
        return "Off in " + (rule.appName || appName)
    }

    Column {
        id: column
        width: parent.width
        spacing: 0

        RowLayout {
            width: parent.width
            LayoutMirroring.enabled: false
            spacing: 6
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 0
                RowLayout {
                    spacing: 4
                    Label {
                        objectName: "stylesRuleLabel"
                        text: root.resolvedLabel
                        color: theme.foreground
                        font.pixelSize: 15
                        font.weight: Font.Medium
                        font.family: theme.displayFont
                        Accessible.role: Accessible.Heading
                        Accessible.name: root.resolvedLabel
                    }
                    Label {
                        objectName: "stylesRuleCount"
                        text: root.countText
                        color: theme.colors.inkSecondary || theme.colors.muted || theme.foreground
                        font.pixelSize: 15
                        font.weight: Font.Medium
                        Accessible.name: root.countAccessible
                    }
                    Label {
                        objectName: "stylesRuleInfo"
                        visible: root.resolvedInfo.length > 0
                        text: "i"
                        color: theme.colors.inkSecondary || theme.colors.muted || theme.foreground
                        font.pixelSize: 12
                        Accessible.name: root.resolvedLabel
                        Accessible.description: root.resolvedInfo
                        ToolTip.text: root.resolvedInfo
                        ToolTip.visible: infoHover.hovered
                        HoverHandler { id: infoHover }
                    }
                }
            }
            Button {
                objectName: "stylesRuleAdd"
                flat: true
                text: "+ Add custom rule"
                enabled: root.addEnabled
                Accessible.name: "Add a custom rule"
                ToolTip.text: root.addToolTip
                ToolTip.visible: root.atLimit && addHover.hovered
                HoverHandler { id: addHover }
                Material.roundedScale: theme.radius
                onClicked: root.beginAdd()
            }
        }

        StylesRuleFeedback {
            id: unreadable
            objectName: "stylesRuleUnreadable"
            width: parent.width
            visible: !root.readable
            text: phrases.unreadableMessage()
        }

        StylesRuleRow {
            visible: root.readable && root.draftOpen && root.draftRuleId.length === 0
            width: parent.width
            ruleId: ""
            isNew: true
            nameRuleText: false
            editing: root.draftOpen && root.draftRuleId.length === 0
            draftText: root.draftText
            placeholder: root.placeholderFor(true)
            editorMessage: root.editorMessage
            changedElsewhere: ""
            marksHelp: root.marksHelp
            markRanges: root.markRanges
            saveEnabled: root.saveEnabled
            saving: root.saving
            onDraftEdited: function(text) {
                root.marksStale = true
                root.draftText = text
            }
            onSaveRequested: root.commitDraft()
            onCancelEdit: root.closeDraft()
        }

        Repeater {
            model: root.readable ? root.shownRules : []
            delegate: StylesRuleRow {
                required property var modelData
                required property int index
                width: column.width
                ruleId: modelData.id || ""
                ruleText: modelData.text || ""
                displayText: root.displayTextFor(modelData)
                warningCode: root.warningCodeFor(modelData)
                warning: root.warningTextFor(modelData)
                locked: root.saving || !root.canWrite || !root.readable
                confirming: root.confirmingId === (modelData.id || "")
                saving: root.saving
                editing: root.draftOpen && root.draftRuleId === (modelData.id || "")
                isNew: false
                draftText: root.draftText
                placeholder: root.placeholderFor(false)
                editorMessage: root.editorMessage
                changedElsewhere: root.changedElsewhere
                marksHelp: editing ? root.marksHelp : ""
                markRanges: editing ? root.markRanges : []
                saveEnabled: root.saveEnabled
                onEditRequested: root.beginEdit(modelData.id || "")
                onDeleteRequested: root.askDelete(modelData.id || "")
                onConfirmDelete: root.commitDelete(modelData.id || "")
                onCancelDelete: { if (!root.saving) root.confirmingId = "" }
                onDraftEdited: function(text) {
                    root.marksStale = true
                    root.draftText = text
                }
                onSaveRequested: root.commitDraft()
                onCancelEdit: root.closeDraft()
            }
        }

        Label {
            objectName: "stylesRuleEmpty"
            visible: root.readable && root.shownRules.length === 0 && !(root.draftOpen && root.draftRuleId.length === 0)
            text: phrases.emptyMessage()
            color: theme.colors.inkTertiary || theme.colors.muted || theme.foreground
            font.pixelSize: 13
            leftPadding: 2
            topPadding: 2
        }

        StylesRuleFeedback {
            id: phrases
            objectName: "stylesRuleListMessage"
            width: parent.width
            savedAsTyped: root.savedAsTyped
            compileFallback: root.compileFallback
            errorKind: root.draftOpen ? "" : root.errorKind
            serviceMessage: root.serviceMessage
            causeKind: root.causeKind
            text: root.listMessage
        }

        Column {
            visible: root.readable && root.shownSuggestions.length > 0
            width: parent.width
            topPadding: 22
            spacing: 10
            Label {
                objectName: "stylesSuggestLabel"
                text: root.resolvedSuggestLabel
                color: theme.foreground
                font.pixelSize: 15
                font.weight: Font.Medium
                font.family: theme.displayFont
            }
            Repeater {
                model: root.shownSuggestions
                delegate: StylesSuggestionRow {
                    required property var modelData
                    width: column.width
                    suggestionId: modelData.id || ""
                    name: modelData.name || ""
                    shortName: modelData.shortName || ""
                    ruleText: modelData.text || ""
                    before: modelData.before || ""
                    after: modelData.after || ""
                    beforeChanged: modelData.beforeChanged || []
                    afterChanged: modelData.afterChanged || []
                    enabled: root.suggestionsEnabled
                    busy: root.addingSuggestionId === (modelData.id || "")
                    onAccepted: root.acceptSuggestion(modelData)
                }
            }
        }

        Column {
            visible: root.readable && root.shownInherited.length > 0
            width: parent.width
            topPadding: 16
            spacing: 8
            Button {
                objectName: "stylesInheritedDisclosure"
                flat: true
                text: (root.advancedOpen ? "▾ " : "▸ ") + "Advanced customization"
                Accessible.name: root.advancedOpen ? "Hide advanced customization" : "Show advanced customization"
                onClicked: root.advancedOpen = !root.advancedOpen
            }
            Label {
                objectName: "stylesInheritedIntro"
                visible: root.advancedOpen
                width: parent.width
                wrapMode: Text.Wrap
                text: root.inheritedIntro()
                color: theme.colors.inkSecondary || theme.colors.muted || theme.foreground
                font.pixelSize: 13
            }
            Repeater {
                model: root.advancedOpen ? root.inheritedGroups() : []
                delegate: Column {
                    required property var modelData
                    width: parent.width
                    spacing: 8
                    topPadding: 14
                    Label {
                        objectName: "stylesInheritedGroup-" + modelData.key
                        width: parent.width
                        text: modelData.title
                        color: theme.colors.inkTertiary || theme.colors.muted || theme.foreground
                        font.pixelSize: 12
                        font.weight: Font.Medium
                        wrapMode: Text.Wrap
                    }
                    Repeater {
                        model: modelData.rules
                        delegate: StylesRuleRow {
                            required property var modelData
                            width: parent.width
                            inherited: true
                            ruleId: modelData.id || ""
                            ruleText: modelData.text || ""
                            enabledRule: modelData.enabled !== false
                            canToggle: root.canToggleInherited && !root.saving
                            offLabel: root.offLabelFor(modelData)
                            rowError: modelData.error || ""
                            saving: root.saving
                            onToggled: function(enabled) { root.toggle(modelData.id || "", enabled) }
                        }
                    }
                }
            }
        }
    }
}
