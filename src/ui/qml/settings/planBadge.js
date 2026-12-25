.pragma library

function planBadge(plan) {
    const text = plan.trim().toLowerCase();
    if (text.length === 0 || text === "free")
        return "";
    return text.charAt(0).toUpperCase() + text.slice(1);
}
