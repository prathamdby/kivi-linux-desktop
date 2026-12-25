# Contributing

Kivi Linux Desktop accepts bug reports, fixes, and focused changes.

## Development setup

Follow the requirements in [README.md](README.md). On Arch Linux, install the
dependencies in `packaging/PKGBUILD`, then build and test from a clean checkout:

```bash
bin/build
bin/test
/usr/lib/qt6/bin/qmllint --unqualified disable src/Main.qml src/Pill.qml src/Keycap.qml src/PrimaryButton.qml src/RecordWave.qml
```

Tests run offscreen and disable Secret Service access. Use the environment
overrides in the README instead of pointing a test run at your real
`~/.config/kivi` or `~/.local/share/kivi`.

`keys_tests` sends keys to real windows on a headless sway. It needs `sway`,
`xorg-xwayland`, `foot`, `gtk3`, `gtk4` and `python-gobject`, and is skipped
without them.

Release tooling tests need Node.js 24, as pinned in `.node-version`.

```bash
node --test tests/release.test.mjs tests/commit-messages.test.mjs
node scripts/check-commit-messages.mjs --base origin/main --head HEAD
```

## Pull requests

- Keep each change focused and describe the user-visible behavior.
- Run `bin/test` and the QML lint command before opening a pull request.
- Update `src/i18n/en.json` and `src/i18n/da.json` when you add or change QML
  `qsTr()` strings. The catalog parity test checks key coverage.
- Do not commit build output, local databases, recordings, `session.json`,
  clipboard history, key files, or logs.
- Add or update tests for behavior changes.
- Run `node --test tests/release.test.mjs tests/commit-messages.test.mjs` when
  changing `scripts/release.mjs` or `scripts/check-commit-messages.mjs`.

## Commit style

`scripts/check-commit-messages.mjs` validates every non-merge commit on a pull request. Follow these rules:

- Format subjects as `type: description` with no scope notation. Allowed types are `feat`, `fix`, `refactor`, `docs`, `test`, `chore`, `style`, and `perf`.
- Keep subjects at most 50 characters, imperative, lowercase after the type (all-caps initialisms such as LLM stay capped), and without a trailing period. Dependabot-generated subjects skip the 50-character limit.
- Add a body only when needed. Write 1 to 5 capitalized `- ` bullets wrapped at 72 characters with two-space continuations and no blank lines between bullets.
- Do not add `Co-authored-by`, `Signed-off-by`, or `Made-with` trailers.
- Do not add ticket IDs, `#` issue references, or review-session phrases to commit messages.

Dependabot pull requests use the `chore` prefix, so their generated subjects start with `chore: bump`. For pull requests authored by `dependabot[bot]`, the workflow passes `--dependabot` and the checker validates only the generated subject without the 50-character limit because Dependabot writes its own body and `Signed-off-by` trailer.

The weekly release workflow computes version bumps and updates [CHANGELOG.md](CHANGELOG.md) from commits that touch shipped paths (`src/`, `share/`, `packaging/`, `CMakeLists.txt`, `README.md`, `LICENSE`, and `NOTICE`):

- `feat:` triggers a minor release and appears under `Added`.
- `fix:` and `perf:` trigger a patch release and appear under `Fixed` and `Performance`.
- `refactor:`, `chore:`, `test:`, `style:`, and shipped `docs:` commits ride along in the next release without triggering one on their own.

Add designated body bullets when users need release callouts:

```text
feat: replace audio routing options

- Breaking: Remove the old audio routing setting
- Upgrade: Reselect the audio mode after upgrading
- Security: Redact tokens from debug logs
```

Do not edit `CHANGELOG.md` by hand in feature or bug-fix pull requests. The release workflow updates it. Read [docs/releasing.md](docs/releasing.md) for the release contract, dry runs, and recovery.

## License

By contributing, you agree to license your contributions under the MIT License
in [LICENSE](LICENSE). Third-party trademarks, brand assets, sounds, and fonts
remain subject to their owners' rights.
