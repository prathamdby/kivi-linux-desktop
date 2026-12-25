// What the walkthrough stores, under the key names the Windows app uses. Every
// writer returns a patch {key: value} for the host to persist; null removes.

export const KEYS = Object.freeze([
    "hasOnboarded", "onboardingLegacyAdopted", "onboardedAccounts", "onboardingAnyAccount",
    "onboardingProgressAccount", "onboardingScene", "onboardingLanguageDone", "onboardingRoles",
    "pendingOnboardingStyles", "pendingOnboardingScriptOwner", "pendingOnboardingRomanize",
    "languageHint", "secondaryLanguageHint",
]);

export const accountKey = userId => (userId || "").trim().toLowerCase();

// Who queued preferences belong to; "" until the whole scope is known.
export function owner(userId, orgId, workspaceId) {
    return userId && orgId && workspaceId
        ? "tenant-v1:" + JSON.stringify([userId, orgId, workspaceId]) : "";
}

export function apply(settings, patch) {
    const next = Object.assign({}, settings);
    for (const key in patch) {
        if (patch[key] === null)
            delete next[key];
        else
            next[key] = patch[key];
    }
    return next;
}

// An install onboarded before accounts were tracked counts for the first
// account that shows up, once.
function onboardedAccounts(settings, account) {
    const accounts = settings.onboardedAccounts || [];
    if (account && !settings.onboardingLegacyAdopted && settings.hasOnboarded
            && !accounts.includes(account))
        return accounts.concat(account);
    return accounts;
}

export function isOnboarded(settings, account) {
    if (!account)
        return !!(settings.hasOnboarded || settings.onboardingAnyAccount);
    return onboardedAccounts(settings, account).includes(account);
}

export function markOnboarded(settings, account) {
    const patch = {
        onboardingAnyAccount: true,
        onboardingScene: null,
        onboardingLanguageDone: null,
        onboardingProgressAccount: null,
    };
    if (account) {
        const accounts = onboardedAccounts(settings, account);
        patch.onboardedAccounts = accounts.includes(account) ? accounts : accounts.concat(account);
        patch.onboardingLegacyAdopted = true;
        patch.hasOnboarded = true;
    }
    return patch;
}

function ownsProgress(settings, account) {
    const holder = settings.onboardingProgressAccount;
    return holder === undefined || !account || holder === account;
}

function resumable(settings, account) {
    return ownsProgress(settings, account) && !(account && isOnboarded(settings, account));
}

export function savedScene(settings, account) {
    return resumable(settings, account) ? settings.onboardingScene || "" : "";
}

export function languageDone(settings, account) {
    return resumable(settings, account) && !!settings.onboardingLanguageDone;
}

// Progress another account left behind is dropped before this one writes.
function claim(settings, account, patch) {
    const stale = ownsProgress(settings, account) ? {}
        : { onboardingScene: null, onboardingLanguageDone: null };
    return Object.assign(stale, patch, { onboardingProgressAccount: account });
}

export const saveScene = (settings, account, scene) =>
    claim(settings, account, { onboardingScene: scene });

export const saveLanguageDone = (settings, account) =>
    claim(settings, account, { onboardingLanguageDone: true });

export const clearScene = () =>
    ({ onboardingScene: null, onboardingLanguageDone: null, onboardingProgressAccount: null });

export const saveLanguages = (primary, secondary) =>
    ({ languageHint: primary, secondaryLanguageHint: secondary });

export const roles = (settings, userId) => (settings.onboardingRoles || {})[userId || ""] || [];

export function saveRoles(settings, userId, chosen) {
    const all = Object.assign({}, settings.onboardingRoles);
    all[userId || ""] = Array.from(new Set(chosen));
    return { onboardingRoles: all };
}

export function queueScript(scopeOwner, romanize) {
    return { pendingOnboardingScriptOwner: scopeOwner, pendingOnboardingRomanize: romanize };
}

export function queueStyles(settings, scopeOwner, choices) {
    const all = Object.assign({}, settings.pendingOnboardingStyles);
    all[scopeOwner] = Object.assign({}, choices);
    return { pendingOnboardingStyles: all };
}

export function dropStyles(settings, scopeOwner) {
    const all = Object.assign({}, settings.pendingOnboardingStyles);
    delete all[scopeOwner];
    return { pendingOnboardingStyles: all };
}

// Sign-out and account switches drop anything still waiting to be sent.
export const clearPending = () => ({
    pendingOnboardingStyles: null,
    pendingOnboardingScriptOwner: null,
    pendingOnboardingRomanize: null,
});
