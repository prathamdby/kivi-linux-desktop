import test from "node:test";
import assert from "node:assert/strict";
import { execFileSync } from "node:child_process";
import fs from "node:fs";
import os from "node:os";
import path from "node:path";
import { fileURLToPath, pathToFileURL } from "node:url";

const REPO_ROOT = path.resolve(path.dirname(fileURLToPath(import.meta.url)), "..");
const RELEASE_SCRIPT = path.join(REPO_ROOT, "scripts", "release.mjs");
const COMMIT_CHECKER_SCRIPT = path.join(REPO_ROOT, "scripts", "check-commit-messages.mjs");
const REPO_URL = "https://github.com/prathamdby/kivi-linux-desktop";
const SHA256 = "abcdef0123456789".repeat(4);
const releaseFns = await import(pathToFileURL(RELEASE_SCRIPT).href);

function gitEnv() {
  return {
    ...process.env,
    GIT_AUTHOR_NAME: "Test Maintainer",
    GIT_AUTHOR_EMAIL: "maintainer@example.com",
    GIT_COMMITTER_NAME: "Test Maintainer",
    GIT_COMMITTER_EMAIL: "maintainer@example.com",
    GIT_CONFIG_GLOBAL: "/dev/null",
    GIT_CONFIG_SYSTEM: "/dev/null",
  };
}

function runGit(cwd, args) {
  return execFileSync("git", args, {
    cwd,
    encoding: "utf8",
    env: gitEnv(),
    stdio: ["ignore", "pipe", "pipe"],
  }).trim();
}

function makeBaseCmake(version) {
  return [
    "cmake_minimum_required(VERSION 3.21)",
    `project(kivi VERSION ${version} LANGUAGES CXX)`,
    "",
    "add_executable(kivi src/index.cpp)",
    "",
  ].join("\n");
}

function makeBasePkgbuild(version, pkgrel = "1") {
  return [
    "pkgname=kivi",
    `pkgver=${version}`,
    `pkgrel=${pkgrel}`,
    "arch=('x86_64')",
    "url='https://github.com/prathamdby/kivi-linux-desktop'",
    'source=("$pkgname-$pkgver.tar.gz::$url/archive/refs/tags/v$pkgver.tar.gz")',
    "sha256sums=('SKIP')",
    "",
    "build() {",
    '  cd "kivi-linux-desktop-$pkgver"',
    "}",
    "",
  ].join("\n");
}

function makeBaseChangelog(anchorSha) {
  return [
    "# Changelog",
    "",
    "All notable changes to Kivi Linux Desktop are documented in this file.",
    "",
    "## [Unreleased]",
    "",
    `[Unreleased]: ${REPO_URL}/compare/${anchorSha}...main`,
    "",
  ].join("\n");
}

function createReleaseFixture(options = {}) {
  const dir = fs.mkdtempSync(path.join(os.tmpdir(), "kivi-release-"));
  const version = options.version ?? "0.1.0";
  const pkgrel = options.pkgrel ?? "1";
  runGit(dir, ["init", "-b", "main"]);

  const writeFiles = (files) => {
    for (const [rel, content] of Object.entries(files)) {
      const abs = path.join(dir, rel);
      if (content === null) {
        fs.rmSync(abs, { force: true });
      } else {
        fs.mkdirSync(path.dirname(abs), { recursive: true });
        fs.writeFileSync(abs, content, "utf8");
      }
    }
  };

  const commitFiles = (files, subject, body) => {
    writeFiles(files);
    runGit(dir, ["add", "-A"]);
    const args = ["commit", "-m", subject];
    if (body !== undefined && body.length > 0) {
      args.push("-m", body);
    }
    runGit(dir, args);
    return runGit(dir, ["rev-parse", "HEAD"]);
  };

  commitFiles(
    {
      "CMakeLists.txt": makeBaseCmake(version),
      "packaging/PKGBUILD": makeBasePkgbuild(version, pkgrel),
      "packaging/kivi.install": "post_install() {\n  true\n}\n",
      "src/index.cpp": "int main() { return 0; }\n",
      "share/kivi.desktop": "[Desktop Entry]\nName=Kivi\n",
      "README.md": "# Kivi Linux Desktop\n",
      "LICENSE": "MIT\n",
      "NOTICE": "Notices\n",
    },
    "feat: ship legacy feature before baseline",
  );

  writeFiles({ "CHANGELOG.md": makeBaseChangelog(runGit(dir, ["rev-parse", "HEAD"])) });
  runGit(dir, ["add", "CHANGELOG.md"]);
  runGit(dir, ["commit", "--amend", "--no-edit"]);
  writeFiles({ "CHANGELOG.md": makeBaseChangelog(runGit(dir, ["rev-parse", "HEAD"])) });
  runGit(dir, ["add", "CHANGELOG.md"]);
  runGit(dir, ["commit", "--amend", "--no-edit"]);
  const anchorSha = runGit(dir, ["rev-parse", "HEAD"]);

  return {
    dir,
    anchorSha,
    commitFiles,
    git: (args, cwd = dir) => runGit(cwd, args),
    cleanup: () => fs.rmSync(dir, { recursive: true, force: true }),
  };
}

function withReleaseFixture(options, fn) {
  const fixture = createReleaseFixture(options);
  try {
    fn(fixture);
  } finally {
    fixture.cleanup();
  }
}

function expectVerifyError(fixture, options, pattern) {
  assert.throws(
    () =>
      releaseFns.verifyTaggedReleaseCommit({
        repoDir: fixture.dir,
        tag: "v0.1.0",
        mainRef: "HEAD",
        ...options,
      }),
    pattern,
  );
}

function commitValidReleaseTag(fixture, releaseDate = "2026-12-17") {
  const plan = callReleaseModule("planRelease", [
    { repoDir: fixture.dir, firstRelease: true, releaseDate },
  ]);
  assert.equal(plan.ok, true);
  if (!plan.ok) throw new Error(plan.error);
  const applied = callReleaseModule("applyRelease", [
    { repoDir: fixture.dir, plan: plan.value },
  ]);
  assert.equal(applied.ok, true);
  fixture.git(["add", "-A"]);
  const tree = fixture.git(["write-tree"]);
  fixture.git(["commit", "-m", `chore: release ${plan.value.tag}`]);
  const parent = fixture.git(["rev-parse", "HEAD^"]);
  const sha = fixture.git(["rev-parse", "HEAD"]);
  fixture.git(["tag", "-a", plan.value.tag, "-m", `Release ${plan.value.tag}`]);
  return { plan: plan.value, parent, tree, sha };
}

function callReleaseModule(fnName, args) {
  try {
    const fn = releaseFns[fnName];
    if (fn === undefined) throw new Error(`Unknown release export: ${fnName}`);
    return { ok: true, value: fn(...args) };
  } catch (error) {
    return { ok: false, error: error instanceof Error ? error.message : String(error) };
  }
}

function runReleaseCli(args, cwd) {
  try {
    const stdout = execFileSync(process.execPath, [RELEASE_SCRIPT, ...args], {
      cwd,
      encoding: "utf8",
      stdio: ["ignore", "pipe", "pipe"],
    });
    return { status: 0, stdout, stderr: "" };
  } catch (error) {
    return {
      status: typeof error.status === "number" ? error.status : 1,
      stdout: error.stdout ?? "",
      stderr: error.stderr ?? "",
    };
  }
}

test("handles first-release baseline exclusion, empty baseline, and pending skip", () => {
  const fixture = createReleaseFixture();
  try {
    const emptyFirst = callReleaseModule("planRelease", [
      { repoDir: fixture.dir, firstRelease: true, releaseDate: "2026-12-17" },
    ]);
    assert.equal(emptyFirst.ok, true);
    if (emptyFirst.ok) {
      assert.equal(emptyFirst.value.shouldRelease, true);
      assert.equal(emptyFirst.value.mode, "first_release");
      assert.equal(emptyFirst.value.version, "0.1.0");
      assert.equal(emptyFirst.value.tag, "v0.1.0");
      assert.ok(!emptyFirst.value.notes.includes("legacy feature before baseline"));
      assert.ok(emptyFirst.value.notes.includes("first Kivi Linux Desktop release"));
    }

    const pendingSkip = callReleaseModule("planRelease", [
      { repoDir: fixture.dir, releaseDate: "2026-12-17" },
    ]);
    assert.equal(pendingSkip.ok, true);
    if (pendingSkip.ok) {
      assert.equal(pendingSkip.value.shouldRelease, false);
      assert.equal(pendingSkip.value.mode, "skip");
      assert.ok(pendingSkip.value.reason.toLowerCase().includes("first release"));
    }

    const firstSha = fixture.commitFiles(
      { "src/first.cpp": "int first = 1;\n" },
      "feat: add first module",
    );
    const withHistory = callReleaseModule("planRelease", [
      { repoDir: fixture.dir, firstRelease: true, releaseDate: "2026-12-17" },
    ]);
    assert.equal(withHistory.ok, true);
    if (withHistory.ok) {
      assert.equal(withHistory.value.shouldRelease, true);
      assert.equal(withHistory.value.version, "0.1.0");
      assert.equal(withHistory.value.tag, "v0.1.0");
      assert.ok(withHistory.value.notes.includes(firstSha.slice(0, 7)));
      assert.ok(withHistory.value.notes.includes("Add first module"));
      assert.ok(!withHistory.value.notes.includes("legacy feature before baseline"));
    }

    fixture.git(["tag", "-a", "v0.1.0", "-m", "Release v0.1.0"]);
    const alreadyTagged = callReleaseModule("planRelease", [
      { repoDir: fixture.dir, firstRelease: true, releaseDate: "2026-12-17" },
    ]);
    assert.equal(alreadyTagged.ok, false);
  } finally {
    fixture.cleanup();
  }
});

test("collects constituent commits across merge commits once in deterministic order and handles renames", () => {
  const fixture = createReleaseFixture();
  try {
    fixture.git(["checkout", "-b", "pr-one"]);
    const c1 = fixture.commitFiles(
      { "src/a.cpp": "int a = 1;\n", "src/shared.txt": "shared fixture text\n" },
      "feat: add first module",
    );
    fixture.git(["checkout", "main"]);
    fixture.git([
      "merge",
      "--no-ff",
      "pr-one",
      "-m",
      "Merge pull request #1 from example/pr-one",
    ]);

    fixture.git(["checkout", "-b", "pr-two"]);
    const c2 = fixture.commitFiles(
      { "src/a.cpp": null, "src/b.cpp": "int b = 2;\n" },
      "fix: rename runtime module",
    );
    fixture.git(["checkout", "-b", "pr-three", "pr-one"]);
    const c3 = fixture.commitFiles(
      { "src/c.cpp": "int c = 3;\n" },
      "perf: speed up lookup",
    );
    fixture.git(["checkout", "main"]);
    fixture.git([
      "merge",
      "--no-ff",
      "pr-two",
      "-m",
      "Merge pull request #2 from example/pr-two",
    ]);
    fixture.git([
      "merge",
      "--no-ff",
      "pr-three",
      "-m",
      "Merge pull request #3 from example/pr-three",
    ]);

    const c4 = fixture.commitFiles(
      { "src/shared.txt": null, "docs/shared.txt": "shared fixture text\n" },
      "refactor: move shipped fixture to docs",
    );
    const c5 = fixture.commitFiles(
      { "docs/shared.txt": null, "src/shared.txt": "shared fixture text\n" },
      "refactor: restore shipped fixture file",
    );

    fixture.git(["tag", "unrelated-tag"]);

    const planned = callReleaseModule("planRelease", [
      { repoDir: fixture.dir, firstRelease: true, releaseDate: "2026-12-17" },
    ]);
    assert.equal(planned.ok, true);
    if (planned.ok) {
      assert.equal(planned.value.shouldRelease, true);
      assert.equal(planned.value.relevantCommitCount, 5);
      assert.ok(planned.value.notes.includes(c1.slice(0, 7)));
      assert.ok(planned.value.notes.includes(c2.slice(0, 7)));
      assert.ok(planned.value.notes.includes(c3.slice(0, 7)));
      assert.ok(planned.value.notes.includes(c4.slice(0, 7)));
      assert.ok(planned.value.notes.includes(c5.slice(0, 7)));
      assert.ok(planned.value.notes.includes("Move shipped fixture to docs"));
      assert.ok(planned.value.notes.includes("Restore shipped fixture file"));
      assert.ok(!planned.value.notes.includes("Merge pull request"));
      assert.equal(planned.value.notes.split(c1).length - 1, 1);
    }

    const planAgain = callReleaseModule("planRelease", [
      { repoDir: fixture.dir, firstRelease: true, releaseDate: "2026-12-17" },
    ]);
    assert.equal(planAgain.ok && planned.ok && planAgain.value.notes === planned.value.notes, true);
  } finally {
    fixture.cleanup();
  }
});

test("filters unshipped paths while including mixed, documentation, and metadata commits", () => {
  const fixture = createReleaseFixture({ version: "0.2.0" });
  try {
    assert.equal(releaseFns.isShippedPath("src/a.cpp"), true);
    assert.equal(releaseFns.isShippedPath("share/kivi.desktop"), true);
    assert.equal(releaseFns.isShippedPath("packaging/PKGBUILD"), true);
    assert.equal(releaseFns.isShippedPath("packaging/kivi.install"), true);
    assert.equal(releaseFns.isShippedPath("CMakeLists.txt"), true);
    assert.equal(releaseFns.isShippedPath("README.md"), true);
    assert.equal(releaseFns.isShippedPath("LICENSE"), true);
    assert.equal(releaseFns.isShippedPath("NOTICE"), true);
    for (const excluded of [
      "docs/guide.md",
      "tests/foo.cpp",
      "scripts/helper.mjs",
      ".github/workflows/ci.yml",
      "bin/build",
      "CHANGELOG.md",
      "CONTRIBUTING.md",
      "SECURITY.md",
      "CODE_OF_CONDUCT.md",
      ".gitignore",
    ]) {
      assert.equal(releaseFns.isShippedPath(excluded), false, excluded);
    }

    fixture.git(["tag", "-a", "v0.2.0", "-m", "Release v0.2.0"]);

    fixture.commitFiles({ ".github/workflows/ci.yml": "name: CI\n" }, "feat: add internal workflow");
    fixture.commitFiles({ "scripts/helper.mjs": "export const x = 1;\n" }, "feat: add internal script");
    fixture.commitFiles({ "docs/guide.md": "# Guide\n" }, "feat: add internal guide");
    fixture.commitFiles({ "tests/foo.cpp": "int test() { return 0; }\n" }, "feat: add test helper");
    fixture.commitFiles({ "bin/helper": "#!/bin/sh\n" }, "feat: add local helper");
    fixture.commitFiles({ "CONTRIBUTING.md": "# Contributing\n" }, "feat: add contributing guide");

    const skipped = callReleaseModule("planRelease", [
      { repoDir: fixture.dir, releaseDate: "2026-12-24" },
    ]);
    assert.equal(skipped.ok, true);
    if (skipped.ok) {
      assert.equal(skipped.value.shouldRelease, false);
      assert.equal(skipped.value.mode, "skip");
      assert.equal(skipped.value.relevantCommitCount, 0);
    }

    fixture.commitFiles({ "README.md": "# Kivi Linux Desktop\nInstall steps.\n" }, "docs: clarify install steps");
    const manualDocs = callReleaseModule("planRelease", [
      { repoDir: fixture.dir, bump: "patch", releaseDate: "2026-12-24" },
    ]);
    assert.equal(manualDocs.ok, true);
    if (manualDocs.ok) {
      assert.equal(manualDocs.value.shouldRelease, true);
      assert.equal(manualDocs.value.version, "0.2.1");
      assert.equal(manualDocs.value.bump, "patch");
      assert.ok(manualDocs.value.notes.includes("### Documentation"));
      assert.ok(manualDocs.value.notes.includes("Clarify install steps"));
      assert.ok(!manualDocs.value.notes.includes("internal workflow"));
      assert.ok(!manualDocs.value.notes.includes("internal script"));
    }

    fixture.commitFiles(
      {
        "src/mixed.cpp": "int mixed = 1;\n",
        "docs/guide.md": "# Guide\nUpdated.\n",
      },
      "feat: add mixed runtime feature",
    );
    const mixedRelease = callReleaseModule("planRelease", [
      { repoDir: fixture.dir, releaseDate: "2026-12-24" },
    ]);
    assert.equal(mixedRelease.ok, true);
    if (mixedRelease.ok) {
      assert.equal(mixedRelease.value.shouldRelease, true);
      assert.equal(mixedRelease.value.version, "0.3.0");
      assert.equal(mixedRelease.value.bump, "minor");
      assert.ok(mixedRelease.value.notes.includes("Add mixed runtime feature"));
    }
  } finally {
    fixture.cleanup();
  }
});

test("treats shipped test and style commits as deferred maintenance notes", () => {
  withReleaseFixture({ version: "0.2.0" }, (fixture) => {
    fixture.git(["tag", "-a", "v0.2.0", "-m", "Release v0.2.0"]);
    fixture.commitFiles({ "src/style.cpp": "int s = 1;\n" }, "style: format shipped startup path");
    fixture.commitFiles({ "tests/helper.cpp": "int h = 1;\n" }, "test: add helper coverage");

    const auto = callReleaseModule("planRelease", [
      { repoDir: fixture.dir, releaseDate: "2026-12-24" },
    ]);
    assert.equal(auto.ok, true);
    if (auto.ok) {
      assert.equal(auto.value.shouldRelease, false);
      assert.equal(auto.value.relevantCommitCount, 1);
    }

    const manual = callReleaseModule("planRelease", [
      { repoDir: fixture.dir, bump: "patch", releaseDate: "2026-12-24" },
    ]);
    assert.equal(manual.ok, true);
    if (manual.ok) {
      assert.equal(manual.value.shouldRelease, true);
      assert.equal(manual.value.version, "0.2.1");
      assert.ok(manual.value.notes.includes("### Maintenance"));
      assert.ok(manual.value.notes.includes("Format shipped startup path"));
      assert.ok(!manual.value.notes.includes("add helper coverage"));
      assert.ok(manual.value.changelog.includes("## [0.2.1] - 2026-12-24"));
    }
  });
});

test("applies pre-1.0 vs 1.0+ semver rules, special bullets, deferred commits, nonconforming commits, and manual bump bounds", () => {
  const fixture = createReleaseFixture({ version: "0.3.0" });
  try {
    fixture.git(["tag", "-a", "v0.3.0", "-m", "Release v0.3.0"]);

    fixture.commitFiles({ "src/r.cpp": "int r = 1;\n" }, "refactor: simplify state");
    fixture.commitFiles({ "README.md": "# Kivi\nUpdated.\n" }, "docs: clarify worker drain");
    fixture.commitFiles({ "src/misc.cpp": "int x = 1;\n" }, "unconventional direct push");

    const deferredSkip = callReleaseModule("planRelease", [
      { repoDir: fixture.dir, releaseDate: "2026-12-24" },
    ]);
    assert.equal(deferredSkip.ok, true);
    if (deferredSkip.ok) {
      assert.equal(deferredSkip.value.shouldRelease, false);
      assert.equal(deferredSkip.value.unclassifiedCommits.length, 1);
    }

    const manualDeferred = callReleaseModule("planRelease", [
      { repoDir: fixture.dir, bump: "patch", releaseDate: "2026-12-24" },
    ]);
    assert.equal(manualDeferred.ok, true);
    if (manualDeferred.ok) {
      assert.equal(manualDeferred.value.shouldRelease, true);
      assert.equal(manualDeferred.value.version, "0.3.1");
      assert.ok(manualDeferred.value.notes.includes("### Changed"));
      assert.ok(manualDeferred.value.notes.includes("### Documentation"));
      assert.ok(manualDeferred.value.notes.includes("Unconventional direct push"));
    }

    fixture.commitFiles(
      { "src/breaking.cpp": "int b = 1;\n" },
      "feat: replace worker format",
      [
        "- Breaking: Remove the old worker configuration",
        "  across web and worker processes",
        "- Upgrade: Restart both processes together",
        "- Security: Redact nested token fields",
      ].join("\n"),
    );

    const pre1Breaking = callReleaseModule("planRelease", [
      { repoDir: fixture.dir, bump: "patch", releaseDate: "2026-12-24" },
    ]);
    assert.equal(pre1Breaking.ok, true);
    if (pre1Breaking.ok) {
      assert.equal(pre1Breaking.value.version, "0.4.0");
      assert.equal(pre1Breaking.value.bump, "minor");
      const notes = pre1Breaking.value.notes;
      assert.ok(
        notes.includes("Remove the old worker configuration across web and worker processes"),
      );
      assert.ok(notes.indexOf("### Breaking changes") < notes.indexOf("### Security"));
      assert.ok(notes.indexOf("### Security") < notes.indexOf("### Upgrade notes"));
      assert.ok(notes.indexOf("### Upgrade notes") < notes.indexOf("### Added"));
      assert.ok(notes.indexOf("### Added") < notes.indexOf("### Changed"));
      assert.ok(notes.indexOf("### Changed") < notes.indexOf("### Documentation"));
    }

    const explicitMajor = callReleaseModule("planRelease", [
      { repoDir: fixture.dir, bump: "major", releaseDate: "2026-12-24" },
    ]);
    assert.equal(explicitMajor.ok, true);
    if (explicitMajor.ok) {
      assert.equal(explicitMajor.value.version, "1.0.0");
      assert.equal(explicitMajor.value.bump, "major");
    }

    fixture.commitFiles(
      { "src/bad.cpp": "int bad = 1;\n" },
      "fix: empty bullet case",
      "- Security:   ",
    );
    const emptyBullet = callReleaseModule("planRelease", [
      { repoDir: fixture.dir, releaseDate: "2026-12-24" },
    ]);
    assert.equal(emptyBullet.ok, false);
  } finally {
    fixture.cleanup();
  }

  const post1 = createReleaseFixture({ version: "1.2.3" });
  try {
    post1.git(["tag", "-a", "v1.2.3", "-m", "Release v1.2.3"]);
    post1.commitFiles(
      { "src/api.cpp": "int v = 2;\n" },
      "refactor: change public contract",
      "- Breaking: Drop legacy payload format",
    );
    const post1Breaking = callReleaseModule("planRelease", [
      { repoDir: post1.dir, releaseDate: "2026-12-24" },
    ]);
    assert.equal(post1Breaking.ok, true);
    if (post1Breaking.ok) {
      assert.equal(post1Breaking.value.version, "2.0.0");
      assert.equal(post1Breaking.value.bump, "major");
    }
  } finally {
    post1.cleanup();
  }
});

test("updates CMakeLists.txt and packaging/PKGBUILD together and resets pkgrel to 1", () => {
  const fixture = createReleaseFixture({ version: "0.2.0", pkgrel: "3" });
  try {
    fixture.git(["tag", "-a", "v0.2.0", "-m", "Release v0.2.0"]);
    fixture.commitFiles({ "src/fix.cpp": "int fixed = 1;\n" }, "fix: repair sample");
    const plan = callReleaseModule("planRelease", [
      { repoDir: fixture.dir, releaseDate: "2026-12-24" },
    ]);
    assert.equal(plan.ok, true);
    if (!plan.ok) return;
    assert.equal(plan.value.version, "0.2.1");
    const applied = callReleaseModule("applyRelease", [{ repoDir: fixture.dir, plan: plan.value }]);
    assert.equal(applied.ok, true);
    if (applied.ok) {
      assert.deepEqual(
        applied.value.changedFiles.toSorted((a, b) => a.localeCompare(b)),
        ["CHANGELOG.md", "CMakeLists.txt", "packaging/PKGBUILD"],
      );
    }
    const cmake = fs.readFileSync(path.join(fixture.dir, "CMakeLists.txt"), "utf8");
    const pkgbuild = fs.readFileSync(path.join(fixture.dir, "packaging", "PKGBUILD"), "utf8");
    assert.ok(cmake.includes("project(kivi VERSION 0.2.1 LANGUAGES CXX)"));
    assert.ok(pkgbuild.includes("pkgver=0.2.1"));
    assert.ok(pkgbuild.includes("pkgrel=1"));
    assert.ok(pkgbuild.includes("$pkgname-$pkgver.tar.gz::$url/archive/refs/tags/v$pkgver.tar.gz"));
    const versions = releaseFns.readVersionFiles(fixture.dir);
    assert.equal(versions.version, "0.2.1");
    assert.equal(versions.pkgrel, "1");

    assert.throws(
      () =>
        releaseFns.readVersionsFromText(
          makeBaseCmake("0.2.1"),
          makeBasePkgbuild("0.2.2", "1"),
        ),
      /Inconsistent starting versions/,
    );
    assert.throws(
      () =>
        releaseFns.readVersionsFromText(
          makeBaseCmake("0.2"),
          makeBasePkgbuild("0.2", "1"),
        ),
      /Invalid CMakeLists.txt version/,
    );
  } finally {
    fixture.cleanup();
  }
});

test("renders safe changelogs, applies release files, guards dirty state, and serves CLI actions", () => {
  const fixture = createReleaseFixture();
  try {
    fixture.commitFiles(
      { "src/unsafe.cpp": "int u = 1;\n" },
      "feat: escape <script>alert(1)</script> [link](https://evil.test) \\[trick\\](https://evil.test) \u201cquoted\u201d \u2018ok\u2019 @someone \x07 end",
    );

    const firstPlan = callReleaseModule("planRelease", [
      {
        repoDir: fixture.dir,
        firstRelease: true,
        releaseDate: "2026-12-17",
      },
    ]);
    assert.equal(firstPlan.ok, true);
    if (!firstPlan.ok) return;

    assert.ok(!firstPlan.value.notes.includes("<script>"));
    assert.ok(!firstPlan.value.notes.includes("[link](https://evil.test)"));
    assert.ok(firstPlan.value.notes.includes("\\\\\\[trick\\\\\\](https://evil.test)"));
    assert.ok(firstPlan.value.notes.includes(`"quoted" 'ok'`));
    assert.ok(firstPlan.value.notes.includes("`@someone`"));
    assert.ok(!firstPlan.value.notes.includes("\x07"));

    const applied = callReleaseModule("applyRelease", [
      { repoDir: fixture.dir, plan: firstPlan.value },
    ]);
    assert.equal(applied.ok, true);
    if (applied.ok) {
      assert.deepEqual(applied.value.changedFiles, ["CHANGELOG.md"]);
    }

    const changedFiles = fixture
      .git(["diff", "--name-only"])
      .split("\n")
      .filter(Boolean)
      .toSorted((a, b) => a.localeCompare(b));
    assert.deepEqual(changedFiles, ["CHANGELOG.md"]);
    assert.equal(releaseFns.readVersionFiles(fixture.dir).version, "0.1.0");

    const dirtyRetry = callReleaseModule("applyRelease", [
      { repoDir: fixture.dir, plan: firstPlan.value },
    ]);
    assert.equal(dirtyRetry.ok, false);

    fixture.git(["add", "CHANGELOG.md"]);
    fixture.git(["commit", "-m", "chore: release v0.1.0"]);
    execFileSync(process.execPath, [COMMIT_CHECKER_SCRIPT, "--base", "HEAD^", "--head", "HEAD"], {
      cwd: fixture.dir,
      encoding: "utf8",
    });
    fixture.git(["tag", "-a", "v0.1.0", "-m", "Release v0.1.0"]);

    const v010Changelog = fs.readFileSync(path.join(fixture.dir, "CHANGELOG.md"), "utf8");
    const v010SectionStart = v010Changelog.indexOf("## [0.1.0]");
    const v010LinksStart = v010Changelog.indexOf("[Unreleased]:");
    const preservedV010Section = v010Changelog.slice(v010SectionStart, v010LinksStart);

    fixture.commitFiles({ "src/next.cpp": "int n = 1;\n" }, "fix: preserve history");
    const secondPlan = callReleaseModule("planRelease", [
      { repoDir: fixture.dir, releaseDate: "2026-12-24" },
    ]);
    assert.equal(secondPlan.ok, true);
    if (secondPlan.ok) {
      assert.equal(secondPlan.value.version, "0.1.1");
      assert.ok(secondPlan.value.changelog.includes(preservedV010Section));
      assert.ok(
        secondPlan.value.changelog.includes(
          `[Unreleased]: ${REPO_URL}/compare/v0.1.1...main`,
        ),
      );
      assert.ok(
        secondPlan.value.changelog.includes(
          `[0.1.1]: ${REPO_URL}/compare/v0.1.0...v0.1.1`,
        ),
      );
      assert.ok(
        secondPlan.value.changelog.includes(
          `[0.1.0]: ${REPO_URL}/compare/${fixture.anchorSha}...v0.1.0`,
        ),
      );
    }

    const duplicatePlan = callReleaseModule("renderChangelog", [
      v010Changelog,
      {
        version: "0.1.0",
        previousRef: fixture.anchorSha,
        releaseDate: "2026-12-24",
        notes: "### Fixed\n\n- Duplicate",
        repoUrl: REPO_URL,
      },
    ]);
    assert.equal(duplicatePlan.ok, false);

    const badChangelog = callReleaseModule("renderChangelog", [
      "# Broken\n",
      {
        version: "0.1.1",
        previousRef: "v0.1.0",
        releaseDate: "2026-12-24",
        notes: "### Fixed\n\n- Item",
        repoUrl: REPO_URL,
      },
    ]);
    assert.equal(badChangelog.ok, false);

    const extracted = callReleaseModule("extractChangelogSection", [v010Changelog, "0.1.0"]);
    assert.equal(extracted.ok, true);
    if (extracted.ok) {
      assert.equal(extracted.value.heading, "## [0.1.0] - 2026-12-17");
      assert.ok(extracted.value.section.includes("### Added"));
      assert.equal(
        extracted.value.compareUrl,
        `${REPO_URL}/compare/${fixture.anchorSha}...v0.1.0`,
      );
    }

    const renderedBody = callReleaseModule("renderGithubReleaseBody", [
      {
        changelogContent: v010Changelog,
        version: "0.1.0",
        packageName: "kivi-0.1.0-1-x86_64.pkg.tar.zst",
        sha256: SHA256,
        previousRef: fixture.anchorSha,
      },
    ]);
    assert.equal(renderedBody.ok, true);
    if (renderedBody.ok) {
      assert.ok(renderedBody.value.includes("### Added"));
      assert.ok(renderedBody.value.includes("Package: `kivi-0.1.0-1-x86_64.pkg.tar.zst`"));
      assert.ok(renderedBody.value.includes(`SHA-256: \`${SHA256}\``));
      assert.ok(
        renderedBody.value.includes(
          `Full diff: ${REPO_URL}/compare/${fixture.anchorSha}...v0.1.0`,
        ),
      );
    }

    const hugeChangelog = [
      "# Changelog",
      "",
      "## [Unreleased]",
      "",
      "## [0.1.0] - 2026-12-17",
      "",
      "### Added",
      "",
      `- ${"x".repeat(125_000)}`,
      "",
      `[Unreleased]: ${REPO_URL}/compare/v0.1.0...main`,
      `[0.1.0]: ${REPO_URL}/compare/${fixture.anchorSha}...v0.1.0`,
      "",
    ].join("\n");
    const boundedBody = callReleaseModule("renderGithubReleaseBody", [
      {
        changelogContent: hugeChangelog,
        version: "0.1.0",
        packageName: "kivi-0.1.0-1-x86_64.pkg.tar.zst",
        sha256: SHA256,
        previousRef: fixture.anchorSha,
      },
    ]);
    assert.equal(boundedBody.ok, true);
    if (boundedBody.ok) {
      assert.ok(boundedBody.value.length < 120_000);
      assert.ok(boundedBody.value.includes("exceed GitHub's release body size limit"));
      assert.ok(boundedBody.value.includes(`SHA-256: \`${SHA256}\``));
    }

    const missingBody = callReleaseModule("renderGithubReleaseBody", [
      {
        changelogContent: v010Changelog,
        version: "9.9.9",
        packageName: "kivi-9.9.9-1-x86_64.pkg.tar.zst",
        sha256: SHA256,
      },
    ]);
    assert.equal(missingBody.ok, false);

    const cliStatusBefore = fixture.git(["status", "--porcelain"]);
    const cliDryRun = runReleaseCli(
      ["--dry-run", "--output-json", "--date", "2026-12-24"],
      fixture.dir,
    );
    assert.equal(cliDryRun.status, 0);
    assert.equal(fixture.git(["status", "--porcelain"]), cliStatusBefore);
    const cliPlan = JSON.parse(cliDryRun.stdout);
    assert.equal(cliPlan.shouldRelease, true);
    assert.equal(cliPlan.version, "0.1.1");
    assert.equal(cliPlan.tag, "v0.1.1");
    assert.equal(cliPlan.mode, "release");

    const cliVerify = runReleaseCli(
      ["--verify-tag", "v0.1.0", "--main-ref", "HEAD", "--output-json"],
      fixture.dir,
    );
    assert.equal(cliVerify.status, 0);
    const cliVerified = JSON.parse(cliVerify.stdout);
    assert.equal(cliVerified.tag, "v0.1.0");
    assert.equal(cliVerified.version, "0.1.0");

    const cliLatest = runReleaseCli(["--check-latest", "0.1.0", "--output-json"], fixture.dir);
    assert.equal(cliLatest.status, 0);
    assert.deepEqual(JSON.parse(cliLatest.stdout), { latest: true });

    const cliNotes = runReleaseCli(
      [
        "--release-notes",
        "--version",
        "0.1.0",
        "--package",
        "kivi-0.1.0-1-x86_64.pkg.tar.zst",
        "--sha256",
        SHA256,
        "--previous-ref",
        fixture.anchorSha,
      ],
      fixture.dir,
    );
    assert.equal(cliNotes.status, 0);
    assert.ok(cliNotes.stdout.includes("kivi-0.1.0-1-x86_64.pkg.tar.zst"));
    assert.ok(cliNotes.stdout.includes(SHA256));

    const v010CommitSha = fixture.git(["rev-list", "-n", "1", "v0.1.0"]);
    const cliResume = runReleaseCli(
      [
        "--resume-plan",
        "--tag",
        "v0.1.0",
        "--main-ref",
        "HEAD",
        "--release-state",
        "missing",
        "--output-json",
      ],
      fixture.dir,
    );
    assert.equal(cliResume.status, 0);
    const resumePlan = JSON.parse(cliResume.stdout);
    assert.equal(resumePlan.shouldResume, true);
    assert.equal(resumePlan.mode, "resume");
    assert.equal(resumePlan.candidateSha, v010CommitSha);
    assert.equal(resumePlan.version, "0.1.0");
    assert.equal(resumePlan.previousRef, fixture.anchorSha);

    const appliedV011 = callReleaseModule("applyRelease", [
      { repoDir: fixture.dir, plan: secondPlan.ok ? secondPlan.value : null },
    ]);
    assert.equal(appliedV011.ok, true);
    if (appliedV011.ok) {
      assert.deepEqual(
        appliedV011.value.changedFiles.toSorted((a, b) => a.localeCompare(b)),
        ["CHANGELOG.md", "CMakeLists.txt", "packaging/PKGBUILD"],
      );
    }
    fixture.git(["add", "CMakeLists.txt", "packaging/PKGBUILD", "CHANGELOG.md"]);
    fixture.git(["commit", "-m", "chore: release v0.1.1"]);
    fixture.git(["tag", "-a", "v0.1.1", "-m", "Release v0.1.1"]);
    const v011CommitSha = fixture.git(["rev-list", "-n", "1", "v0.1.1"]);
    const cliResumeV011 = runReleaseCli(
      [
        "--resume-plan",
        "--tag",
        "v0.1.1",
        "--main-ref",
        "HEAD",
        "--release-state",
        "missing",
        "--output-json",
      ],
      fixture.dir,
    );
    assert.equal(cliResumeV011.status, 0);
    const resumeV011 = JSON.parse(cliResumeV011.stdout);
    assert.equal(resumeV011.shouldResume, true);
    assert.equal(resumeV011.mode, "resume");
    assert.equal(resumeV011.candidateSha, v011CommitSha);
    assert.equal(resumeV011.previousRef, "v0.1.0");
  } finally {
    fixture.cleanup();
  }
});

test("rejects conflicting tags, version disagreement, empty manual bumps, and invalid CLI combinations", () => {
  const fixture = createReleaseFixture({ version: "0.2.0" });
  try {
    fixture.git(["tag", "-a", "v0.2.0", "-m", "Release v0.2.0"]);
    const emptyManual = callReleaseModule("planRelease", [
      { repoDir: fixture.dir, bump: "patch", releaseDate: "2026-12-24" },
    ]);
    assert.equal(emptyManual.ok, false);

    fixture.commitFiles({ "src/x.cpp": "int x = 1;\n" }, "fix: trigger patch");
    fixture.git(["tag", "v0.2.1"]);
    const conflictingTag = callReleaseModule("planRelease", [
      { repoDir: fixture.dir, releaseDate: "2026-12-24" },
    ]);
    assert.equal(conflictingTag.ok, false);
    fixture.git(["tag", "-d", "v0.2.1"]);

    fixture.commitFiles(
      { "packaging/PKGBUILD": makeBasePkgbuild("0.9.9") },
      "chore: drift package version",
    );
    const pairMismatch = callReleaseModule("planRelease", [
      { repoDir: fixture.dir, releaseDate: "2026-12-24" },
    ]);
    assert.equal(pairMismatch.ok, false);

    fixture.commitFiles(
      {
        "CMakeLists.txt": makeBaseCmake("0.9.9"),
        "packaging/PKGBUILD": makeBasePkgbuild("0.9.9"),
      },
      "chore: drift both versions",
    );
    const versionMismatch = callReleaseModule("planRelease", [
      { repoDir: fixture.dir, releaseDate: "2026-12-24" },
    ]);
    assert.equal(versionMismatch.ok, false);

    const badCliCombo = runReleaseCli(["--dry-run", "--write"], fixture.dir);
    assert.notEqual(badCliCombo.status, 0);
    const badFirstReleaseBump = runReleaseCli(
      ["--dry-run", "--first-release", "--bump", "minor"],
      fixture.dir,
    );
    assert.notEqual(badFirstReleaseBump.status, 0);
    const badUnknownFlag = runReleaseCli(["--unknown-flag"], fixture.dir);
    assert.notEqual(badUnknownFlag.status, 0);
  } finally {
    fixture.cleanup();
  }
});

test("enforces atomic detached publication, tree hash matching, interrupted-release recovery, and latest selection", () => {
  const fixture = createReleaseFixture();
  const remoteDir = fs.mkdtempSync(path.join(os.tmpdir(), "kivi-remote-"));
  try {
    runGit(remoteDir, ["init", "--bare", "-b", "main"]);
    fixture.git(["remote", "add", "origin", remoteDir]);
    fixture.commitFiles({ "src/feat.cpp": "int f = 1;\n" }, "feat: add releaseable work");
    fixture.git(["push", "-u", "origin", "main"]);

    const candidateSha = fixture.git(["rev-parse", "HEAD"]);
    const plan = callReleaseModule("planRelease", [
      {
        repoDir: fixture.dir,
        firstRelease: true,
        candidateSha,
        releaseDate: "2026-12-17",
      },
    ]);
    assert.equal(plan.ok, true);
    if (!plan.ok) return;

    fixture.git(["checkout", "--detach", candidateSha]);
    const applied = callReleaseModule("applyRelease", [
      { repoDir: fixture.dir, plan: plan.value },
    ]);
    assert.equal(applied.ok, true);
    fixture.git(["add", "CMakeLists.txt", "packaging/PKGBUILD", "CHANGELOG.md"]);
    const verifiedTree = fixture.git(["write-tree"]);
    fixture.git(["commit", "-m", `chore: release ${plan.value.tag}`]);
    const releaseSha = fixture.git(["rev-parse", "HEAD"]);
    assert.equal(fixture.git(["rev-parse", "HEAD^{tree}"]), verifiedTree);
    fixture.git(["tag", "-a", plan.value.tag, "-m", `Release ${plan.value.tag}`]);

    fixture.git([
      "push",
      "--atomic",
      "origin",
      "HEAD:refs/heads/main",
      `refs/tags/${plan.value.tag}:refs/tags/${plan.value.tag}`,
    ]);
    assert.equal(runGit(remoteDir, ["rev-parse", "refs/heads/main"]), releaseSha);
    assert.equal(
      runGit(remoteDir, ["rev-parse", `refs/tags/${plan.value.tag}^{commit}`]),
      releaseSha,
    );

    fixture.git(["checkout", "main"]);
    fixture.git(["pull", "--ff-only", "origin", "main"]);
    const afterReleaseSha = fixture.commitFiles(
      { "src/later.cpp": "int later = 1;\n" },
      "feat: merge new work after partial release",
    );
    fixture.git(["push", "origin", "main"]);

    const verifiedTag = callReleaseModule("verifyTaggedReleaseCommit", [
      {
        repoDir: fixture.dir,
        tag: "v0.1.0",
        mainRef: afterReleaseSha,
      },
    ]);
    assert.equal(verifiedTag.ok, true);
    if (verifiedTag.ok) {
      assert.equal(verifiedTag.value.valid, true);
      assert.equal(verifiedTag.value.commitSha, releaseSha);
    }

    fixture.git(["checkout", "--detach", releaseSha]);
    const competingSha = fixture.commitFiles(
      { "src/race.cpp": "int race = 1;\n" },
      "chore: release v0.1.1",
    );
    fixture.git(["tag", "-a", "v0.1.1", "-m", "Release v0.1.1"]);

    let racingPushFailed = false;
    try {
      fixture.git([
        "push",
        "--atomic",
        "origin",
        "HEAD:refs/heads/main",
        "refs/tags/v0.1.1:refs/tags/v0.1.1",
      ]);
    } catch {
      racingPushFailed = true;
    }
    assert.equal(racingPushFailed, true);
    assert.equal(runGit(remoteDir, ["rev-parse", "refs/heads/main"]), afterReleaseSha);
    assert.equal(runGit(remoteDir, ["tag", "-l", "v0.1.1"]), "");

    fixture.git(["checkout", "main"]);
    const tagConflictSha = fixture.commitFiles(
      { "src/conflict.cpp": "int c = 1;\n" },
      "chore: release v0.1.0",
    );
    fixture.git(["tag", "-f", "-a", "v0.1.0", "-m", "Conflicting v0.1.0"]);
    let tagConflictFailed = false;
    try {
      fixture.git([
        "push",
        "--atomic",
        "origin",
        "HEAD:refs/heads/main",
        "refs/tags/v0.1.0:refs/tags/v0.1.0",
      ]);
    } catch {
      tagConflictFailed = true;
    }
    assert.equal(tagConflictFailed, true);
    assert.equal(runGit(remoteDir, ["rev-parse", "refs/heads/main"]), afterReleaseSha);
    assert.equal(runGit(remoteDir, ["rev-parse", "refs/tags/v0.1.0^{commit}"]), releaseSha);
    assert.notEqual(competingSha, tagConflictSha);

    const createGitRelease = callReleaseModule("decideRecoveryAction", [
      {
        tagExists: false,
        tagMatchesRelease: true,
        githubReleaseState: "missing",
      },
    ]);
    assert.equal(createGitRelease.ok && createGitRelease.value.action, "create_git_release");

    const publishMissingRelease = callReleaseModule("decideRecoveryAction", [
      {
        tagExists: true,
        tagMatchesRelease: true,
        githubReleaseState: "missing",
      },
    ]);
    assert.equal(
      publishMissingRelease.ok && publishMissingRelease.value.action,
      "publish_github_release",
    );

    const alreadyComplete = callReleaseModule("decideRecoveryAction", [
      {
        tagExists: true,
        tagMatchesRelease: true,
        githubReleaseState: "matching",
      },
    ]);
    assert.equal(alreadyComplete.ok && alreadyComplete.value.action, "noop_complete");

    const apiError = callReleaseModule("decideRecoveryAction", [
      {
        tagExists: true,
        tagMatchesRelease: true,
        githubReleaseState: "api_error",
      },
    ]);
    assert.equal(apiError.ok, false);

    const conflictRelease = callReleaseModule("decideRecoveryAction", [
      {
        tagExists: true,
        tagMatchesRelease: true,
        githubReleaseState: "conflict",
      },
    ]);
    assert.equal(conflictRelease.ok, false);

    const tagMismatch = callReleaseModule("decideRecoveryAction", [
      {
        tagExists: true,
        tagMatchesRelease: false,
        githubReleaseState: "missing",
      },
    ]);
    assert.equal(tagMismatch.ok, false);

    const notLatest = callReleaseModule("shouldMarkLatest", [
      "0.1.1",
      ["v0.1.0", "v0.1.1", "v0.1.2", "v0.2.0"],
    ]);
    assert.equal(notLatest.ok && notLatest.value, false);

    const notLatestOlderMinor = callReleaseModule("shouldMarkLatest", [
      "0.1.2",
      ["v0.1.0", "v0.1.1", "v0.1.2", "v0.2.0"],
    ]);
    assert.equal(notLatestOlderMinor.ok && notLatestOlderMinor.value, false);

    const newest = callReleaseModule("shouldMarkLatest", [
      "0.3.0",
      ["v0.1.0", "v0.1.2", "v0.3.0"],
    ]);
    assert.equal(newest.ok && newest.value, true);
  } finally {
    fixture.cleanup();
    fs.rmSync(remoteDir, { recursive: true, force: true });
  }
});

test("rejects invalid, missing, non-ancestor, mislabeled, merge, and unexpected-file release tags", () => {
  withReleaseFixture({}, (fixture) => {
    expectVerifyError(fixture, { tag: "latest" }, /Invalid stable release tag/);
    expectVerifyError(fixture, {}, /Tag does not exist/);

    fixture.commitFiles({ "CHANGELOG.md": "# Changelog\n\n## [Unreleased]\n" }, "fix: touch changelog");
    fixture.git(["tag", "-a", "v0.1.0", "-m", "Release v0.1.0"]);
    expectVerifyError(fixture, {}, /does not match expected 'chore: release v0\.1\.0'/);
  });

  withReleaseFixture({}, (fixture) => {
    fixture.git(["checkout", "-b", "side"]);
    fixture.commitFiles({ "CHANGELOG.md": "# Changelog\n\n## [Unreleased]\n" }, "chore: release v0.1.0");
    fixture.git(["tag", "-a", "v0.1.0", "-m", "Release v0.1.0"]);
    fixture.git(["checkout", "main"]);
    expectVerifyError(fixture, {}, /is not an ancestor of HEAD/);
  });

  withReleaseFixture({}, (fixture) => {
    fixture.git(["checkout", "-b", "side"]);
    fixture.commitFiles({ "src/side.cpp": "int side = 1;\n" }, "feat: add side work");
    fixture.git(["checkout", "main"]);
    fixture.git(["merge", "--no-ff", "side", "-m", "chore: release v0.1.0"]);
    fixture.git(["tag", "-a", "v0.1.0", "-m", "Release v0.1.0"]);
    expectVerifyError(fixture, {}, /must have exactly one parent/);
  });

  withReleaseFixture({}, (fixture) => {
    fixture.commitFiles({ "src/extra.cpp": "int extra = 1;\n" }, "chore: release v0.1.0");
    fixture.git(["tag", "-a", "v0.1.0", "-m", "Release v0.1.0"]);
    expectVerifyError(fixture, {}, /changed unexpected files: src\/extra\.cpp/);
  });
});

test("rejects release tags missing changelog data or disagreeing with version, pkgrel, parent, or tree", () => {
  withReleaseFixture({}, (fixture) => {
    fixture.commitFiles(
      { "packaging/PKGBUILD": makeBasePkgbuild("0.1.0", "2") },
      "chore: release v0.1.0",
    );
    fixture.git(["tag", "-a", "v0.1.0", "-m", "Release v0.1.0"]);
    expectVerifyError(fixture, {}, /did not update CHANGELOG\.md/);
  });

  withReleaseFixture({}, (fixture) => {
    const changelog = fs.readFileSync(path.join(fixture.dir, "CHANGELOG.md"), "utf8");
    fixture.commitFiles(
      {
        "CHANGELOG.md": `${changelog}\n## [0.1.1] - 2026-12-25\n\n### Fixed\n\n- Wrong version\n`,
      },
      "chore: release v0.1.1",
    );
    fixture.git(["tag", "-a", "v0.1.1", "-m", "Release v0.1.1"]);
    assert.throws(
      () =>
        releaseFns.verifyTaggedReleaseCommit({
          repoDir: fixture.dir,
          tag: "v0.1.1",
          mainRef: "HEAD",
        }),
      /version \(0\.1\.0\) does not match tag v0\.1\.1/,
    );
  });

  withReleaseFixture({}, (fixture) => {
    const changelog = fs.readFileSync(path.join(fixture.dir, "CHANGELOG.md"), "utf8");
    fixture.commitFiles(
      {
        "CHANGELOG.md": `${changelog}\n## [0.1.0] - 2026-12-17\n\n### Added\n\n- First release\n`,
        "packaging/PKGBUILD": makeBasePkgbuild("0.1.0", "2"),
      },
      "chore: release v0.1.0",
    );
    fixture.git(["tag", "-a", "v0.1.0", "-m", "Release v0.1.0"]);
    expectVerifyError(fixture, {}, /pkgrel 2, expected 1/);
  });

  withReleaseFixture({}, (fixture) => {
    const valid = commitValidReleaseTag(fixture);
    const wrongSha = "0".repeat(40);
    expectVerifyError(fixture, { expectedParent: wrongSha }, /does not match expected parent/);
    expectVerifyError(fixture, { expectedTree: wrongSha }, /does not match expected verified tree/);
    const verified = releaseFns.verifyTaggedReleaseCommit({
      repoDir: fixture.dir,
      tag: "v0.1.0",
      mainRef: "HEAD",
      expectedParent: valid.parent,
      expectedTree: valid.tree,
    });
    assert.equal(verified.valid, true);
    assert.equal(verified.parentSha, valid.parent);
    assert.equal(verified.treeSha, valid.tree);
  });
});
