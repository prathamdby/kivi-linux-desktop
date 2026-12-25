// The five kinds of app on the styles page, with an example per style.
// In the examples "# " starts a heading, ** marks bold and [[ ]] a highlight.

import { escapeHtml } from "./Html.mjs";

const group = (name, spoken, rule, titles, examples, ruled) => Object.freeze({
    name, spoken, rule,
    styles: ["standard", "custom", "formal"].map((id, i) => Object.freeze(
        { id, title: titles[i][0], help: titles[i][1], example: examples[i], ruled: ruled[i] })),
});

export const GROUPS = Object.freeze([
    group("Developer",
        "hey first update the retry handler so it only retries 429s then keep the session active and finally run the websocket tests before pushing",
        "Always ask for a plan before code",
        [["clear", "the full instruction, plainly."], ["concise", "compact wording, all the details."],
         ["structured", "goal, changes, validation."]],
        ["Hey, first update the retry handler so it only retries 429s, then keep the session active, and finally run the websocket tests before pushing.",
         "Hey, first update the retry handler: retry only 429s. Then keep the session active. Finally, run the websocket tests before pushing.",
         "Goal\nUpdate the retry handler so it only retries 429s.\n\nChanges\n- Keep the session active.\n\nValidation\n- Run the websocket tests before pushing."],
        ["Hey, first update the retry handler so it only retries 429s, then keep the session active, and finally run the websocket tests before pushing. [[Before you write any code, walk me through your plan.]]",
         "Hey, first update the retry handler: retry only 429s. Then keep the session active. Finally, run the websocket tests before pushing. [[Share your plan before coding.]]",
         "[[Plan first, then code.]]\n\nGoal\nUpdate the retry handler so it only retries 429s.\n\nChanges\n- Keep the session active.\n\nValidation\n- Run the websocket tests before pushing."]),
    group("Work Messaging",
        "hey for your information I do not know if the launch review can stay at three tomorrow please check the final numbers by noon and let me know",
        "Bold times and deadlines",
        [["clear", "clean sentences, shorthand kept."], ["casual", "lowercase workplace shorthand."],
         ["formal", "everything spelled out, properly."]],
        ["Hey, FYI — I do not know if the launch review can stay at 3 tomorrow. Please check the final numbers by noon and let me know.",
         "hey FYI idk if the launch review can stay at 3 tomorrow. please check the final numbers by noon and let me know",
         "Hey, for your information, I do not know if the launch review can stay at 3 tomorrow. Please check the final numbers by noon and let me know."],
        ["Hey, FYI — I do not know if the launch review can stay at **3 tomorrow**. Please check the final numbers **by noon** and let me know.",
         "hey FYI idk if the launch review can stay at **3 tomorrow**. please check the final numbers **by noon** and let me know",
         "Hey, for your information, I do not know if the launch review can stay at **3 tomorrow**. Please check the final numbers **by noon** and let me know."]),
    group("Personal Messaging",
        "hey I am not gonna lie I do not know if I can make dinner at eight but I will call you when I am free",
        "Text my friends in Hinglish",
        [["natural", "light cleanup, your voice kept."], ["very casual", "lowercase, shorthand, zero fuss."],
         ["polished", "full punctuation and grammar."]],
        ["hey I’m not gonna lie, idk if I can make dinner at 8 but I will call you when I am free",
         "hey ngl idk if i can make dinner at 8 but i will call you when i am free",
         "Hey, I am not gonna lie, I do not know if I can make dinner at 8, but I will call you when I am free."],
        ["hey sach bolun toh, pata nahi 8 baje dinner ho payega, but free hote hi call karte hain",
         "hey sach bolun toh pata nahi 8 baje dinner ho payega but free hote hi call karte hain",
         "Hey, sach bolun toh, pata nahi 8 baje dinner ho payega, but free hote hi call karte hain."]),
    group("Email",
        "email Maya say the launch review moved to three tomorrow please send the final numbers by noon sign off Pranav",
        "Put the ask first",
        [["professional", "conventional and to the point."], ["friendly", "the same note, with warmth."],
         ["formal", "highest formality, full forms."]],
        ["Hi Maya,\n\nThe launch review moved to 3 tomorrow. Please send the final numbers by noon.\n\nBest,\nPranav",
         "Hi Maya,\n\nThe launch review moved to 3 tomorrow. Please send the final numbers by noon.\n\nThanks,\nPranav",
         "Dear Maya,\n\nThe launch review has been moved to 3 PM tomorrow. Please send the final numbers by noon.\n\nKind regards,\nPranav"],
        ["Hi Maya,\n\n[[Please send the final numbers by noon.]] The launch review moved to 3 tomorrow.\n\nBest,\nPranav",
         "Hi Maya,\n\n[[Please send the final numbers by noon.]] The launch review moved to 3 tomorrow.\n\nThanks,\nPranav",
         "Dear Maya,\n\n[[Please send the final numbers by noon.]] The launch review has been moved to 3 PM tomorrow.\n\nKind regards,\nPranav"]),
    group("Other Apps",
        "um so the launch review is going to be tomorrow at three PM and the deck is going to be ready before noon",
        "Add a title and bullet points",
        [["balanced", "cleaned, but still yours."], ["minimal", "compressed to fragments."],
         ["polished", "composed, complete sentences."]],
        ["So the launch review is going to be tomorrow at 3 PM and the deck is going to be ready before noon.",
         "Launch review: tomorrow, 3 PM. Deck: ready before noon.",
         "The launch review is going to be tomorrow at 3 PM, and the deck is going to be ready before noon."],
        ["# [[Launch prep]]\n• The launch review is going to be tomorrow at 3 PM\n• The deck is going to be ready before noon",
         "# [[Launch prep]]\n• Review: tomorrow, 3 PM\n• Deck: ready before noon",
         "# [[Launch prep]]\n• The launch review is tomorrow at 3 PM.\n• The deck will be ready before noon."]),
]);

export const spokenName = (text, firstName) =>
    firstName === "there" ? text : text.replace(/Pranav/g, firstName);

export function styledText(text, highlight) {
    const paragraphs = escapeHtml(text).split("\n\n");
    return paragraphs.map(paragraph => {
        const heading = paragraph.startsWith("# ");
        const marked = (heading ? paragraph.slice(2) : paragraph)
            .replace(/\*\*(.*?)\*\*/g, "<b>$1</b>")
            .replace(/\[\[(.*?)\]\]/g, "<font color=\"" + highlight + "\">$1</font>")
            .replace(/\n/g, "<br>");
        return heading ? marked.replace(/^(.*?)(<br>|$)/, "<b><big>$1</big></b>$2") : marked;
    }).join("<br><br>");
}
