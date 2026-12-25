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

## Pull requests

- Keep each change focused and describe the user-visible behavior.
- Run `bin/test` and the QML lint command before opening a pull request.
- Update `src/i18n/en.json` and `src/i18n/da.json` when you add or change QML
  `qsTr()` strings. The catalog parity test checks key coverage.
- Do not commit build output, local databases, recordings, `session.json`,
  clipboard history, key files, or logs.
- Add or update tests for behavior changes.

## Commit style

Use Conventional Commit subjects such as `fix: retry map submit` or
`feat: add a settings toggle`. Keep subjects imperative, lowercase after the
type, and under 50 characters.

## License

By contributing, you agree to license your contributions under the MIT License
in [LICENSE](LICENSE). Third-party trademarks, brand assets, sounds, and fonts
remain subject to their owners' rights.
