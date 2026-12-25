// The eight Hey Kivi examples.

import { escapeHtml } from "./Html.mjs";

export const EXAMPLES = Object.freeze([
    { title: "Draft an email", destination: "New message", subject: "Design review",
      request: "Hey Kivi, email Maya for design feedback by Thursday. We start building on Monday.",
      result: "Hi Maya,\n\nCould you take a look at the designs and share your feedback by Thursday? We’re planning to start building on Monday, so that gives us time to work through any changes beforehand.\n\nThanks,\n{name}" },
    { title: "Rewrite a selection", destination: "Notepad",
      before: "We should book the train tickets by Wednesday, ask Arjun if he can join, and find a place near the beach.",
      request: "Hey Kivi, turn the selected text into a checklist.",
      result: "☐ Book train tickets by Wednesday.\n☐ Check whether Arjun can join.\n☐ Find a place near the beach." },
    { title: "After dictation", destination: "WhatsApp · Maya",
      before: "I’m stuck at work. I’ll be twenty minutes late. Start without me.",
      request: "Hey Kivi, make that sound a little warmer.",
      result: "Sorry, I’m held up at work and will be about twenty minutes late. Please start without me, and I’ll join you soon!" },
    { title: "A coding prompt", destination: "VS Code · Coding assistant",
      request: "Hey Kivi, write a prompt to retry failed uploads three times, keep progress visible, and test a lost connection.",
      result: "Update the upload flow:\n\n• Retry failed uploads up to three times.\n• Keep progress visible throughout retries.\n• Add tests for losing the connection during an upload." },
    { title: "A team update", destination: "Slack · Your team",
      request: "Hey Kivi, write a team update. Designs are ready, engineering starts Monday, and feedback is due Friday.",
      result: "The designs are ready, and engineering starts Monday. Please share your feedback by Friday so we can make any final changes before we begin." },
    { title: "A follow-up email", destination: "New message", subject: "A quick follow-up",
      request: "Hey Kivi, write a short email asking Maya if she’s reviewed the proposal. Keep it friendly.",
      result: "Hi Maya,\n\nHave you had a chance to review the proposal? I’d love to hear what you think.\n\nThanks,\n{name}" },
    { title: "A weekend plan", destination: "Notepad · Sunday",
      request: "Hey Kivi, plan a relaxed Sunday at home with time to cook lunch, read for an hour, and prepare for Monday.",
      result: "Sunday\n\nMorning: Take it slow, then prepare lunch.\nAfternoon: Set aside an hour to read.\nEvening: Get things ready for Monday and wind down." },
    { title: "A social post", destination: "Notepad · Your next post",
      request: "Hey Kivi, write a short, conversational post about how small breaks help creative work.",
      result: "Sometimes the best way to make progress is to step away for a bit. A short walk or a cup of tea can give an idea room to breathe. What helps you reset?" },
].map(Object.freeze));

export const resultFor = (index, firstName) =>
    EXAMPLES[index].result.replace("{name}", firstName === "there" ? "You" : firstName);

export function escape(text) {
    return escapeHtml(text).replace(/\n/g, "<br>");
}

// The body of an example as styled text. The two editing examples keep the
// original struck through above what Kivi wrote.
export function body(index, firstName, revealed) {
    const example = EXAMPLES[index];
    const result = revealed === undefined ? resultFor(index, firstName) : revealed;
    let text = escape(result);
    if (example.before)
        text = (result ? "<s>" + escape(example.before) + "</s><br><br>" + text : escape(example.before));
    return index === 1 ? "Goa · Three nights<br><br>" + text + "<br><br>Budget: ₹8,000 each." : text;
}

// The line under the two editing examples.
export function note(index, shortcut) {
    if (index === 1)
        return "Select the words to change, then press " + shortcut + ".";
    return index === 2 ? "Keep your cursor here. Press " + shortcut + " without selecting text." : "";
}
