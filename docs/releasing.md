# Releasing

Kivi Linux Desktop cuts automated weekly releases from `main` with `scripts/release.mjs` and `.github/workflows/release.yml`. The pipeline uses no release branch, release pull request, personal access token, or GitHub App. It publishes an x86_64 Arch package and its SHA-256 file to the GitHub release.

## Architecture

Every Tuesday at `09:17 UTC`, or on manual `workflow_dispatch`, `.github/workflows/release.yml` runs three jobs.

1. **Plan with `contents: read`.** The `plan` job checks out the triggering commit with full history and tags. It checks whether the latest stable tag on `main` lacks a GitHub Release, then runs `scripts/release.mjs --dry-run --output-json`. With no releasable changes, or before the first release, the run skips downstream jobs.
2. **Verify with `contents: read`.** The `verify` job checks out the pinned candidate SHA, writes the version files and `CHANGELOG.md`, and records `git write-tree`. In the same `archlinux:latest` setup as `.github/workflows/test.yml`, it builds the source archive with GitHub's `kivi-linux-desktop-X.Y.Z` folder name, builds and tests the package from `packaging/PKGBUILD` with `makepkg`, installs the package, and checks that `kivi --version` prints the release version. It stores the three release files and the package with its `.sha256` file as a short-lived workflow artifact unless this is a dry run.
3. **Publish with `contents: write`.** The `publish` job runs only after `verify` succeeds and `dry_run` is false. It revalidates remote `main` and tags, restores the three verified release files, checks that the staged tree hash matches `verify`, and checks the downloaded package's recorded checksum and `sha256sum -c`. It creates `chore: release vX.Y.Z` and annotated tag `vX.Y.Z`, then pushes both atomically without force. Finally it publishes the GitHub Release with the changelog section, the package, and the `.sha256` file.

## Trust model and permissions

Release publication uses the built-in `GITHUB_TOKEN` only. Both `plan` and `verify` hold `contents: read` with `persist-credentials: false`. Only `publish` requests `contents: write`; the workflow never requests `packages: write`.

`main` does not require branch protection or a release bypass token. Because the workflow runs trusted release code from `main`, anyone who can push to or merge into `main` can influence release execution and published artifacts.

Before the first release, confirm in repository settings that GitHub Actions is enabled and that workflow jobs are allowed `contents: write`.

## Schedule and manual dispatch

- The weekly schedule runs `cron: "17 9 * * 2"` on Tuesday at `09:17 UTC` with `dry_run=false`, `bump=auto`, and `first_release=false`.
- Manual `workflow_dispatch` defaults to `dry_run=true`, `bump=auto`, and `first_release=false`.
- Both triggers run only on `prathamdby/kivi-linux-desktop` against `refs/heads/main`. Runs from other branches, tags, or forks cannot publish.
- Concurrency uses group `release-main` with `cancel-in-progress: false` so only one release runs at a time.

GitHub Actions schedules are best-effort. Runs can lag during peak load, and GitHub can disable scheduled workflows on inactive public repositories. If a Tuesday run is missed or disabled, re-enable schedules if needed and trigger `workflow_dispatch` on `main` with `dry_run=false`, `bump=auto`, and `first_release=false`.

## Version source and versioning rules

CMake's `project(kivi VERSION X.Y.Z LANGUAGES CXX)` is the single version source. `src/app/main.cpp` reads the version through the `KIVI_VERSION` compile definition, and `kivi --version` prints it. Every release updates:

- `project(kivi VERSION ...)` in `CMakeLists.txt`
- `pkgver` in `packaging/PKGBUILD`

The release script resets `pkgrel` to `1` and leaves `sha256sums` unchanged. `CMakeLists.txt` and `packaging/PKGBUILD` must agree before planning; a mismatch fails the run.

Stable versions follow `X.Y.Z` with Git tags `vX.Y.Z`. The highest bump signal across the release range wins:

| Signal                               | Pre-1.0 `0.x`  | `1.0.0` and later |
| ------------------------------------ | -------------- | ----------------- |
| `- Breaking:` bullet                 | Minor          | Major             |
| `feat:` commit                       | Minor          | Minor             |
| `fix:` or `perf:` commit             | Patch          | Patch             |
| `- Security:` or `- Upgrade:` bullet | At least patch | At least patch    |
| No release signal                    | Skip           | Skip              |

Pre-1.0 automation never promotes to `1.0.0` on its own. A manual `bump` of `patch`, `minor`, or `major` sets a minimum bump without downgrading a detected feature or breaking change. It can also release deferred changes such as `refactor:`, `chore:`, `test:`, `style:`, or shipped `docs:` commits. Manual bumps reject an empty release range outside first-release mode.

## Promotion to 1.0.0

When Kivi is ready for `1.0.0`, run a manual `workflow_dispatch` on `main` with `dry_run=true` and `bump=major` to inspect the plan. Then dispatch with `dry_run=false` and `bump=major`. From `1.0.0` onward, `- Breaking:` bullets produce major releases on their own.

## Commit classification and shipped paths

`scripts/release.mjs` collects commits with `git rev-list --no-merges --reverse --topo-order <previous-ref>..<candidate-sha>`. Individual conventional commits inside GitHub merge commits stay intact without duplicates.

Only commits touching shipped paths enter the changelog or trigger releases:

- `src/**`
- `share/**`
- `packaging/**`
- `CMakeLists.txt`, `README.md`, `LICENSE`, and `NOTICE` (installed into the package)

Excluded paths include `.github/**`, `scripts/**`, `tests/**`, `bin/**`, `docs/**`, `CONTRIBUTING.md`, `SECURITY.md`, `CODE_OF_CONDUCT.md`, `CHANGELOG.md`, and local tooling files. The classifier inspects both old and new paths on renames and deletions. Mixed commits touching shipped and unshipped paths remain eligible.

The parser reads designated commit body bullets with two-space continuations:

- `- Breaking: <note>` enters `Breaking changes`.
- `- Security: <note>` enters `Security`.
- `- Upgrade: <note>` enters `Upgrade notes`.

Empty designated bullets fail planning instead of publishing blank entries. Nonconforming direct-push subjects on shipped paths land under `Changed` and appear in the workflow summary without crashing the run. Pull requests run `scripts/check-commit-messages.mjs` against every non-merge commit in the PR range. When the pull request author is `dependabot[bot]`, the workflow passes `--dependabot` so Dependabot commits check only their generated subject, skipping the 50-character limit for pinned-version bump titles, because Dependabot writes its own body and Signed-off-by trailer.

## Changelog generation

The release engine updates [CHANGELOG.md](../CHANGELOG.md) with UTC dates. Sections render in fixed order: `Breaking changes`, `Security`, `Upgrade notes`, `Added`, `Fixed`, `Performance`, `Changed`, `Maintenance`, and `Documentation`. Empty sections are skipped. Previous release sections and comparison links stay byte-for-byte identical.

`scripts/release.mjs` sanitizes commit text before insertion to escape Markdown links, raw HTML, control characters, smart quotes, dashes, and `@mentions`. GitHub Release notes reuse the committed section from `CHANGELOG.md` and append an Arch package footer with the package name, SHA-256, architecture, full diff, and install guide link.

## Package build and archive naming

`packaging/PKGBUILD` downloads `https://github.com/prathamdby/kivi-linux-desktop/archive/refs/tags/v$pkgver.tar.gz`. GitHub archives of tag `v$pkgver` unpack to `kivi-linux-desktop-$pkgver`, not `kivi-$pkgver`, so the recipe changes into `kivi-linux-desktop-$pkgver`.

The release workflow cannot download the tag archive before the tag exists. `verify` creates the same layout locally from the verified working tree:

```bash
git ls-files -z | tar --null -T - --transform="s,^,kivi-linux-desktop-$version/," -czf "$SRCDEST/kivi-$version.tar.gz"
```

`makepkg` uses the cached archive in `SRCDEST`, runs `build()` and `check()` (including `ctest`), and produces `kivi-X.Y.Z-1-x86_64.pkg.tar.zst`. Verify then installs the package with `pacman -U` and checks `kivi --version` equals `kivi X.Y.Z`. The workflow is x86_64 only.

## Dry runs

Preview the next release locally without modifying files:

```bash
node scripts/release.mjs --dry-run
node scripts/release.mjs --dry-run --first-release
node scripts/release.mjs --dry-run --bump minor
```

In GitHub Actions, trigger `workflow_dispatch` with `dry_run=true`. Dry runs execute `plan` and `verify`, including the full package build, install, and test checks. They do not upload the release artifact, push Git refs, or create a GitHub Release.

## First release

The first release is `v0.1.0`, started by hand. Until a stable tag exists, a scheduled run exits cleanly with a first-release pending notice and releases nothing.

1. Open the Actions tab, select the Release workflow, and click Run workflow on `main` with `dry_run=true`, `bump=auto`, and `first_release=true`.
2. Inspect the workflow summary for version `0.1.0`, tag `v0.1.0`, and the rendered notes. First-release notes cover commits after the repository's root commit and release the version already in `CMakeLists.txt` and `packaging/PKGBUILD`.
3. Publish `v0.1.0` from the same workflow form on `main` with `dry_run=false`, `bump=auto`, and `first_release=true`.

First release cannot be combined with a manual bump. The script rejects `first_release=true` once any stable release tag exists.

## Interrupted releases and recovery

If a run stops after the Git push but before GitHub Release creation:

- Trigger a new scheduled or manual run on `main`. Rerunning only a failed `publish` job also works while the workflow artifact is retained, but recovery does not depend on it.
- `plan` detects that the latest stable tag on `main` lacks a published GitHub Release, validates the tagged commit, and enters `resume` mode using that tagged commit. Newer commits merged afterward stay out of the resumed release.
- `verify` checks out the tagged commit, rebuilds and retests the Arch package from the tag, checks `kivi --version`, and uploads a fresh artifact. Recovery never relies on an expired workflow artifact.
- If resume verification keeps failing because the tagged commit can no longer build (for example after `archlinux:latest` moves), create the GitHub Release for that tag by hand, for example through the GitHub UI or `gh release create <tag> --verify-tag`. Planning then sees the tag as published and moves on to the next release. A hand-created release has no verified package unless you build and attach one yourself.
- `publish` verifies the existing tag, tree hash, and package checksums, then creates the missing GitHub Release with the package and `.sha256` file.
- Conflicting tags, conflicting releases, or GitHub API errors fail without overwriting existing releases or assuming absence.
- Never delete published tags or force-push `main` to repair a broken release. Fix the underlying issue on `main` and publish a later corrective version.

## Bad releases

Do not move or delete a published tag and do not force-push `main`. If a published release is broken or incomplete:

- Fix the code on `main`, open and merge a normal pull request.
- Start a manual `workflow_dispatch` on `main` with `dry_run=true` first. If the fix carries only deferred changes such as `refactor:` or `chore:`, set `bump=patch` (or higher) to force the release.
- Run the same dispatch with `dry_run=false` to publish the next version.
- If the GitHub Release exists but is missing its assets, delete only the GitHub Release through the GitHub UI, keep the tag, and start a new workflow run. `plan` resumes that tag, `verify` rebuilds the package, and `publish` recreates the release with both files.
- Update the external `omarchy-pkgs` copy to the newer version and checksum.

## Manual omarchy-pkgs step

The `packaging/PKGBUILD` in this repository keeps `sha256sums=('SKIP')` on purpose: a tagged commit cannot contain the checksum of its own GitHub archive. The release workflow attaches the built Arch package and its checksum, not the source tarball hash. `GITHUB_TOKEN` has no write access to the external [omarchy-pkgs](https://github.com/omacom/omarchy-pkgs) repository, so updating its copy stays manual:

1. After the GitHub Release is published, download the tag archive and compute its checksum:

   ```bash
   curl -L -o kivi-vX.Y.Z.tar.gz \
     https://github.com/prathamdby/kivi-linux-desktop/archive/refs/tags/vX.Y.Z.tar.gz
   sha256sum kivi-vX.Y.Z.tar.gz
   ```

2. In the omarchy-pkgs checkout, copy `packaging/PKGBUILD` and `packaging/kivi.install` to `pkgbuilds/kivi/`, set `pkgver=X.Y.Z` and `pkgrel=1`, and put the real checksum in `sha256sums`. `updpkgsums` works there because the tag and archive exist.
3. Build the package from the updated copy, then commit and open the pull request in omarchy-pkgs.
