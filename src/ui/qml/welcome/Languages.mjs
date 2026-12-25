// The languages of the walkthrough's language page and how its choices default.

export const LANGUAGES = Object.freeze([
    ["", "Auto detect", "नमस्ते, आप कैसे हैं?", "namaste, aap kaise hain?"],
    ["en-IN", "English", "Good morning, how are you?", "Good morning, how are you?"],
    ["hi-IN", "हिन्दी (Hindi)", "नमस्ते, आप कैसे हैं?", "namaste, aap kaise hain?"],
    ["bn-IN", "বাংলা (Bengali)", "নমস্কার, আপনি কেমন আছেন?", "nomoshkar, apni kemon achhen?"],
    ["ta-IN", "தமிழ் (Tamil)", "வணக்கம், எப்படி இருக்கிறீர்கள்?", "vanakkam, eppadi irukkireergal?"],
    ["te-IN", "తెలుగు (Telugu)", "నమస్కారం, మీరు ఎలా ఉన్నారు?", "namaskaram, meeru ela unnaru?"],
    ["mr-IN", "मराठी (Marathi)", "नमस्कार, तुम्ही कसे आहात?", "namaskar, tumhi kase aahat?"],
    ["gu-IN", "ગુજરાતી (Gujarati)", "નમસ્તે, તમે કેમ છો?", "namaste, tame kem cho?"],
    ["kn-IN", "ಕನ್ನಡ (Kannada)", "ನಮಸ್ಕಾರ, ನೀವು ಹೇಗಿದ್ದೀರಿ?", "namaskara, neevu hegiddiri?"],
    ["ml-IN", "മലയാളം (Malayalam)", "നമസ്കാരം, സുഖമാണോ?", "namaskaram, sukhamano?"],
    ["pa-IN", "ਪੰਜਾਬੀ (Punjabi)", "ਸਤ ਸ੍ਰੀ ਅਕਾਲ, ਤੁਸੀਂ ਕਿਵੇਂ ਹੋ?", "sat sri akal, tusi kiven ho?"],
    ["or-IN", "ଓଡ଼ିଆ (Odia)", "ନମସ୍କାର, ଆପଣ କେମିତି ଅଛନ୍ତି?", "namaskar, apana kemiti achhanti?"],
    ["as-IN", "অসমীয়া (Assamese)", "অসমীয়া", "assamese"],
    ["ur-IN", "اردو (Urdu)", "اردو", "urdu"],
    ["sa-IN", "संस्कृतम् (Sanskrit)", "संस्कृतम्", "sanskrit"],
    ["kok-IN", "कोंकणी (Konkani)", "कोंकणी", "konkani"],
    ["mai-IN", "मैथिली (Maithili)", "मैथिली", "maithili"],
    ["mni-IN", "মেইতেই (Manipuri)", "মেইতেই", "manipuri"],
    ["ne-IN", "नेपाली (Nepali)", "नेपाली", "nepali"],
    ["brx-IN", "बड़ो (Bodo)", "बड़ो", "bodo"],
    ["doi-IN", "डोगरी (Dogri)", "डोगरी", "dogri"],
    ["ks-IN", "کٲشُر (Kashmiri)", "کٲشُر", "kashmiri"],
    ["sat-IN", "ᱥᱟᱱᱛᱟᱲᱤ (Santali)", "ᱥᱟᱱᱛᱟᱲᱤ", "santali"],
    ["sd-IN", "سنڌي (Sindhi)", "سنڌي", "sindhi"],
].map(([code, name, native, roman]) => Object.freeze({ code, name, native, roman })));

// A stored hint outside this list falls back to Auto detect.
const PRIMARY = ["en-IN", "hi-IN", "ta-IN", "te-IN", "bn-IN", "kn-IN", "mr-IN", "gu-IN", "ml-IN",
                 "pa-IN", "or-IN"];

const find = code => LANGUAGES.find(language => language.code === code);

export function normalize(hint) {
    const wanted = (hint || "").toLowerCase().replace(/_/g, "-");
    const match = LANGUAGES.find(({ code }) => code
        && (code.toLowerCase() === wanted || code.toLowerCase().split("-")[0] === wanted.split("-")[0]));
    return match ? match.code : "";
}

export function defaults(settings) {
    const chosen = typeof settings.languageHint === "string";
    const primary = chosen ? normalize(settings.languageHint) : "";
    return {
        primary: PRIMARY.includes(primary) ? primary : "",
        secondary: chosen ? normalize(settings.secondaryLanguageHint) : "hi-IN",
    };
}

export function displayLabel(code, secondary) {
    return code ? find(code).name : secondary ? "None" : "Auto-Detect";
}

export function optionLabel(code, secondary) {
    return code ? find(code).name : secondary ? "None" : "Auto detect";
}

export function accessibleLabel(code, secondary) {
    return code ? find(code).name.toLowerCase() : secondary ? "None" : "auto-detect";
}

export function matches(secondary, primary, search) {
    const wanted = search.toLowerCase();
    return LANGUAGES.filter(({ code }) => {
        if (secondary ? code && code === primary : code && !PRIMARY.includes(code))
            return false;
        return accessibleLabel(code, false).toLowerCase().includes(wanted)
            || (!code && optionLabel("", secondary).toLowerCase().includes(wanted));
    });
}

export const englishOnly = (primary, secondary) => primary === "en-IN" && secondary === "";

// This owner's queued choice, or null when another owner queued it or none did.
function pendingRomanize(settings, owner) {
    if (!settings || settings.pendingOnboardingScriptOwner !== owner)
        return null;
    const value = settings.pendingOnboardingRomanize;
    return value === true || value === false ? value : null;
}

// What the page shows before the person edits it. A missing account value means
// English letters until styles load.
export function shownRomanize(settings, owner, globalRomanize) {
    const pending = pendingRomanize(settings, owner);
    if (pending !== null)
        return pending;
    return globalRomanize == null ? true : !!globalRomanize;
}

// What Continue compares against. A queued choice counts as already applied.
export function scriptBaseline(settings, owner, globalRomanize) {
    const pending = pendingRomanize(settings, owner);
    return pending !== null ? pending : globalRomanize;
}

export function example(primary, secondary, romanize) {
    const code = primary === "" || primary === "en-IN" ? secondary || primary : primary;
    return find(code)[romanize ? "roman" : "native"];
}

// What Continue saves. romanize is null when there is nothing to send: English
// only, or the account already writes that way. globalRomanize is null until
// the account's styles have loaded.
export function choice(primary, secondary, romanize, globalRomanize) {
    return {
        primary,
        secondary: secondary === primary ? "" : secondary,
        romanize: englishOnly(primary, secondary) || romanize === globalRomanize ? null : romanize,
    };
}
