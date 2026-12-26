#include "ui/models/stylesuggestions.h"

#include <algorithm>

using namespace Qt::StringLiterals;

namespace kivi::ui {

namespace {

StyleSuggestion card(const QString &id, const char *title, const char *shortTitle, const QString &text,
                     const char *before, const char *after) {
    return {id, {title}, {shortTitle}, Message::text(text), {before}, {after}};
}

QVector<StyleSuggestion> globalCards() {
    return {
        card(u"card_31"_s,
             QT_TRANSLATE_NOOP("Kivi", "Fix my grammar"),
             QT_TRANSLATE_NOOP("Kivi", "Fix my grammar"),
             u"Correct my English grammar only. Preserve meaning, uncertainty, questions, tone, "
             "language mix and formatting. Keep names, technical terms, code, paths, exact quotes "
             "and spelling style unchanged. Do not paraphrase."_s,
             QT_TRANSLATE_NOOP("Kivi", "I {has sent} the files yesterday{, did} you {got} them?"),
             QT_TRANSLATE_NOOP("Kivi", "I {sent} the files yesterday{. Did} you {get} them?")),
        card(u"card_30"_s,
             QT_TRANSLATE_NOOP("Kivi", "Use inclusive pronouns"),
             QT_TRANSLATE_NOOP("Kivi", "Use inclusive pronouns"),
             u"When I refer to someone whose gender I haven't said (like the user, a candidate, "
             "the customer, someone), use they/them instead of he/him or she/her. Keep he/she for "
             "named people and anyone whose gender I stated."_s,
             QT_TRANSLATE_NOOP("Kivi", "If a customer calls, ask {him} for the order ID"),
             QT_TRANSLATE_NOOP("Kivi", "If a customer calls, ask {them} for the order ID")),
        card(u"card_02"_s,
             QT_TRANSLATE_NOOP("Kivi", "Remove em dashes from my writing"),
             QT_TRANSLATE_NOOP("Kivi", "No em dashes"),
             u"Replace em dashes with commas, full stops or parentheses. Otherwise keep the words "
             "and their order. Leave literal quotations, code and ordinary hyphens unchanged."_s,
             QT_TRANSLATE_NOOP("Kivi", "The build passed {— finally —} so we can ship."),
             QT_TRANSLATE_NOOP("Kivi", "The build passed{, finally,} so we can ship.")),
        card(u"card_01"_s,
             QT_TRANSLATE_NOOP("Kivi", "Use a fixed date and time format (10 October 2026, 8:00 PM)"),
             QT_TRANSLATE_NOOP("Kivi", "Fixed dates and times"),
             u"Use dates like 13 October 2026 and times like 8:00 PM, using only supplied parts. "
             "An unlabeled time such as eleven stays 11; add AM/PM only when that same time "
             "explicitly includes AM/PM, morning or evening. Keep relative dates and other "
             "numbers unchanged."_s,
             QT_TRANSLATE_NOOP("Kivi", "Call on {the 13th of October at eight pm}"),
             QT_TRANSLATE_NOOP("Kivi", "Call on {13 October at 8:00 PM}"))
    };
}

QVector<StyleSuggestion> developerCards() {
    return {
        card(u"card_06"_s,
             QT_TRANSLATE_NOOP("Kivi", "Format change requests as target, before and after"),
             QT_TRANSLATE_NOOP("Kivi", "Target, before, after"),
             u"Format ONLY requests with both old and new values as Target: [object], Before: "
             "[old], After: [new], on separate lines. With a missing value, keep prose even if it "
             "starts Change or Replace: “Change the label to Next” stays “Change the label to "
             "Next.” Reports (“was 5, now 10”) and questions stay prose. Preserve exact values, "
             "scope, timing and all restrictions."_s,
             QT_TRANSLATE_NOOP("Kivi", "Change the button colour from grey to green"),
             QT_TRANSLATE_NOOP("Kivi", "{Target:} button colour\n{Before:} grey\n{After:} green")),
        card(u"card_08"_s,
             QT_TRANSLATE_NOOP("Kivi", "Group tasks by agent"),
             QT_TRANSLATE_NOOP("Kivi", "Group by agent"),
             u"Group tasks by the explicitly named agent, with one named block per agent or shared "
             "group. Gather their tasks without changing owners, deadlines, conditions or words "
             "like could and maybe. Keep shared work together. If owners are unclear or tasks are "
             "only tentative, leave the prose alone."_s,
             QT_TRANSLATE_NOOP("Kivi", "Claude, fix the test. Codex, update the docs. Claude, bump the version."),
             QT_TRANSLATE_NOOP("Kivi", "{Claude:} fix the test, bump the version.\n{Codex:} update the docs.")),
        card(u"card_07"_s,
             QT_TRANSLATE_NOOP("Kivi", "State my decision before my explanation"),
             QT_TRANSLATE_NOOP("Kivi", "Decision first"),
             u"Put my stated decision first, with its full condition, then its reasons. Move the "
             "existing sentences without rewriting them. Keep questions as questions; if there is "
             "no decision, leave the message alone."_s,
             QT_TRANSLATE_NOOP("Kivi", "The API is flaky and we’re short on time, {so let’s ship without it}."),
             QT_TRANSLATE_NOOP("Kivi", "{Let’s ship without it.} The API is flaky and we’re short on time.")),
        card(u"card_11"_s,
             QT_TRANSLATE_NOOP("Kivi", "Recognise technical jargon like Git, npm and Claude Code"),
             QT_TRANSLATE_NOOP("Kivi", "Tech words spelt right"),
             u"Use the standard spellings for code words and developer tools I clearly mean, such "
             "as Git, npm, Claude Code and Codex. If a word could be something else, keep it as I "
             "said it. Preserve identifiers and spellings shown on screen."_s,
             QT_TRANSLATE_NOOP("Kivi", "Push it to {get hub} and run {n p m} install"),
             QT_TRANSLATE_NOOP("Kivi", "Push it to {GitHub} and run {npm} install"))
    };
}

QVector<StyleSuggestion> workCards() {
    return {
        card(u"card_13"_s,
             QT_TRANSLATE_NOOP("Kivi", "Make my requests more direct"),
             QT_TRANSLATE_NOOP("Kivi", "Direct requests"),
             u"- Change only requests addressed to “you” into polite direct asks: “I was wondering "
             "if you could send it” → “Please send it.”\n"
             "- Leave statements about someone else, tentative suggestions and availability "
             "questions unchanged. Preserve all conditions."_s,
             QT_TRANSLATE_NOOP("Kivi", "{I was wondering if you could} send the deck"),
             QT_TRANSLATE_NOOP("Kivi", "{Please} send the deck.")),
        card(u"card_12"_s,
             QT_TRANSLATE_NOOP("Kivi", "Less softening"),
             QT_TRANSLATE_NOOP("Kivi", "Less softening"),
             u"Remove only empty lead-ins, such as “I just wanted to ask” or “I wanted to "
             "mention”. Keep the rest of the message as it is, including uncertainty and "
             "questions. Never round, reconcile or drop numbers, even when a later number is "
             "approximate. Without an empty lead-in, make no additional edits."_s,
             QT_TRANSLATE_NOOP("Kivi", "{I just wanted to ask,} is the review done?"),
             QT_TRANSLATE_NOOP("Kivi", "Is the review done?")),
        card(u"card_17"_s,
             QT_TRANSLATE_NOOP("Kivi", "Group tasks and messages by person"),
             QT_TRANSLATE_NOOP("Kivi", "Group by person"),
             u"Group clear assignments by their explicitly named recipient, with one paragraph per "
             "person or shared group. Move whole task sentences and keep them separate, "
             "preserving owners, deadlines and conditions. Keep Everyone when spoken; do not "
             "assign unclear Both or They to anyone. Leave reports and tentative suggestions "
             "unchanged."_s,
             QT_TRANSLATE_NOOP("Kivi", "Priya, send the deck. Arjun, book the room. Priya, invite Sam too."),
             QT_TRANSLATE_NOOP("Kivi", "Priya, send the deck. Priya, invite Sam too.\nArjun, book the room."))
    };
}

QVector<StyleSuggestion> personalCards() {
    return {
        card(u"card_20"_s,
             QT_TRANSLATE_NOOP("Kivi", "Spell reactions expressively (yesss, awww)"),
             QT_TRANSLATE_NOOP("Kivi", "Expressive reactions"),
             u"- Stretch a reaction only for clear celebration or affection: “Yes! We won!” → "
             "“Yesss! We won!”, “Aww, adorable!” → “Awww, adorable!”\n"
             "- Leave routine confirmations, scheduling, health and serious messages unchanged. "
             "“Yes, the appointment is at six” stays ordinary. Keep oh and no unchanged."_s,
             QT_TRANSLATE_NOOP("Kivi", "{Yes!} We won!"),
             QT_TRANSLATE_NOOP("Kivi", "{Yesss!} We won!")),
        card(u"card_18"_s,
             QT_TRANSLATE_NOOP("Kivi", "Use common slang"),
             QT_TRANSLATE_NOOP("Kivi", "Common slang"),
             u"- Keep serious/sensitive messages, quotes and titles unchanged.\n"
             "- In friendly chat, shorten only ONE phrase: by the way → BTW, not gonna lie → NGL, "
             "existing laughter → lol.\n"
             "- “By the way, not gonna lie, that was fun” → “BTW, not gonna lie, that was fun”. "
             "Add no laughter."_s,
             QT_TRANSLATE_NOOP("Kivi", "{By the way}, that was fun"),
             QT_TRANSLATE_NOOP("Kivi", "{BTW}, that was fun")),
        card(u"card_22"_s,
             QT_TRANSLATE_NOOP("Kivi", "Use my emojis"),
             QT_TRANSLATE_NOOP("Kivi", "My emojis"),
             u"Add at most one emoji for an explicitly expressed feeling: laughing 😂, warm thanks "
             "🫶, affection ❤️, excitement 🤩, celebration 🎉, relief 😮‍💨. Use 😅, 🥲, 🫠 and 🤦 only "
             "when I explicitly request that emoji. Add none to neutral questions, routine "
             "updates, anger, serious news or instructions about writing a message. Keep my words "
             "and existing emojis."_s,
             QT_TRANSLATE_NOOP("Kivi", "Thank you so much for the flowers"),
             QT_TRANSLATE_NOOP("Kivi", "Thank you so much for the flowers {🫶}"))
    };
}

QVector<StyleSuggestion> emailCards() {
    return {
        card(u"card_23"_s,
             QT_TRANSLATE_NOOP("Kivi", "Number my questions"),
             QT_TRANSLATE_NOOP("Kivi", "Numbered questions"),
             u"- When an email asks at least two independent questions, number them so the "
             "recipient can answer point by point.\n"
             "- Keep a dependent follow-up or condition with its main question. A question with "
             "alternatives is one item, not several.\n"
             "- Preserve greeting, context and sign-off. Do not invent questions or number "
             "statements and single connected questions."_s,
             QT_TRANSLATE_NOOP("Kivi", "Can you share the budget? And when is the launch?"),
             QT_TRANSLATE_NOOP("Kivi", "{1.} Can you share the budget?\n{2.} When is the launch?")),
        card(u"card_25"_s,
             QT_TRANSLATE_NOOP("Kivi", "Group by topic"),
             QT_TRANSLATE_NOOP("Kivi", "Group by topic"),
             u"Group interleaved email topics under short plain-text headings, in order of first "
             "mention. Put each topic’s facts and requests together once, even across sentence "
             "boundaries. Preserve details, conditions, greetings and sign-offs. Leave one-topic "
             "emails alone."_s,
             QT_TRANSLATE_NOOP("Kivi", "The venue is booked. Send the slides. The venue needs a deposit."),
             QT_TRANSLATE_NOOP("Kivi", "{Venue}\nThe venue is booked. The venue needs a deposit.\n\n{Slides}\nSend the slides.")),
        card(u"card_27"_s,
             QT_TRANSLATE_NOOP("Kivi", "Attachment guide"),
             QT_TRANSLATE_NOOP("Kivi", "Attachment list"),
             u"For two or more files, make a Files: bullet list. Copy each purpose word for word, "
             "especially “only for comparison” and “only for your records”. Keep names, versions "
             "and sending plans. Explicitly retain whether files are attached, not attached or "
             "will be sent later; add no status that was not stated."_s,
             QT_TRANSLATE_NOOP("Kivi", "I’ve attached the contract, and the old invoice only for your records"),
             QT_TRANSLATE_NOOP("Kivi", "{Files:}\n- Contract\n- Old invoice, only for your records"))
    };
}

} // namespace

QVector<StyleSuggestion> StyleSuggestions::all() {
    return globalCards() + developerCards() + workCards() + personalCards() + emailCards();
}

std::optional<StyleSuggestion> StyleSuggestions::source(const QString &suggestionId, const QString &ruleText) {
    const QString text = ruleText.trimmed();
    std::optional<StyleSuggestion> byText;
    for (const StyleSuggestion &card : all()) {
        if (card.id == suggestionId)
            return card;
        if (!byText && card.text.raw == text)
            byText = card;
    }
    return byText;
}

QVector<StyleSuggestion> StyleSuggestions::offered(const QVector<StyleSuggestion> &pool,
                                                   const QVector<StyleSuggestion> &added, int limit) {
    QVector<StyleSuggestion> left;
    for (const StyleSuggestion &card : pool) {
        const bool taken = std::any_of(added.begin(), added.end(),
                                       [&card](const StyleSuggestion &have) { return have.id == card.id; });
        if (!taken && left.size() < limit)
            left.append(card);
    }
    return left;
}

QVector<StyleSuggestion> suggestionsForPlace(const QString &scope, StyleVoice voice) {
    if (scope == u"everywhere"_s)
        return globalCards();
    if (scope != u"persona"_s)
        return {};
    switch (voice) {
    case StyleVoice::Developer:
        return developerCards();
    case StyleVoice::Work:
        return workCards();
    case StyleVoice::Personal:
        return personalCards();
    case StyleVoice::Email:
        return emailCards();
    case StyleVoice::Other:
        break;
    }
    return {};
}

} // namespace kivi::ui
