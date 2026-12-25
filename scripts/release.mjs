import { execFileSync } from "node:child_process";
import fs from "node:fs";
import path from "node:path";
import { pathToFileURL } from "node:url";

export const DEFAULT_REPO_URL = "https://github.com/prathamdby/kivi-linux-desktop";
export const RELEASE_FILES = ["CMakeLists.txt", "packaging/PKGBUILD", "CHANGELOG.md"];
export const SHIPPED_PREFIXES = ["src/", "share/", "packaging/"];
export const SHIPPED_EXACT_PATHS = new Set([
  "CMakeLists.txt",
  "README.md",
  "LICENSE",
  "NOTICE",
]);
export const SECTION_ORDER = [
  "Breaking changes",
  "Security",
  "Upgrade notes",
  "Added",
  "Fixed",
  "Performance",
  "Changed",
  "Maintenance",
  "Documentation",
];

const STABLE_SEMVER_RE = /^(0|[1-9]\d*)\.(0|[1-9]\d*)\.(0|[1-9]\d*)$/;
const STABLE_TAG_RE = /^v(0|[1-9]\d*)\.(0|[1-9]\d*)\.(0|[1-9]\d*)$/;
const CONVENTIONAL_SUBJECT_RE = /^(feat|fix|refactor|docs|test|style|chore|perf): (.+)$/;
const VALID_BUMPS = new Set(["auto", "patch", "minor", "major"]);
const BUMP_RANK = { none: 0, patch: 1, minor: 2, major: 3 };
const MAX_GITHUB_RELEASE_BODY_CHARS = 120_000;
const CMAKE_PROJECT_RE = /^project\(\s*kivi\s+VERSION\s+([^\s)]+)([^)]*)\)/m;
const PKGBUILD_VER_RE = /^pkgver=(?:"([^"]+)"|'([^']+)'|([^\s#]+))\s*$/m;
const PKGBUILD_REL_RE = /^pkgrel=(?:"?([1-9]\d*)"?)\s*$/m;

function git(repoDir, args, options = {}) {
  return execFileSync("git", ["-c", "core.quotepath=false", ...args], {
    cwd: repoDir,
    encoding: "utf8",
    maxBuffer: 50 * 1024 * 1024,
    stdio: ["ignore", "pipe", "pipe"],
    ...options,
  });
}

function gitOk(repoDir, args) {
  try {
    git(repoDir, args);
    return true;
  } catch {
    return false;
  }
}

function gitShowOptional(repoDir, spec) {
  try {
    return git(repoDir, ["show", spec]);
  } catch {
    return null;
  }
}

export function parseSemver(version) {
  if (typeof version !== "string") return null;
  const match = version.match(STABLE_SEMVER_RE);
  if (!match) return null;
  return {
    major: Number(match[1]),
    minor: Number(match[2]),
    patch: Number(match[3]),
  };
}

export function compareSemver(a, b) {
  const pa = parseSemver(a);
  const pb = parseSemver(b);
  if (!pa || !pb) {
    throw new Error(`Invalid semantic version comparison: ${String(a)} vs ${String(b)}`);
  }
  if (pa.major !== pb.major) return pa.major - pb.major;
  if (pa.minor !== pb.minor) return pa.minor - pb.minor;
  return pa.patch - pb.patch;
}

function validateReleaseDate(dateStr) {
  if (!/^\d{4}-\d{2}-\d{2}$/.test(dateStr)) {
    throw new Error(`Invalid release date '${dateStr}': expected YYYY-MM-DD`);
  }
  const [y, m, d] = dateStr.split("-").map(Number);
  const parsed = new Date(Date.UTC(y, m - 1, d));
  if (
    parsed.getUTCFullYear() !== y ||
    parsed.getUTCMonth() !== m - 1 ||
    parsed.getUTCDate() !== d
  ) {
    throw new Error(`Invalid calendar date '${dateStr}'`);
  }
  return dateStr;
}

function todayUtcDate() {
  return new Date().toISOString().slice(0, 10);
}

export function parseReleaseArgs(argv) {
  const parsed = {
    action: "plan",
    dryRun: false,
    write: false,
    firstRelease: false,
    bump: "auto",
    outputJson: false,
    candidateSha: "HEAD",
    releaseDate: todayUtcDate(),
    repoDir: process.cwd(),
    repoUrl: DEFAULT_REPO_URL,
    verifyTag: null,
    mainRef: "HEAD",
    expectedParent: null,
    expectedTree: null,
    version: null,
    packageName: null,
    sha256: null,
    previousRef: null,
    checkLatestVersion: null,
    resumeTag: null,
    releaseState: "missing",
  };

  for (let i = 0; i < argv.length; i += 1) {
    const flag = argv[i];
    if (flag === "--dry-run") {
      parsed.dryRun = true;
    } else if (flag === "--write") {
      parsed.write = true;
    } else if (flag === "--output-json") {
      parsed.outputJson = true;
    } else if (flag === "--first-release") {
      parsed.firstRelease = true;
    } else if (flag === "--bump") {
      const val = argv[++i];
      if (val === undefined || !VALID_BUMPS.has(val)) {
        throw new Error(
          `Invalid --bump value '${String(val)}': expected auto, patch, minor, or major`,
        );
      }
      parsed.bump = val;
    } else if (flag === "--candidate") {
      const val = argv[++i];
      if (!val || val.startsWith("--")) throw new Error("Missing value for --candidate");
      parsed.candidateSha = val;
    } else if (flag === "--date") {
      const val = argv[++i];
      if (!val || val.startsWith("--")) throw new Error("Missing value for --date");
      parsed.releaseDate = validateReleaseDate(val);
    } else if (flag === "--repo-dir") {
      const val = argv[++i];
      if (!val || val.startsWith("--")) throw new Error("Missing value for --repo-dir");
      parsed.repoDir = path.resolve(val);
    } else if (flag === "--repo-url") {
      const val = argv[++i];
      if (!val || val.startsWith("--")) throw new Error("Missing value for --repo-url");
      parsed.repoUrl = val.replace(/\/+$/, "");
    } else if (flag === "--verify-tag") {
      const val = argv[++i];
      if (!val || val.startsWith("--")) throw new Error("Missing value for --verify-tag");
      parsed.action = "verify-tag";
      parsed.verifyTag = val;
    } else if (flag === "--main-ref") {
      const val = argv[++i];
      if (!val || val.startsWith("--")) throw new Error("Missing value for --main-ref");
      parsed.mainRef = val;
    } else if (flag === "--expected-parent") {
      const val = argv[++i];
      if (!val || val.startsWith("--")) throw new Error("Missing value for --expected-parent");
      parsed.expectedParent = val;
    } else if (flag === "--expected-tree") {
      const val = argv[++i];
      if (!val || val.startsWith("--")) throw new Error("Missing value for --expected-tree");
      parsed.expectedTree = val;
    } else if (flag === "--release-notes") {
      parsed.action = "release-notes";
    } else if (flag === "--version") {
      const val = argv[++i];
      if (!val || val.startsWith("--")) throw new Error("Missing value for --version");
      parsed.version = val;
    } else if (flag === "--package") {
      const val = argv[++i];
      if (!val || val.startsWith("--")) throw new Error("Missing value for --package");
      parsed.packageName = val;
    } else if (flag === "--sha256") {
      const val = argv[++i];
      if (!val || val.startsWith("--")) throw new Error("Missing value for --sha256");
      parsed.sha256 = val;
    } else if (flag === "--previous-ref") {
      const val = argv[++i];
      if (!val || val.startsWith("--")) throw new Error("Missing value for --previous-ref");
      parsed.previousRef = val;
    } else if (flag === "--check-latest") {
      const val = argv[++i];
      if (!val || val.startsWith("--")) throw new Error("Missing value for --check-latest");
      parsed.action = "check-latest";
      parsed.checkLatestVersion = val;
    } else if (flag === "--resume-plan") {
      parsed.action = "resume-plan";
    } else if (flag === "--tag") {
      const val = argv[++i];
      if (!val || val.startsWith("--")) throw new Error("Missing value for --tag");
      parsed.resumeTag = val;
    } else if (flag === "--release-state") {
      const val = argv[++i];
      if (!val || val.startsWith("--")) throw new Error("Missing value for --release-state");
      parsed.releaseState = val;
    } else {
      throw new Error(`Unknown argument: ${flag}`);
    }
  }

  if (parsed.dryRun && parsed.write) {
    throw new Error("Cannot combine --dry-run and --write");
  }
  if (!parsed.dryRun && !parsed.write && parsed.action === "plan") {
    parsed.dryRun = true;
  }
  if (parsed.firstRelease && parsed.bump !== "auto") {
    throw new Error("Cannot combine --first-release with a manual --bump");
  }

  return parsed;
}

export function readVersionsFromText(cmakeText, pkgbuildText) {
  const cmakeMatches = [...cmakeText.matchAll(new RegExp(CMAKE_PROJECT_RE.source, "gm"))];
  if (cmakeMatches.length !== 1) {
    throw new Error("Malformed CMakeLists.txt: expected one project(kivi VERSION X.Y.Z ...) line");
  }
  const cmakeVersion = cmakeMatches[0][1];
  const verMatch = pkgbuildText.match(PKGBUILD_VER_RE);
  if (!verMatch) {
    throw new Error("Malformed packaging/PKGBUILD: missing pkgver");
  }
  const pkgbuildVersion = verMatch[1] ?? verMatch[2] ?? verMatch[3];
  const relMatch = pkgbuildText.match(PKGBUILD_REL_RE);
  if (!relMatch) {
    throw new Error("Malformed packaging/PKGBUILD: missing pkgrel");
  }
  if (!parseSemver(cmakeVersion)) {
    throw new Error(`Invalid CMakeLists.txt version: ${String(cmakeVersion)}`);
  }
  if (!parseSemver(pkgbuildVersion)) {
    throw new Error(`Invalid packaging/PKGBUILD pkgver: ${String(pkgbuildVersion)}`);
  }
  if (cmakeVersion !== pkgbuildVersion) {
    throw new Error(
      `Inconsistent starting versions: CMakeLists.txt=${cmakeVersion}, packaging/PKGBUILD=${pkgbuildVersion}`,
    );
  }
  return {
    version: cmakeVersion,
    pkgrel: relMatch[1],
    cmakeVersion,
    pkgbuildVersion,
  };
}

export function updateVersionText(cmakeText, pkgbuildText, version) {
  if (!parseSemver(version)) {
    throw new Error(`Invalid version: ${String(version)}`);
  }
  const nextCmake = cmakeText.replace(
    CMAKE_PROJECT_RE,
    (_line, _oldVersion, suffix) => `project(kivi VERSION ${version}${suffix})`,
  );
  const nextPkgbuild = pkgbuildText
    .replace(PKGBUILD_VER_RE, `pkgver=${version}`)
    .replace(PKGBUILD_REL_RE, "pkgrel=1");
  const checked = readVersionsFromText(nextCmake, nextPkgbuild);
  if (checked.version !== version || checked.pkgrel !== "1") {
    throw new Error(`Failed to update release version files to ${version}`);
  }
  return { cmakeText: nextCmake, pkgbuildText: nextPkgbuild };
}

export function readVersionFiles(repoDir) {
  const cmakeText = fs.readFileSync(path.join(repoDir, "CMakeLists.txt"), "utf8");
  const pkgbuildText = fs.readFileSync(path.join(repoDir, "packaging", "PKGBUILD"), "utf8");
  return readVersionsFromText(cmakeText, pkgbuildText);
}

function listAllStableTags(repoDir) {
  const raw = git(repoDir, ["tag", "--list"]).trim();
  if (raw.length === 0) return [];
  return raw
    .split("\n")
    .map((line) => line.trim())
    .filter((tag) => STABLE_TAG_RE.test(tag))
    .toSorted((a, b) => compareSemver(a.slice(1), b.slice(1)));
}

function listMergedStableTags(repoDir, candidateSha) {
  const raw = git(repoDir, ["tag", "--merged", candidateSha]).trim();
  if (raw.length === 0) return [];
  return raw
    .split("\n")
    .map((line) => line.trim())
    .filter((tag) => STABLE_TAG_RE.test(tag))
    .toSorted((a, b) => compareSemver(a.slice(1), b.slice(1)));
}

function rootCommit(repoDir, sha) {
  const raw = git(repoDir, ["rev-list", "--max-parents=0", sha]).trim();
  if (raw.length === 0) {
    throw new Error(`Cannot find root commit for ${sha}`);
  }
  return raw.split("\n")[0].trim();
}

export function resolveReleaseBase({
  repoDir,
  candidateSha,
  firstRelease = false,
  bump = "auto",
}) {
  const resolvedCandidate = git(repoDir, [
    "rev-parse",
    "--verify",
    `${candidateSha}^{commit}`,
  ]).trim();
  const cmakeText = gitShowOptional(repoDir, `${resolvedCandidate}:CMakeLists.txt`);
  const pkgbuildText = gitShowOptional(repoDir, `${resolvedCandidate}:packaging/PKGBUILD`);
  if (cmakeText === null || pkgbuildText === null) {
    throw new Error("Missing CMakeLists.txt or packaging/PKGBUILD at candidate commit");
  }
  const { version: currentVersion } = readVersionsFromText(cmakeText, pkgbuildText);

  const allStableTags = listAllStableTags(repoDir);
  const mergedStableTags = listMergedStableTags(repoDir, resolvedCandidate);

  if (firstRelease) {
    if (bump !== "auto") {
      throw new Error("Cannot combine first release with a manual bump");
    }
    if (allStableTags.length > 0) {
      throw new Error(
        `Cannot publish the first release: stable release tag(s) already exist (${allStableTags.join(", ")})`,
      );
    }
    return {
      status: "first_release",
      candidateSha: resolvedCandidate,
      previousRef: rootCommit(repoDir, resolvedCandidate),
      previousVersion: currentVersion,
      currentVersion,
      allStableTags,
    };
  }

  if (allStableTags.length === 0) {
    if (bump !== "auto") {
      throw new Error(
        "Cannot perform a manual bump before the first release. Dispatch with first_release=true first.",
      );
    }
    return {
      status: "first_release_pending",
      candidateSha: resolvedCandidate,
      previousRef: rootCommit(repoDir, resolvedCandidate),
      previousVersion: currentVersion,
      currentVersion,
      allStableTags,
    };
  }

  if (mergedStableTags.length === 0) {
    throw new Error(
      `Stable release tags exist (${allStableTags.join(", ")}) but none are ancestors of ${resolvedCandidate}`,
    );
  }

  const latestMergedTag = mergedStableTags[mergedStableTags.length - 1];
  const latestMergedVersion = latestMergedTag.slice(1);

  const highestOverallTag = allStableTags[allStableTags.length - 1];
  if (highestOverallTag !== latestMergedTag) {
    throw new Error(
      `Highest stable tag ${highestOverallTag} is not an ancestor of candidate ${resolvedCandidate} (latest merged is ${latestMergedTag})`,
    );
  }

  if (latestMergedVersion !== currentVersion) {
    throw new Error(
      `Version disagreement: latest tag ${latestMergedTag} does not match CMakeLists.txt and packaging/PKGBUILD version ${currentVersion}`,
    );
  }

  return {
    status: "release",
    candidateSha: resolvedCandidate,
    previousRef: latestMergedTag,
    previousVersion: latestMergedVersion,
    currentVersion,
    allStableTags,
  };
}

function parseNameStatusZ(raw) {
  const entries = [];
  if (raw.length === 0) return entries;
  const parts = raw.split("\0");
  let idx = 0;
  while (idx < parts.length) {
    const statusToken = parts[idx];
    if (!statusToken) {
      idx += 1;
      continue;
    }
    const code = statusToken[0];
    if (code === "R" || code === "C") {
      const oldPath = parts[idx + 1] ?? "";
      const newPath = parts[idx + 2] ?? "";
      entries.push({ status: code, paths: [oldPath, newPath].filter(Boolean) });
      idx += 3;
    } else {
      const filePath = parts[idx + 1] ?? "";
      entries.push({ status: code, paths: [filePath].filter(Boolean) });
      idx += 2;
    }
  }
  return entries;
}

export function loadReleaseCommits(repoDir, previousRef, candidateSha) {
  const revList = git(repoDir, [
    "rev-list",
    "--no-merges",
    "--reverse",
    "--topo-order",
    `${previousRef}..${candidateSha}`,
  ]).trim();
  if (revList.length === 0) return [];
  const shas = revList
    .split("\n")
    .map((s) => s.trim())
    .filter(Boolean);
  const commits = [];

  for (const sha of shas) {
    const metaRaw = git(repoDir, ["show", "--no-patch", "--format=%H%x00%s%x00%b", sha]);
    const firstSep = metaRaw.indexOf("\0");
    const secondSep = metaRaw.indexOf("\0", firstSep + 1);
    const fullSha = metaRaw.slice(0, firstSep).trim();
    const subject = metaRaw.slice(firstSep + 1, secondSep);
    const body = metaRaw.slice(secondSep + 1);

    const diffRaw = git(repoDir, [
      "diff-tree",
      "-r",
      "--no-commit-id",
      "--name-status",
      "-M",
      "-z",
      "--root",
      sha,
    ]);
    const changes = parseNameStatusZ(diffRaw);
    const paths = [];
    for (const change of changes) {
      for (const p of change.paths) {
        if (!paths.includes(p)) paths.push(p);
      }
    }

    commits.push({
      sha: fullSha,
      subject,
      body,
      paths,
      changes,
    });
  }

  return commits;
}

export function isShippedPath(filePath) {
  return SHIPPED_PREFIXES.some((prefix) => filePath.startsWith(prefix)) ||
    SHIPPED_EXACT_PATHS.has(filePath);
}

export function parseCommitRecord(commit) {
  const subject = commit.subject.trim();
  const match = subject.match(CONVENTIONAL_SUBJECT_RE);
  const conforming = Boolean(match);
  const type = match ? match[1] : null;
  const description = match ? match[2].trim() : subject;

  const bullets = [];
  let current = null;
  for (const rawLine of commit.body.replaceAll("\r\n", "\n").replaceAll("\r", "\n").split("\n")) {
    if (rawLine.startsWith("- ")) {
      current = { text: rawLine.slice(2).trim() };
      bullets.push(current);
    } else if (rawLine.startsWith("  ") && current !== null) {
      const cont = rawLine.trim();
      if (cont.length > 0) {
        current.text = current.text.length > 0 ? `${current.text} ${cont}` : cont;
      }
    } else {
      current = null;
    }
  }

  const breaking = [];
  const upgrade = [];
  const security = [];
  const emptyDesignatedBullets = [];

  for (const bullet of bullets) {
    const designated = bullet.text.match(/^(Breaking|Upgrade|Security):(.*)$/);
    if (!designated) continue;
    const label = designated[1];
    const value = designated[2].trim();
    if (value.length === 0) {
      emptyDesignatedBullets.push(label);
      continue;
    }
    if (label === "Breaking") breaking.push(value);
    else if (label === "Upgrade") upgrade.push(value);
    else if (label === "Security") security.push(value);
  }

  return {
    sha: commit.sha,
    subject,
    conforming,
    type,
    description,
    breaking,
    upgrade,
    security,
    emptyDesignatedBullets,
  };
}

export function classifyCommit(commit) {
  let relevant = false;
  for (const filePath of commit.paths) {
    if (isShippedPath(filePath)) {
      relevant = true;
      break;
    }
  }

  const parsed = parseCommitRecord(commit);

  if (!relevant) {
    return {
      relevant: false,
      parsed,
      entries: [],
      hasBreaking: false,
      hasFeature: false,
      hasPatchSignal: false,
      unclassified: false,
    };
  }

  if (parsed.emptyDesignatedBullets.length > 0) {
    throw new Error(
      `Commit ${commit.sha.slice(0, 7)} contains empty designated release bullet(s): ${parsed.emptyDesignatedBullets.join(", ")}`,
    );
  }

  const entries = [];
  let hasBreaking = parsed.breaking.length > 0;
  let hasFeature = false;
  let hasPatchSignal = parsed.upgrade.length > 0 || parsed.security.length > 0;
  let primarySection = null;
  let unclassified = false;

  if (parsed.conforming) {
    if (parsed.type === "feat") {
      primarySection = "Added";
      hasFeature = true;
    } else if (parsed.type === "fix") {
      primarySection = "Fixed";
      hasPatchSignal = true;
    } else if (parsed.type === "perf") {
      primarySection = "Performance";
      hasPatchSignal = true;
    } else if (parsed.type === "refactor") {
      primarySection = "Changed";
    } else if (parsed.type === "chore") {
      primarySection = "Maintenance";
    } else if (parsed.type === "docs") {
      primarySection = "Documentation";
    } else if (parsed.type === "test" || parsed.type === "style") {
      primarySection = "Maintenance";
    }
  } else {
    primarySection = "Changed";
    unclassified = true;
  }

  if (primarySection !== null) {
    entries.push({
      section: primarySection,
      text: parsed.description,
      sha: commit.sha,
      capitalize: true,
    });
  }

  for (const text of parsed.breaking) {
    entries.push({ section: "Breaking changes", text, sha: commit.sha, capitalize: false });
  }
  for (const text of parsed.security) {
    entries.push({ section: "Security", text, sha: commit.sha, capitalize: false });
  }
  for (const text of parsed.upgrade) {
    entries.push({ section: "Upgrade notes", text, sha: commit.sha, capitalize: false });
  }

  return {
    relevant: true,
    parsed,
    entries,
    hasBreaking,
    hasFeature,
    hasPatchSignal,
    unclassified,
  };
}

export function computeNextVersion({
  currentVersion,
  hasBreaking,
  hasFeature,
  hasPatchSignal,
  hasAnyRelevantChange,
  manualBump = "auto",
  firstRelease = false,
}) {
  if (!VALID_BUMPS.has(manualBump)) {
    throw new Error(`Invalid bump mode: ${manualBump}`);
  }
  const parsed = parseSemver(currentVersion);
  if (!parsed) {
    throw new Error(`Invalid current version: ${String(currentVersion)}`);
  }

  if (firstRelease) {
    if (manualBump !== "auto") {
      throw new Error("First release cannot be combined with a manual bump");
    }
    return { version: currentVersion, bump: "first" };
  }

  let autoBump = "none";
  if (parsed.major === 0) {
    if (hasBreaking || hasFeature) autoBump = "minor";
    else if (hasPatchSignal) autoBump = "patch";
  } else {
    if (hasBreaking) autoBump = "major";
    else if (hasFeature) autoBump = "minor";
    else if (hasPatchSignal) autoBump = "patch";
  }

  let effectiveBump = autoBump;
  if (manualBump !== "auto") {
    if (!hasAnyRelevantChange) {
      throw new Error(
        `Cannot apply manual '${manualBump}' bump: release range contains no releasable changes`,
      );
    }
    effectiveBump = BUMP_RANK[manualBump] > BUMP_RANK[autoBump] ? manualBump : autoBump;
  }

  if (effectiveBump === "none") {
    return null;
  }

  if (effectiveBump === "major") {
    return { version: `${parsed.major + 1}.0.0`, bump: "major" };
  }
  if (effectiveBump === "minor") {
    return { version: `${parsed.major}.${parsed.minor + 1}.0`, bump: "minor" };
  }
  return { version: `${parsed.major}.${parsed.minor}.${parsed.patch + 1}`, bump: "patch" };
}

function escapePlainSegment(segment) {
  let out = segment
    .replaceAll("\\", "\\\\")
    .replaceAll("&", "&amp;")
    .replaceAll("<", "&lt;")
    .replaceAll(">", "&gt;")
    .replaceAll("[", "\\[")
    .replaceAll("]", "\\]");
  out = out.replace(/(^|[\s(])@([A-Za-z0-9](?:[A-Za-z0-9-]{0,37}[A-Za-z0-9])?)\b/g, "$1`@$2`");
  return out;
}

function stripControlChars(text) {
  let out = "";
  for (const ch of text) {
    const code = ch.charCodeAt(0);
    if ((code >= 0x00 && code <= 0x1f) || (code >= 0x7f && code <= 0x9f)) continue;
    out += ch;
  }
  return out;
}

export function sanitizeMarkdownText(raw, options = {}) {
  let cleaned = stripControlChars(
    String(raw)
      .replaceAll("\r\n", "\n")
      .replaceAll("\r", "\n")
      .replace(/[\n\t]+/g, " "),
  )
    .replaceAll("\u2014", ", ")
    .replaceAll("\u2013", "-")
    .replaceAll("\u2018", "'")
    .replaceAll("\u2019", "'")
    .replaceAll("\u201c", '"')
    .replaceAll("\u201d", '"')
    .replace(/^#+\s+/, "")
    .replace(/\s+/g, " ")
    .trim();

  if (options.capitalize && /^[a-z]/.test(cleaned)) {
    cleaned = cleaned[0].toUpperCase() + cleaned.slice(1);
  }

  let result = "";
  let idx = 0;
  while (idx < cleaned.length) {
    const tick = cleaned.indexOf("`", idx);
    if (tick === -1) {
      result += escapePlainSegment(cleaned.slice(idx));
      break;
    }
    const endTick = cleaned.indexOf("`", tick + 1);
    if (endTick === -1) {
      result += escapePlainSegment(cleaned.slice(idx, tick));
      result += "\\`";
      idx = tick + 1;
    } else {
      result += escapePlainSegment(cleaned.slice(idx, tick));
      result += cleaned.slice(tick, endTick + 1);
      idx = endTick + 1;
    }
  }

  return result;
}

export function renderReleaseNotes({
  entries,
  repoUrl = DEFAULT_REPO_URL,
  emptyFirstRelease = false,
}) {
  const sections = new Map();
  for (const name of SECTION_ORDER) {
    sections.set(name, []);
  }

  for (const entry of entries) {
    const list = sections.get(entry.section);
    if (!list) continue;
    const safeText = sanitizeMarkdownText(entry.text, { capitalize: entry.capitalize !== false });
    const shortSha = entry.sha.slice(0, 7);
    list.push(`- ${safeText} ([\`${shortSha}\`](${repoUrl}/commit/${entry.sha}))`);
  }

  if (emptyFirstRelease && entries.length === 0) {
    sections
      .get("Added")
      .push("- Publish the first Kivi Linux Desktop release as an x86_64 Arch package.");
  }

  const blocks = [];
  for (const name of SECTION_ORDER) {
    const items = sections.get(name);
    if (!items || items.length === 0) continue;
    blocks.push(`### ${name}\n\n${items.join("\n")}`);
  }

  return blocks.join("\n\n");
}

export function renderChangelog(
  existingContent,
  { version, previousRef, releaseDate, notes, repoUrl = DEFAULT_REPO_URL },
) {
  const normalized = existingContent.replaceAll("\r\n", "\n");
  if (!/^# Changelog$/m.test(normalized)) {
    throw new Error("Malformed CHANGELOG.md: missing '# Changelog' heading");
  }
  const unreleasedMatches = [...normalized.matchAll(/^## \[Unreleased\]$/gm)];
  if (unreleasedMatches.length !== 1) {
    throw new Error("Malformed CHANGELOG.md: expected exactly one '## [Unreleased]' heading");
  }
  const duplicateHeadingRe = new RegExp(`^## \\[${version.replaceAll(".", "\\.")}\\]`, "m");
  if (duplicateHeadingRe.test(normalized)) {
    throw new Error(`Duplicate changelog release section for ${version}`);
  }
  const duplicateLinkRe = new RegExp(`^\\[${version.replaceAll(".", "\\.")}\\]:`, "m");
  if (duplicateLinkRe.test(normalized)) {
    throw new Error(`Duplicate changelog comparison link for ${version}`);
  }

  const unreleasedLinkMatch = normalized.match(/^\[Unreleased\]: .+$/m);
  if (!unreleasedLinkMatch || unreleasedLinkMatch.index === undefined) {
    throw new Error("Malformed CHANGELOG.md: missing '[Unreleased]:' comparison link");
  }

  const unreleasedHeading = unreleasedMatches[0];
  const headingEnd = unreleasedHeading.index + unreleasedHeading[0].length;
  const linksStart = unreleasedLinkMatch.index;
  if (linksStart < headingEnd) {
    throw new Error("Malformed CHANGELOG.md: '[Unreleased]:' link appears before heading");
  }

  const prefix = normalized.slice(0, headingEnd);
  const middle = normalized.slice(headingEnd, linksStart).trim();
  const existingLinksBlock = normalized.slice(linksStart).trimEnd();
  const existingLinkLines = existingLinksBlock.split("\n");
  const remainingLinks = existingLinkLines.slice(1);

  const tag = `v${version}`;
  const newSection = `## [${version}] - ${releaseDate}\n\n${notes.trim()}`;
  const bodyParts = [prefix, newSection];
  if (middle.length > 0) {
    bodyParts.push(middle);
  }

  const newLinks = [
    `[Unreleased]: ${repoUrl}/compare/${tag}...main`,
    `[${version}]: ${repoUrl}/compare/${previousRef}...${tag}`,
    ...remainingLinks,
  ];

  return `${bodyParts.join("\n\n")}\n\n${newLinks.join("\n")}\n`;
}

export function extractChangelogSection(changelogContent, version) {
  const normalized = changelogContent.replaceAll("\r\n", "\n");
  const headingRe = new RegExp(
    `^## \\[${version.replaceAll(".", "\\.")}\\](?: - \\d{4}-\\d{2}-\\d{2})?$`,
    "m",
  );
  const match = normalized.match(headingRe);
  if (!match || match.index === undefined) {
    throw new Error(`Release section for ${version} not found in CHANGELOG.md`);
  }
  const start = match.index + match[0].length;
  const rest = normalized.slice(start);
  const nextSection = rest.search(/^(?:## \[|\[Unreleased\]:)/m);
  const section = (nextSection === -1 ? rest : rest.slice(0, nextSection)).trim();

  const linkRe = new RegExp(`^\\[${version.replaceAll(".", "\\.")}\\]:\\s*(\\S+)$`, "m");
  const linkMatch = normalized.match(linkRe);
  return {
    heading: match[0],
    section,
    compareUrl: linkMatch ? linkMatch[1] : null,
  };
}

export function renderGithubReleaseBody({
  changelogContent,
  version,
  packageName,
  sha256,
  previousRef = "",
  repoUrl = DEFAULT_REPO_URL,
}) {
  const tag = `v${version}`;
  const { section, compareUrl } = extractChangelogSection(changelogContent, version);
  const resolvedCompareUrl =
    compareUrl ??
    (typeof previousRef === "string" && previousRef.length > 0
      ? `${repoUrl}/compare/${previousRef}...${tag}`
      : `${repoUrl}/releases/tag/${tag}`);
  const installUrl = `${repoUrl}/blob/${tag}/README.md#packaging`;
  const changelogUrl = `${repoUrl}/blob/${tag}/CHANGELOG.md`;

  const footer = [
    "### Arch package",
    "",
    `- Package: \`${packageName}\``,
    `- SHA-256: \`${sha256}\``,
    `- Architecture: \`x86_64\``,
    `- Checksums: \`${packageName}.sha256\``,
    `- Full diff: ${resolvedCompareUrl}`,
    `- Install guide: ${installUrl}`,
  ].join("\n");

  const fullBody = `${section}\n\n${footer}\n`;
  if (fullBody.length <= MAX_GITHUB_RELEASE_BODY_CHARS) {
    return fullBody;
  }

  return [
    `Release notes for ${tag} exceed GitHub's release body size limit. Read the full changelog at ${changelogUrl}.`,
    "",
    footer,
    "",
  ].join("\n");
}

export function planRelease({
  repoDir = process.cwd(),
  firstRelease = false,
  bump = "auto",
  candidateSha = "HEAD",
  releaseDate = todayUtcDate(),
  repoUrl = DEFAULT_REPO_URL,
} = {}) {
  validateReleaseDate(releaseDate);

  const base = resolveReleaseBase({
    repoDir,
    candidateSha,
    firstRelease,
    bump,
  });

  if (base.status === "first_release_pending") {
    return {
      shouldRelease: false,
      mode: "skip",
      firstReleasePending: true,
      previousVersion: base.previousVersion,
      previousRef: base.previousRef,
      candidateSha: base.candidateSha,
      reason: `First release pending: dispatch Release workflow with dry_run=false, bump=auto, first_release=true to publish v${base.currentVersion}`,
    };
  }

  const commits = loadReleaseCommits(repoDir, base.previousRef, base.candidateSha);
  const entries = [];
  const unclassifiedCommits = [];
  let relevantCommitCount = 0;
  let hasBreaking = false;
  let hasFeature = false;
  let hasPatchSignal = false;

  for (const commit of commits) {
    const classified = classifyCommit(commit);
    if (!classified.relevant) continue;
    relevantCommitCount += 1;
    if (classified.hasBreaking) hasBreaking = true;
    if (classified.hasFeature) hasFeature = true;
    if (classified.hasPatchSignal) hasPatchSignal = true;
    if (classified.unclassified) {
      unclassifiedCommits.push({ sha: commit.sha, subject: commit.subject });
    }
    entries.push(...classified.entries);
  }

  const next = computeNextVersion({
    currentVersion: base.currentVersion,
    hasBreaking,
    hasFeature,
    hasPatchSignal,
    hasAnyRelevantChange: relevantCommitCount > 0,
    manualBump: bump,
    firstRelease,
  });

  if (next === null) {
    return {
      shouldRelease: false,
      mode: "skip",
      firstReleasePending: false,
      previousVersion: base.previousVersion,
      previousRef: base.previousRef,
      candidateSha: base.candidateSha,
      relevantCommitCount,
      unclassifiedCommits,
      reason: "No releasable changes",
    };
  }

  const tag = `v${next.version}`;
  if (gitOk(repoDir, ["rev-parse", "--verify", "--quiet", `refs/tags/${tag}`])) {
    throw new Error(`Conflicting release tag already exists: ${tag}`);
  }

  const existingChangelog = gitShowOptional(repoDir, `${base.candidateSha}:CHANGELOG.md`);
  if (existingChangelog === null) {
    throw new Error("Missing CHANGELOG.md at candidate commit");
  }

  const notes = renderReleaseNotes({
    entries,
    repoUrl,
    emptyFirstRelease: firstRelease && entries.length === 0,
  });

  const changelog = renderChangelog(existingChangelog, {
    version: next.version,
    previousRef: base.previousRef,
    releaseDate,
    notes,
    repoUrl,
  });

  return {
    shouldRelease: true,
    mode: firstRelease ? "first_release" : "release",
    previousVersion: base.previousVersion,
    previousRef: base.previousRef,
    candidateSha: base.candidateSha,
    version: next.version,
    tag,
    bump: next.bump,
    releaseDate,
    relevantCommitCount,
    unclassifiedCommits,
    notes,
    changelog,
  };
}

export function applyRelease({ repoDir = process.cwd(), plan }) {
  if (!plan || !plan.shouldRelease) {
    throw new Error("Cannot apply release: plan indicates no release is required");
  }
  const status = git(repoDir, ["status", "--porcelain"]).trim();
  if (status.length > 0) {
    throw new Error("Write mode requires a clean working tree");
  }
  const headSha = git(repoDir, ["rev-parse", "HEAD"]).trim();
  if (headSha !== plan.candidateSha) {
    throw new Error(`HEAD (${headSha}) does not match planned candidateSha (${plan.candidateSha})`);
  }

  const cmakePath = path.join(repoDir, "CMakeLists.txt");
  const pkgbuildPath = path.join(repoDir, "packaging", "PKGBUILD");
  const changelogPath = path.join(repoDir, "CHANGELOG.md");

  const cmakeRaw = fs.readFileSync(cmakePath, "utf8");
  const pkgbuildRaw = fs.readFileSync(pkgbuildPath, "utf8");
  const changelogRaw = fs.readFileSync(changelogPath, "utf8");

  const { version: currentVersion } = readVersionsFromText(cmakeRaw, pkgbuildRaw);
  if (currentVersion !== plan.previousVersion) {
    throw new Error(
      `Working tree version (${currentVersion}) does not match planned previousVersion (${plan.previousVersion})`,
    );
  }

  const { cmakeText: nextCmake, pkgbuildText: nextPkgbuild } = updateVersionText(
    cmakeRaw,
    pkgbuildRaw,
    plan.version,
  );
  const nextChangelogText =
    typeof plan.changelog === "string"
      ? plan.changelog
      : renderChangelog(changelogRaw, {
          version: plan.version,
          previousRef: plan.previousRef,
          releaseDate: plan.releaseDate,
          notes: plan.notes,
          repoUrl: plan.repoUrl ?? DEFAULT_REPO_URL,
        });

  const writes = [
    [cmakePath, cmakeRaw, nextCmake],
    [pkgbuildPath, pkgbuildRaw, nextPkgbuild],
    [changelogPath, changelogRaw, nextChangelogText],
  ];
  const changedFiles = [];
  for (const [filePath, before, after] of writes) {
    if (before !== after) {
      fs.writeFileSync(filePath, after, "utf8");
      changedFiles.push(path.relative(repoDir, filePath).split(path.sep).join("/"));
    }
  }

  readVersionsFromText(fs.readFileSync(cmakePath, "utf8"), fs.readFileSync(pkgbuildPath, "utf8"));

  return {
    writtenFiles: [...RELEASE_FILES],
    changedFiles,
    version: plan.version,
    tag: plan.tag,
  };
}

export function verifyTaggedReleaseCommit({
  repoDir = process.cwd(),
  tag,
  mainRef = "HEAD",
  expectedParent = "",
  expectedTree = "",
}) {
  if (!STABLE_TAG_RE.test(tag)) {
    throw new Error(`Invalid stable release tag: ${String(tag)}`);
  }
  const version = tag.slice(1);
  if (!gitOk(repoDir, ["rev-parse", "--verify", "--quiet", `refs/tags/${tag}`])) {
    throw new Error(`Tag does not exist: ${tag}`);
  }
  const commitSha = git(repoDir, ["rev-parse", "--verify", `refs/tags/${tag}^{commit}`]).trim();
  const mainSha = git(repoDir, ["rev-parse", "--verify", `${mainRef}^{commit}`]).trim();

  if (!gitOk(repoDir, ["merge-base", "--is-ancestor", commitSha, mainSha])) {
    throw new Error(`Tagged commit ${commitSha} for ${tag} is not an ancestor of ${mainRef}`);
  }

  const subject = git(repoDir, ["show", "--no-patch", "--format=%s", commitSha]).trim();
  const expectedSubject = `chore: release ${tag}`;
  if (subject !== expectedSubject) {
    throw new Error(
      `Tagged commit ${commitSha} subject '${subject}' does not match expected '${expectedSubject}'`,
    );
  }

  const parents = git(repoDir, ["show", "--no-patch", "--format=%P", commitSha])
    .trim()
    .split(/\s+/)
    .filter(Boolean);
  if (parents.length !== 1) {
    throw new Error(`Tagged release commit ${commitSha} must have exactly one parent`);
  }
  if (
    typeof expectedParent === "string" &&
    expectedParent.length > 0 &&
    parents[0] !== expectedParent
  ) {
    throw new Error(
      `Tagged release commit parent ${parents[0]} does not match expected parent ${expectedParent}`,
    );
  }

  const treeSha = git(repoDir, ["rev-parse", `${commitSha}^{tree}`]).trim();
  if (typeof expectedTree === "string" && expectedTree.length > 0 && treeSha !== expectedTree) {
    throw new Error(
      `Tagged release commit tree ${treeSha} does not match expected verified tree ${expectedTree}`,
    );
  }

  const changedRaw = git(repoDir, [
    "diff-tree",
    "--no-commit-id",
    "--name-only",
    "-r",
    commitSha,
  ]).trim();
  const changedFiles = changedRaw
    .split("\n")
    .map((f) => f.trim())
    .filter(Boolean)
    .toSorted((a, b) => a.localeCompare(b));
  const unexpected = changedFiles.filter((file) => !RELEASE_FILES.includes(file));
  if (unexpected.length > 0) {
    throw new Error(
      `Tagged release commit ${commitSha} changed unexpected files: ${unexpected.join(", ")}`,
    );
  }
  if (!changedFiles.includes("CHANGELOG.md")) {
    throw new Error(`Tagged release commit ${commitSha} did not update CHANGELOG.md`);
  }

  const cmakeText = gitShowOptional(repoDir, `${commitSha}:CMakeLists.txt`);
  const pkgbuildText = gitShowOptional(repoDir, `${commitSha}:packaging/PKGBUILD`);
  const changelogText = gitShowOptional(repoDir, `${commitSha}:CHANGELOG.md`);
  if (cmakeText === null || pkgbuildText === null || changelogText === null) {
    throw new Error(`Tagged release commit ${commitSha} is missing required release files`);
  }

  const versions = readVersionsFromText(cmakeText, pkgbuildText);
  if (versions.version !== version) {
    throw new Error(
      `Tagged release commit ${commitSha} version (${versions.version}) does not match tag ${tag}`,
    );
  }
  if (versions.pkgrel !== "1") {
    throw new Error(
      `Tagged release commit ${commitSha} has pkgrel ${versions.pkgrel}, expected 1`,
    );
  }

  extractChangelogSection(changelogText, version);

  const commitIsoDate = git(repoDir, ["show", "--no-patch", "--format=%cI", commitSha]).trim();
  const commitTimestamp = new Date(commitIsoDate).toISOString();

  return {
    valid: true,
    tag,
    version,
    commitSha,
    parentSha: parents[0],
    treeSha,
    commitTimestamp,
  };
}

export function decideRecoveryAction({
  tagExists,
  tagMatchesRelease,
  githubReleaseState,
}) {
  if (githubReleaseState === "api_error") {
    throw new Error("External API lookup failed; refusing to assume release absence");
  }
  if (!tagExists) {
    return { action: "create_git_release" };
  }
  if (!tagMatchesRelease) {
    throw new Error("Existing tag conflicts with the verified release candidate");
  }
  if (githubReleaseState === "conflict") {
    throw new Error("Existing GitHub Release has conflicting state or metadata");
  }
  if (githubReleaseState === "missing") {
    return { action: "publish_github_release" };
  }
  if (githubReleaseState === "matching") {
    return { action: "noop_complete" };
  }
  throw new Error(`Unrecognized recovery state: ${String(githubReleaseState)}`);
}

export function planResumeRelease({
  repoDir,
  tag,
  mainRef = "HEAD",
  githubReleaseState = "missing",
}) {
  if (!tag) {
    throw new Error("--resume-plan requires --tag");
  }
  const verified = verifyTaggedReleaseCommit({
    repoDir,
    tag,
    mainRef,
  });
  const decision = decideRecoveryAction({
    tagExists: true,
    tagMatchesRelease: true,
    githubReleaseState,
  });
  if (decision.action === "noop_complete") {
    return {
      shouldResume: false,
      action: decision.action,
      tag: verified.tag,
      version: verified.version,
      candidateSha: verified.commitSha,
    };
  }
  const priorTags = listMergedStableTags(repoDir, verified.parentSha);
  const previousRef =
    priorTags.length > 0 ? priorTags[priorTags.length - 1] : rootCommit(repoDir, verified.parentSha);
  return {
    shouldResume: true,
    mode: "resume",
    action: decision.action,
    tag: verified.tag,
    version: verified.version,
    candidateSha: verified.commitSha,
    previousRef,
    releaseDate: verified.commitTimestamp.slice(0, 10),
    bump: "resume",
  };
}

export function shouldMarkLatest(version, stableTags) {
  if (!parseSemver(version)) {
    throw new Error(`Invalid semantic version: ${String(version)}`);
  }
  const versions = stableTags.filter((tag) => STABLE_TAG_RE.test(tag)).map((tag) => tag.slice(1));
  for (const other of versions) {
    if (compareSemver(other, version) > 0) {
      return false;
    }
  }
  return true;
}

function formatHumanSummary(plan) {
  if (!plan.shouldRelease) {
    return `Skip release: ${plan.reason}\n`;
  }
  const lines = [
    `Version: ${plan.version}`,
    `Tag: ${plan.tag}`,
    `Mode: ${plan.mode}`,
    `Bump: ${plan.bump}`,
    `Previous ref: ${plan.previousRef}`,
    `Candidate SHA: ${plan.candidateSha}`,
    `Release date: ${plan.releaseDate}`,
    `Relevant commits: ${plan.relevantCommitCount}`,
    "",
    plan.notes,
    "",
  ];
  return lines.join("\n");
}

function main() {
  const args = parseReleaseArgs(process.argv.slice(2));

  if (args.action === "verify-tag") {
    const verified = verifyTaggedReleaseCommit({
      repoDir: args.repoDir,
      tag: args.verifyTag,
      mainRef: args.mainRef,
      expectedParent: args.expectedParent,
      expectedTree: args.expectedTree,
    });
    process.stdout.write(
      args.outputJson
        ? `${JSON.stringify(verified)}\n`
        : `Verified ${verified.tag} (${verified.commitSha})\n`,
    );
    return;
  }

  if (args.action === "resume-plan") {
    const resume = planResumeRelease({
      repoDir: args.repoDir,
      tag: args.resumeTag,
      mainRef: args.mainRef,
      githubReleaseState: args.releaseState,
    });
    process.stdout.write(
      args.outputJson
        ? `${JSON.stringify(resume)}\n`
        : resume.shouldResume
          ? `Resume ${resume.tag} (${resume.candidateSha}) from ${resume.previousRef}\n`
          : `Complete ${resume.tag} (${resume.candidateSha})\n`,
    );
    return;
  }

  if (args.action === "check-latest") {
    const stableTags = listAllStableTags(args.repoDir);
    const latest = shouldMarkLatest(args.checkLatestVersion, stableTags);
    process.stdout.write(`${JSON.stringify({ latest })}\n`);
    return;
  }

  if (args.action === "release-notes") {
    if (!args.version || !args.packageName || !args.sha256) {
      throw new Error("--release-notes requires --version, --package, and --sha256");
    }
    if (!/^[0-9a-f]{64}$/.test(args.sha256)) {
      throw new Error(`Invalid --sha256: ${args.sha256}`);
    }
    const changelogContent = fs.readFileSync(path.join(args.repoDir, "CHANGELOG.md"), "utf8");
    const body = renderGithubReleaseBody({
      changelogContent,
      version: args.version,
      packageName: args.packageName,
      sha256: args.sha256,
      previousRef: args.previousRef,
      repoUrl: args.repoUrl,
    });
    process.stdout.write(body);
    return;
  }

  const plan = planRelease({
    repoDir: args.repoDir,
    firstRelease: args.firstRelease,
    bump: args.bump,
    candidateSha: args.candidateSha,
    releaseDate: args.releaseDate,
    repoUrl: args.repoUrl,
  });

  if (args.write && plan.shouldRelease) {
    applyRelease({ repoDir: args.repoDir, plan });
  }

  if (args.outputJson) {
    const jsonPlan = { ...plan };
    delete jsonPlan.changelog;
    process.stdout.write(`${JSON.stringify(jsonPlan)}\n`);
  } else {
    process.stdout.write(formatHumanSummary(plan));
  }
}

const isEntrypoint =
  process.argv[1] !== undefined &&
  import.meta.url === pathToFileURL(path.resolve(process.argv[1])).href;

if (isEntrypoint) {
  try {
    main();
  } catch (error) {
    process.stderr.write(`${error instanceof Error ? error.message : String(error)}\n`);
    process.exit(1);
  }
}
