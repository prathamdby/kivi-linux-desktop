// The words and controls of a lesson page for each state it can be in.

import { checksShortcut, practices, usesHeyKivi } from "./Journey.mjs";

const ESCAPE_CONFIRM = "did you mean to cancel this take? press esc again to confirm. you can turn off esc in settings.";

function heading({ scene, talk, edit, pressed, verified, completed, listening, processing, docked }) {
    switch (scene) {
    case "Meet": return pressed ? "That’s the one." : "Press " + talk + " to activate Kivi.";
    case "Helper": return docked ? "Right here whenever you need it." : "Meet your little helper.";
    case "Dictate": return completed ? "Your words are in." : listening ? "Go ahead, I’m listening."
                         : processing ? "Adding your words…" : "Let’s write your first message.";
    case "Hold": return completed ? "Reply written." : listening ? "Keep holding. Keep talking."
                      : processing ? "Adding your words…" : "Hold " + talk + " to reply.";
    case "Chord": return verified ? "You’ve got it." : "Press " + edit + " to ask Kivi.";
    case "HeyKivi": return completed ? "Your email is ready." : listening ? "Tell Kivi what you need."
                         : processing ? "Kivi is writing…" : "A few words. A complete email.";
    case "Pizza": return completed ? "Pizza night, planned." : listening ? "Tell Kivi what you need."
                       : processing ? "Kivi is writing…" : "Let Kivi make the list.";
    default: return "You’re ready to go.";
    }
}

function dictateSubtitle({ talk, pressed, holding, listening, processing }) {
    if (processing)
        return "";
    if (holding)
        return "Press and hold " + talk + " while you talk. Let go when you’re done.";
    if (!listening || pressed) {
        return "Press and hold " + talk + " while you talk, or tap " + talk
               + " to start talking and tap " + talk + " to end.";
    }
    return "Tap " + talk + " again when you’re done.";
}

function sceneSubtitle(state) {
    const { scene, talk, edit, completed, docked } = state;
    switch (scene) {
    case "Meet": return "Tap " + talk + " to start talking and tap again to end, or press and hold while you talk."
                        + "\nThis is your saved shortcut.";
    case "Helper": return docked ? "Kivi lives at the bottom of your screen. You can move it wherever you like."
                                 : "This is how you record.";
    case "Dictate": return completed ? "Hold " + talk + " while you speak, or tap it to start and again to stop."
                                     : dictateSubtitle(state);
    case "Hold": return completed ? "Tap to start and stop, or hold and release. Use whichever feels natural."
                                  : "Say the words you want to write.";
    case "Chord": return "This is your saved Hey Kivi shortcut.";
    case "HeyKivi": return completed ? "You can keep asking for changes."
                                     : "Say what you need. Kivi will turn it into an email.";
    case "Pizza": return completed ? "From a quick request to a useful starting point."
        : "Try asking: “Hey Kivi, make a shopping list for vegetarian pizza for two tonight."
          + "\nGroup it by section, and include ingredients for the dough.”";
    default: return "Click Start using Kivi below. Then click into any app, hold " + talk + " and speak."
                    + "\nPress " + edit + " to ask Hey Kivi.";
    }
}

function footerText({ scene, edit, pressed, holding, listening, processing }) {
    if (processing)
        return "Working on it…";
    if (usesHeyKivi(scene)) {
        if (listening)
            return "Tap again to finish";
        return edit.includes(" + ") ? "Press together to ask" : "Tap once to ask";
    }
    if (!listening)
        return "Hold while you speak";
    if (scene === "Hold" || holding)
        return "Release to finish";
    return pressed ? "Hold while you speak" : "Tap again to finish";
}

function headingTop({ scene, pressed, docked }) {
    switch (scene) {
    case "Meet": return pressed ? 83 : 76;
    case "Helper": return docked ? 58 : 77;
    case "Chord": return pressed ? 80 : 70;
    case "Go": return 112;
    case "Dictate": return 54;
    default: return 33;
    }
}

function nextLabel({ scene, finishing }) {
    switch (scene) {
    case "Helper": return "Let’s try it";
    case "Dictate": return "Meet Hey Kivi";
    case "Hold": return "Done";
    case "Go": return finishing ? "Opening Kivi…" : "Start using Kivi";
    default: return "Continue";
    }
}

export function lessonView(state) {
    const { scene, talk, edit, pressed, verified, completed, listening, processing, docked } = state;
    const busy = listening || processing;
    const showNext = completed || scene === "Go" || (scene === "Helper" && docked)
                     || (checksShortcut(scene) && verified);
    return {
        heading: heading(state),
        headingTop: headingTop(state),
        subtitle: state.escapePending ? ESCAPE_CONFIRM : (state.banner !== "new session" && state.banner) || state.notice || sceneSubtitle(state),
        showNext,
        nextEnabled: !pressed && !busy && !state.finishing && (scene !== "Helper" || docked),
        nextLabel: nextLabel(state),
        showCancel: busy,
        showFooter: practices(scene) && !showNext,
        footerKey: usesHeyKivi(scene) && !listening ? edit : talk,
        footerText: footerText(state),
        invitation: completed ? "" : busy ? (usesHeyKivi(scene) ? "Try asking" : "Try saying")
                                          : "↘  Click here to start",
    };
}

export function appTitle(scene) {
    return scene === "Hold" ? "Slack" : scene === "Pizza" ? "Notepad"
         : scene === "HeyKivi" ? "New message" : "Dinner plans";
}

export function suggestion(scene) {
    switch (scene) {
    case "Hold": return "I’ll send the updated deck before lunch. I’ve added the new onboarding screens "
                        + "and a short summary of what changed.";
    case "Pizza": return "Your shopping list will appear here.";
    case "HeyKivi": return "Hey Kivi, email Maya for design feedback by Thursday. We start building on Monday.";
    default: return "I’d love to come over for dinner tomorrow. Seven works perfectly, and I’ll bring "
                    + "something for dessert on my way.";
    }
}

export const editorName = scene =>
    scene === "Pizza" ? "Practice note" : scene === "HeyKivi" ? "Practice email body" : "Practice message";
