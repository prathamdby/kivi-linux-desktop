# Contributing

Thanks for helping improve Kivi Linux Desktop. Bug reports, fixes, and small,
focused improvements are welcome.

## Development setup

Follow the requirements in [README.md](README.md). On Arch Linux, install the
dependencies listed in `packaging/PKGBUILD`, then build and test from a clean
checkout:

```bash
bin/build
bin/test
/usr/lib/qt6/bin/qmllint --unqualified disable src/Main.qml src/Pill.qml src/Keycap.qml src/RecordWave.qml
```

Tests run offscreen and disable Secret Service access. Do not point a test run
at your real `~/.config/kivi` or `~/.local/share/kivi`; use the environment
overrides documented in the README.

## Pull requests

- Keep each change focused and describe the user-visible behavior.
- Run `bin/test` and the QML lint command before opening a pull request.
- When adding or changing QML `qsTr()` strings, update both `src/i18n/en.json`
  and `src/i18n/da.json`; the catalog parity test checks exact key coverage.
- Never commit build output, local databases, recordings, `session.json`,
  clipboard history, key files, or logs.
- Add or update tests for behavior changes when practical.

## Commit style

Use Conventional Commit subjects, for example `fix: retry map submit` or
`feat: add a new settings toggle`. Keep them imperative, lowercase after the
type, and under 50 characters when possible.

## License

By contributing, you agree that your contributions are licensed under the MIT
License in [LICENSE](LICENSE). Third-party trademarks, brand assets, sounds, and
fonts remain subject to their owners' rights as described in the README.
