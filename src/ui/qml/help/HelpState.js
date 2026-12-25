.pragma library

var Microphone = "microphone";
var Offline = "offline";

var DotNone = "none";
var DotAttention = "attention";
var DotNews = "news";

function problems(microphoneOff, offline) {
    var found = [];
    if (microphoneOff === true)
        found.push(Microphone);
    if (offline === true)
        found.push(Offline);
    return found;
}

function title(problem) {
    if (problem === Microphone)
        return "Kivi can't hear you";
    return "You're offline";
}

function line(problem, retainsFailedAudio) {
    if (problem === Microphone)
        return "Microphone access is off for Kivi.";
    if (retainsFailedAudio === false)
        return "Reconnect before you dictate.";
    return "Kivi keeps your takes. Retry them when you're back online.";
}

function accessibleText(problem, retainsFailedAudio) {
    return title(problem) + ". " + line(problem, retainsFailedAudio);
}

function dot(foundProblems, newsPending) {
    if (foundProblems && foundProblems.length > 0)
        return DotAttention;
    return newsPending === true ? DotNews : DotNone;
}

function buttonName(dotKind) {
    if (dotKind === DotAttention)
        return "Help, something needs a look";
    if (dotKind === DotNews)
        return "Help, something new";
    return "Help";
}

function nextHighlight(current, down, count) {
    if (count <= 0)
        return -1;
    if (current === null || current === undefined || current < 0)
        return down ? 0 : count - 1;
    return (current + (down ? 1 : count - 1)) % count;
}
