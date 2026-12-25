// The 5.2 second greeting: keyframes [seconds, value] for each moving part.

export const GREETING_SECONDS = 5.2;

const easeOut = u => 1 - Math.pow(1 - u, 3);
const linear = u => u;

export function at(keys, time, ease = linear) {
    const next = keys.findIndex(([seconds]) => seconds > time);
    if (next === 0)
        return keys[0][1];
    if (next < 0)
        return keys[keys.length - 1][1];
    const [from, start] = keys[next - 1];
    const [to, end] = keys[next];
    return start + (end - start) * ease((time - from) / (to - from));
}

const TEXT = {
    helloOpacity: [[0, 0], [0.48, 1], [1.45, 1], [1.78, 0]],
    helloY: [[0, 12.25], [0.48, 0], [1.45, 0], [1.78, -10.5]],
    thoughtsOpacity: [[0, 0], [1.76, 0], [2.12, 1]],
    thoughtsY: [[0, 64], [2.83, 64], [3.33, 0]],
    everywhereOpacity: [[0, 0], [3.16, 0], [3.4, 1]],
    everywhereY: [[0, -22.4], [3.16, -22.4], [3.5, 3.5], [3.83, 0]],
    buttonOpacity: [[0, 0], [3.83, 0], [4.16, 1]],
    buttonY: [[0, 10], [3.83, 10], [4.16, 0]],
};

// The bird peeks up and looks around, then hugs.
const CURIOUS = {
    y: [[0, 260], [0.333, 260], [0.5, 210], [0.667, 165], [0.833, 145], [1, 151], [1.167, 148], [1.625, 148],
        [2, 76], [2.5, -4], [2.667, 0], [3.167, 22]],
    rotation: [[0, 0], [0.667, 4], [1, 2], [1.833, 0], [2.333, -5], [2.5, -2], [2.833, 2]],
    scaleX: [[0, 1], [2.833, 1.02], [3, 1.06], [3.167, 1.07]],
    scaleY: [[0, 1], [2, 1.04], [2.5, 0.98], [2.667, 1], [2.833, 0.96], [3, 0.89], [3.167, 0.86]],
};

const HUG = {
    y: [[0, 0], [3.333, 12], [3.667, -3], [3.833, 1], [4, 0]],
    rotation: [[0, 0], [3.333, -3], [3.5, 1.5], [3.667, -1], [3.833, 0]],
    scaleX: [[0, 1], [3.333, 0.96], [3.5, 1.02], [3.667, 0.99], [3.833, 1]],
    scaleY: [[0, 1], [3.333, 0.9], [3.625, 1.014], [3.667, 1.025], [3.833, 0.995], [4, 1]],
};

export function greeting(seconds) {
    const frame = {};
    for (const name in TEXT)
        frame[name] = at(TEXT[name], seconds, easeOut);
    // The character is drawn on a 24 frames per second clock.
    const drawn = Math.floor(seconds * 24) / 24;
    const bird = drawn < 3.333 ? CURIOUS : HUG;
    for (const name in bird)
        frame[name] = at(bird[name], drawn);
    frame.secondLine = seconds < 3.16 ? "turn into text" : "turn into text,";
    frame.ready = seconds >= 4.16;
    return frame;
}
