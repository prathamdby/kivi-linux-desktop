import test from "node:test";
import assert from "node:assert/strict";
import path from "node:path";
import { fileURLToPath, pathToFileURL } from "node:url";

const REPO_ROOT = path.resolve(path.dirname(fileURLToPath(import.meta.url)), "..");
const checker = await import(
  pathToFileURL(path.join(REPO_ROOT, "scripts", "check-commit-messages.mjs")).href
);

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
  assert.equal(
    checker.isDependabotAuthor("dependabot[bot]", "49699333+dependabot[bot]@users.noreply.github.com"),
    true,
  );
  assert.equal(checker.isDependabotAuthor("Pratham Dubey", "pratham@example.com"), false);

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
