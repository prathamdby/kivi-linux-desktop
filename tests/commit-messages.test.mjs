import test from "node:test";
import assert from "node:assert/strict";
import { execFileSync } from "node:child_process";
import fs from "node:fs";
import os from "node:os";
import path from "node:path";
import { fileURLToPath, pathToFileURL } from "node:url";

const REPO_ROOT = path.resolve(path.dirname(fileURLToPath(import.meta.url)), "..");
const CHECKER_SCRIPT = path.join(REPO_ROOT, "scripts", "check-commit-messages.mjs");
const checker = await import(pathToFileURL(CHECKER_SCRIPT).href);

function gitEnv(overrides = {}) {
  return {
    ...process.env,
    GIT_AUTHOR_NAME: "Test Maintainer",
    GIT_AUTHOR_EMAIL: "maintainer@example.com",
    GIT_COMMITTER_NAME: "Test Maintainer",
    GIT_COMMITTER_EMAIL: "maintainer@example.com",
    GIT_CONFIG_GLOBAL: "/dev/null",
    GIT_CONFIG_SYSTEM: "/dev/null",
    ...overrides,
  };
}

function runGit(cwd, args, env = gitEnv()) {
  return execFileSync("git", args, {
    cwd,
    encoding: "utf8",
    env,
    stdio: ["ignore", "pipe", "pipe"],
  }).trim();
}

function createCommitRepo() {
  const dir = fs.mkdtempSync(path.join(os.tmpdir(), "kivi-commit-check-"));
  runGit(dir, ["init", "-b", "main"]);
  fs.writeFileSync(path.join(dir, "notes.txt"), "seed\n", "utf8");
  runGit(dir, ["add", "-A"]);
  runGit(dir, ["commit", "-m", "chore: seed repository"]);
  const baseSha = runGit(dir, ["rev-parse", "HEAD"]);
  return {
    dir,
    baseSha,
    commit: (subject, body, envOverrides) => {
      fs.appendFileSync(path.join(dir, "notes.txt"), `${subject}\n`, "utf8");
      runGit(dir, ["add", "-A"]);
      const args = ["commit", "-m", subject];
      if (body !== undefined && body.length > 0) args.push("-m", body);
      runGit(dir, args, gitEnv(envOverrides));
      return runGit(dir, ["rev-parse", "HEAD"]);
    },
    git: (args) => runGit(dir, args),
    cleanup: () => fs.rmSync(dir, { recursive: true, force: true }),
  };
}

function runChecker(cwd, args) {
  try {
    const stdout = execFileSync(process.execPath, [CHECKER_SCRIPT, ...args], {
      cwd,
      encoding: "utf8",
      env: gitEnv(),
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

test("accepts conventional subjects and rejects scopes, capitals, and lengths", () => {
  assert.deepEqual(checker.validateCommit("fix: retry map submit"), []);
  assert.deepEqual(checker.validateCommit("chore: release v0.1.0"), []);
  assert.ok(checker.validateCommit("fix(api): retry map submit").length > 0);
  assert.ok(checker.validateCommit("build: bump checkout").length > 0);
  assert.ok(checker.validateCommit("fix: Retry map submit").length > 0);
  assert.ok(checker.validateCommit(`fix: ${"a".repeat(46)}`).length > 0);
  assert.ok(checker.validateCommit("fix: updated state").length > 0);
});

test("validates body bullets and banned trailers", () => {
  assert.deepEqual(
    checker.validateCommit("feat: add release pipeline\n\n- Add the release script\n- Keep the tree verified"),
    [],
  );
  assert.ok(checker.validateCommit("feat: add release pipeline\n\nPlain prose paragraph").length > 0);
  assert.ok(
    checker.validateCommit(
      "feat: add release pipeline\n\n- Add the release script\n\nSigned-off-by: Someone <a@b.c>",
    ).length > 0,
  );
  assert.ok(checker.validateCommit("feat: add fix for KIVI-20").length > 0);
});

test("checks Dependabot subjects only and accepts the chore prefix", () => {
  const dependabotMessage = [
    "chore: bump actions/checkout from 7 to 8",
    "",
    "Bumps [actions/checkout](https://github.com/actions/checkout) from 7 to 8.",
    "- [Release notes](https://github.com/actions/checkout/releases)",
    "",
    "Signed-off-by: dependabot[bot] <support@github.com>",
  ].join("\n");
  assert.ok(checker.validateCommit(dependabotMessage).length > 0);
  assert.deepEqual(checker.validateCommit(dependabotMessage, { subjectOnly: true }), []);
  assert.ok(
    checker.validateCommit("build(deps): Bump actions/checkout from 7 to 8", {
      subjectOnly: true,
    }).length > 0,
  );
});

test("accepts long Dependabot bump subjects only in subject-only mode", () => {
  const subjects = [
    "chore: bump actions/download-artifact from 8.0.0 to 8.0.1",
    "chore: bump actions/upload-artifact from 7.0.0 to 7.0.1",
  ];
  for (const subject of subjects) {
    assert.ok(subject.length > 50, subject);
    assert.ok(
      checker.validateCommit(subject).some((error) => error.includes("limit is 50")),
      subject,
    );
    assert.deepEqual(checker.validateCommit(subject, { subjectOnly: true }), [], subject);
  }
  assert.ok(
    checker.validateCommit("chore: Bump actions", { subjectOnly: true }).length > 0,
  );
  assert.ok(
    checker.validateCommit("chore: bump actions.", { subjectOnly: true }).length > 0,
  );
});

test("exempts Dependabot only through the explicit CLI flag, not the commit author", () => {
  const fixture = createCommitRepo();
  try {
    fixture.commit(
      "chore: bump actions/checkout from 7 to 8",
      [
        "Bumps [actions/checkout](https://github.com/actions/checkout) from 7 to 8.",
        "- [Release notes](https://github.com/actions/checkout/releases)",
        "",
        "Signed-off-by: dependabot[bot] <support@github.com>",
      ].join("\n"),
      {
        GIT_AUTHOR_NAME: "dependabot[bot]",
        GIT_AUTHOR_EMAIL: "49699333+dependabot[bot]@users.noreply.github.com",
      },
    );

    const strict = runChecker(fixture.dir, ["--base", fixture.baseSha, "--head", "HEAD"]);
    assert.equal(strict.status, 1);
    assert.ok(strict.stderr.includes("Commit-message check failed: 1/1 commits rejected."));
    assert.ok(strict.stderr.includes("banned trailer 'Signed-off-by:'"));

    const exempt = runChecker(fixture.dir, [
      "--base",
      fixture.baseSha,
      "--head",
      "HEAD",
      "--dependabot",
    ]);
    assert.equal(exempt.status, 0, exempt.stderr);
    assert.ok(exempt.stdout.includes("Commit-message check passed: 1/1 commits."));
  } finally {
    fixture.cleanup();
  }
});

test("checks PR ranges, ignores merge commits, and resolves base failures", () => {
  const fixture = createCommitRepo();
  try {
    fixture.git(["checkout", "-b", "feature"]);
    const featureSha = fixture.commit("feat: add release notes");
    fixture.git(["checkout", "main"]);
    fixture.git(["merge", "--no-ff", "feature", "-m", "Merge branch 'feature' into main"]);

    const rangeResult = runChecker(fixture.dir, ["--base", fixture.baseSha, "--head", "HEAD"]);
    assert.equal(rangeResult.status, 0, rangeResult.stderr);
    assert.ok(rangeResult.stdout.includes("Commit-message check passed: 1/1 commits."));
    assert.ok(rangeResult.stdout.includes(featureSha.slice(0, 8)));

    const emptyRange = runChecker(fixture.dir, ["--base", "HEAD", "--head", "HEAD"]);
    assert.equal(emptyRange.status, 0, emptyRange.stderr);
    assert.ok(emptyRange.stdout.includes("no non-merge commits"));

    const badBase = runChecker(fixture.dir, ["--base", "missing-ref", "--head", "HEAD"]);
    assert.equal(badBase.status, 2);
    assert.ok(badBase.stderr.includes("Cannot resolve merge-base"));

    const unknownArg = runChecker(fixture.dir, ["--unknown"]);
    assert.equal(unknownArg.status, 2);
    assert.ok(unknownArg.stderr.includes("unknown argument"));
  } finally {
    fixture.cleanup();
  }
});

test("reports failing commits with their messages to rewrite", () => {
  const fixture = createCommitRepo();
  try {
    const invalidSha = fixture.commit(
      "fix(api): Added retry",
      "Plain prose body for KIVI-42.",
    );
    const result = runChecker(fixture.dir, ["--base", fixture.baseSha, "--head", "HEAD"]);
    assert.equal(result.status, 1);
    assert.ok(result.stdout.length === 0 || result.stdout.includes(`FAIL ${invalidSha.slice(0, 8)}`));
    assert.ok(result.stderr.includes(`FAIL ${invalidSha.slice(0, 8)} fix(api): Added retry`));
    assert.ok(result.stderr.includes("scope notation is forbidden"));
    assert.ok(result.stderr.includes("message to rewrite:"));
    assert.ok(result.stderr.includes("Commit-message check failed: 1/1 commits rejected."));
    assert.ok(result.stderr.includes(`git rebase -i ${fixture.baseSha}`));
  } finally {
    fixture.cleanup();
  }
});
