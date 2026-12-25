#include "account/style_suggestions.h"

#include <QHash>

#include <algorithm>

namespace Kivi {

namespace {

const QHash<QString, QList<StyleSuggestion>> &catalogue() {
    static const QHash<QString, QList<StyleSuggestion>> groups{
        {QStringLiteral("global"),
         {
             {QStringLiteral("card_31"), QStringLiteral("Fix my grammar"),
              QStringLiteral("Fix my grammar"),
              QStringLiteral("Correct my English grammar only. Preserve meaning, uncertainty, questions, tone, language mix and formatting. Keep names, technical terms, code, paths, exact quotes and spelling style unchanged. Do not paraphrase."),
              QStringLiteral("I has sent the files yesterday, did you got them?"),
              QStringLiteral("I sent the files yesterday. Did you get them?"),
              {QStringLiteral("has sent"), QStringLiteral(", did"), QStringLiteral("got")}, {QStringLiteral("sent"), QStringLiteral(". Did"), QStringLiteral("get")}},
             {QStringLiteral("card_30"), QStringLiteral("Use inclusive pronouns"),
              QStringLiteral("Use inclusive pronouns"),
              QStringLiteral("When I refer to someone whose gender I haven't said (like the user, a candidate, the customer, someone), use they/them instead of he/him or she/her. Keep he/she for named people and anyone whose gender I stated."),
              QStringLiteral("If a customer calls, ask him for the order ID"),
              QStringLiteral("If a customer calls, ask them for the order ID"),
              {QStringLiteral("him")}, {QStringLiteral("them")}},
             {QStringLiteral("card_02"), QStringLiteral("Remove em dashes from my writing"),
              QStringLiteral("No em dashes"),
              QStringLiteral("Replace em dashes with commas, full stops or parentheses. Otherwise keep the words and their order. Leave literal quotations, code and ordinary hyphens unchanged."),
              QStringLiteral("The build passed — finally — so we can ship."),
              QStringLiteral("The build passed, finally, so we can ship."),
              {QStringLiteral("— finally —")}, {QStringLiteral(", finally,")}},
             {QStringLiteral("card_01"), QStringLiteral("Use a fixed date and time format (10 October 2026, 8:00 PM)"),
              QStringLiteral("Fixed dates and times"),
              QStringLiteral("Use dates like 13 October 2026 and times like 8:00 PM, using only supplied parts. An unlabeled time such as eleven stays 11; add AM/PM only when that same time explicitly includes AM/PM, morning or evening. Keep relative dates and other numbers unchanged."),
              QStringLiteral("Call on the 13th of October at eight pm"),
              QStringLiteral("Call on 13 October at 8:00 PM"),
              {QStringLiteral("the 13th of October at eight pm")}, {QStringLiteral("13 October at 8:00 PM")}},
         }},
        {QStringLiteral("developer"),
         {
             {QStringLiteral("card_06"), QStringLiteral("Format change requests as target, before and after"),
              QStringLiteral("Target, before, after"),
              QStringLiteral("Format ONLY requests with both old and new values as Target: [object], Before: [old], After: [new], on separate lines. With a missing value, keep prose even if it starts Change or Replace: “Change the label to Next” stays “Change the label to Next.” Reports (“was 5, now 10”) and questions stay prose. Preserve exact values, scope, timing and all restrictions."),
              QStringLiteral("Change the button colour from grey to green"),
              QStringLiteral("Target: button colour\nBefore: grey\nAfter: green"),
              {}, {QStringLiteral("Target:"), QStringLiteral("Before:"), QStringLiteral("After:")}},
             {QStringLiteral("card_08"), QStringLiteral("Group tasks by agent"),
              QStringLiteral("Group by agent"),
              QStringLiteral("Group tasks by the explicitly named agent, with one named block per agent or shared group. Gather their tasks without changing owners, deadlines, conditions or words like could and maybe. Keep shared work together. If owners are unclear or tasks are only tentative, leave the prose alone."),
              QStringLiteral("Claude, fix the test. Codex, update the docs. Claude, bump the version."),
              QStringLiteral("Claude: fix the test, bump the version.\nCodex: update the docs."),
              {}, {QStringLiteral("Claude:"), QStringLiteral("Codex:")}},
             {QStringLiteral("card_07"), QStringLiteral("State my decision before my explanation"),
              QStringLiteral("Decision first"),
              QStringLiteral("Put my stated decision first, with its full condition, then its reasons. Move the existing sentences without rewriting them. Keep questions as questions; if there is no decision, leave the message alone."),
              QStringLiteral("The API is flaky and we’re short on time, so let’s ship without it."),
              QStringLiteral("Let’s ship without it. The API is flaky and we’re short on time."),
              {QStringLiteral("so let’s ship without it")}, {QStringLiteral("Let’s ship without it.")}},
             {QStringLiteral("card_11"), QStringLiteral("Recognise technical jargon like Git, npm and Claude Code"),
              QStringLiteral("Tech words spelt right"),
              QStringLiteral("Use the standard spellings for code words and developer tools I clearly mean, such as Git, npm, Claude Code and Codex. If a word could be something else, keep it as I said it. Preserve identifiers and spellings shown on screen."),
              QStringLiteral("Push it to get hub and run n p m install"),
              QStringLiteral("Push it to GitHub and run npm install"),
              {QStringLiteral("get hub"), QStringLiteral("n p m")}, {QStringLiteral("GitHub"), QStringLiteral("npm")}},
         }},
        {QStringLiteral("work"),
         {
             {QStringLiteral("card_13"), QStringLiteral("Make my requests more direct"),
              QStringLiteral("Direct requests"),
              QStringLiteral("- Change only requests addressed to “you” into polite direct asks: “I was wondering if you could send it” → “Please send it.”\n- Leave statements about someone else, tentative suggestions and availability questions unchanged. Preserve all conditions."),
              QStringLiteral("I was wondering if you could send the deck"),
              QStringLiteral("Please send the deck."),
              {QStringLiteral("I was wondering if you could")}, {QStringLiteral("Please")}},
             {QStringLiteral("card_12"), QStringLiteral("Less softening"),
              QStringLiteral("Less softening"),
              QStringLiteral("Remove only empty lead-ins, such as “I just wanted to ask” or “I wanted to mention”. Keep the rest of the message as it is, including uncertainty and questions. Never round, reconcile or drop numbers, even when a later number is approximate. Without an empty lead-in, make no additional edits."),
              QStringLiteral("I just wanted to ask, is the review done?"),
              QStringLiteral("Is the review done?"),
              {QStringLiteral("I just wanted to ask,")}, {}},
             {QStringLiteral("card_17"), QStringLiteral("Group tasks and messages by person"),
              QStringLiteral("Group by person"),
              QStringLiteral("Group clear assignments by their explicitly named recipient, with one paragraph per person or shared group. Move whole task sentences and keep them separate, preserving owners, deadlines and conditions. Keep Everyone when spoken; do not assign unclear Both or They to anyone. Leave reports and tentative suggestions unchanged."),
              QStringLiteral("Priya, send the deck. Arjun, book the room. Priya, invite Sam too."),
              QStringLiteral("Priya, send the deck. Priya, invite Sam too.\nArjun, book the room."),
              {}, {}},
         }},
        {QStringLiteral("personal"),
         {
             {QStringLiteral("card_20"), QStringLiteral("Spell reactions expressively (yesss, awww)"),
              QStringLiteral("Expressive reactions"),
              QStringLiteral("- Stretch a reaction only for clear celebration or affection: “Yes! We won!” → “Yesss! We won!”, “Aww, adorable!” → “Awww, adorable!”\n- Leave routine confirmations, scheduling, health and serious messages unchanged. “Yes, the appointment is at six” stays ordinary. Keep oh and no unchanged."),
              QStringLiteral("Yes! We won!"),
              QStringLiteral("Yesss! We won!"),
              {QStringLiteral("Yes!")}, {QStringLiteral("Yesss!")}},
             {QStringLiteral("card_18"), QStringLiteral("Use common slang"),
              QStringLiteral("Common slang"),
              QStringLiteral("- Keep serious/sensitive messages, quotes and titles unchanged.\n- In friendly chat, shorten only ONE phrase: by the way → BTW, not gonna lie → NGL, existing laughter → lol.\n- “By the way, not gonna lie, that was fun” → “BTW, not gonna lie, that was fun”. Add no laughter."),
              QStringLiteral("By the way, that was fun"),
              QStringLiteral("BTW, that was fun"),
              {QStringLiteral("By the way")}, {QStringLiteral("BTW")}},
             {QStringLiteral("card_22"), QStringLiteral("Use my emojis"),
              QStringLiteral("My emojis"),
              QStringLiteral("Add at most one emoji for an explicitly expressed feeling: laughing 😂, warm thanks 🫶, affection ❤️, excitement 🤩, celebration 🎉, relief 😮‍💨. Use 😅, 🥲, 🫠 and 🤦 only when I explicitly request that emoji. Add none to neutral questions, routine updates, anger, serious news or instructions about writing a message. Keep my words and existing emojis."),
              QStringLiteral("Thank you so much for the flowers"),
              QStringLiteral("Thank you so much for the flowers 🫶"),
              {}, {QStringLiteral("🫶")}},
         }},
        {QStringLiteral("email"),
         {
             {QStringLiteral("card_23"), QStringLiteral("Number my questions"),
              QStringLiteral("Numbered questions"),
              QStringLiteral("- When an email asks at least two independent questions, number them so the recipient can answer point by point.\n- Keep a dependent follow-up or condition with its main question. A question with alternatives is one item, not several.\n- Preserve greeting, context and sign-off. Do not invent questions or number statements and single connected questions."),
              QStringLiteral("Can you share the budget? And when is the launch?"),
              QStringLiteral("1. Can you share the budget?\n2. When is the launch?"),
              {}, {QStringLiteral("1."), QStringLiteral("2.")}},
             {QStringLiteral("card_25"), QStringLiteral("Group by topic"),
              QStringLiteral("Group by topic"),
              QStringLiteral("Group interleaved email topics under short plain-text headings, in order of first mention. Put each topic’s facts and requests together once, even across sentence boundaries. Preserve details, conditions, greetings and sign-offs. Leave one-topic emails alone."),
              QStringLiteral("The venue is booked. Send the slides. The venue needs a deposit."),
              QStringLiteral("Venue\nThe venue is booked. The venue needs a deposit.\n\nSlides\nSend the slides."),
              {}, {QStringLiteral("Venue"), QStringLiteral("Slides")}},
             {QStringLiteral("card_27"), QStringLiteral("Attachment guide"),
              QStringLiteral("Attachment list"),
              QStringLiteral("For two or more files, make a Files: bullet list. Copy each purpose word for word, especially “only for comparison” and “only for your records”. Keep names, versions and sending plans. Explicitly retain whether files are attached, not attached or will be sent later; add no status that was not stated."),
              QStringLiteral("I’ve attached the contract, and the old invoice only for your records"),
              QStringLiteral("Files:\n- Contract\n- Old invoice, only for your records"),
              {}, {QStringLiteral("Files:")}},
         }},
    };
    return groups;
}

// First occurrence of each fragment, in text order, overlaps dropped
// (SXSuggestionCard.Marked).
QVariantList changedRanges(const QString &text, const QStringList &fragments) {
    QList<std::pair<int, int>> found;
    for (const QString &fragment : fragments) {
        const int start = text.indexOf(fragment);
        if (!fragment.isEmpty() && start >= 0)
            found.append({start, int(fragment.size())});
    }
    std::sort(found.begin(), found.end());
    QVariantList ranges;
    int cursor = 0;
    for (const auto &[start, length] : found) {
        if (start < cursor)
            continue;
        ranges.append(QVariantMap{{QStringLiteral("start"), start}, {QStringLiteral("length"), length}});
        cursor = start + length;
    }
    return ranges;
}

} // namespace

QList<StyleSuggestion> styleSuggestions(const QString &group) {
    return catalogue().value(group);
}

const StyleSuggestion *styleSuggestionById(const QString &id) {
    for (const QList<StyleSuggestion> &group : catalogue()) {
        for (const StyleSuggestion &suggestion : group) {
            if (suggestion.id == id)
                return &suggestion;
        }
    }
    return nullptr;
}

const StyleSuggestion *styleSuggestionSource(const QString &suggestionId, const QString &ruleText) {
    if (const StyleSuggestion *known = styleSuggestionById(suggestionId))
        return known;
    const QString text = ruleText.trimmed();
    for (const QList<StyleSuggestion> &group : catalogue()) {
        for (const StyleSuggestion &suggestion : group) {
            if (suggestion.text.trimmed() == text)
                return &suggestion;
        }
    }
    return nullptr;
}

QVariantMap styleSuggestionCard(const StyleSuggestion &suggestion) {
    return {{QStringLiteral("id"), suggestion.id},
            {QStringLiteral("name"), suggestion.name},
            {QStringLiteral("shortName"), suggestion.shortName},
            {QStringLiteral("before"), suggestion.before},
            {QStringLiteral("after"), suggestion.after},
            {QStringLiteral("beforeRanges"), changedRanges(suggestion.before, suggestion.beforeChanged)},
            {QStringLiteral("afterRanges"), changedRanges(suggestion.after, suggestion.afterChanged)}};
}

} // namespace Kivi
