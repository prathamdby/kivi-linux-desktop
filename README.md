# Kivi Linux Desktop

Kivi is an unofficial native Linux voice-dictation app built with C++ and Qt Quick for Omarchy and Hyprland. Kivi streams microphone audio to Sarvam's dictation service, shows the live transcript in a floating pill, and pastes the finished text into the active app.

![Record page](docs/screenshots/record.png)

## Features

- **Dictation.** Toggle recording with Alt+Space or hold Right Alt. The Record page shows the live transcript. Settings cover the language hint, style preset, microphone, idle timeout, and auto-paste. Optional voice send uses a user-defined trigger word to stop recording, paste cleaned text, and press Enter when auto-paste is on. An opt-in allows unverified focus. Terminal Enter stays off by default. Press Escape to cancel.
- **Hey Kivi edit.** Select text in another app and press Super+Alt+E. Kivi edits the selection from a spoken instruction and skips passwords and sensitive fields.
- **Pill and sounds.** The floating pill can stay visible, appear only while talking, or stay hidden. Pin it to the top or bottom of the active screen and adjust its size. Optional tones mark start, stop, completion, errors, and blocked actions.
- **Audio when dictating.** Choose whether background music and video keep playing, lower volume, mute, pause MPRIS players, or run through the bass-heavy muffle filter.
- **History.** Search local dictation history. Delete one dictation or clear all history.
- **Dictionary.** Add names, words, and the forms Kivi mishears so it spells them your way. Dictionary entries sync with your Sarvam account.
- **Memory.** Review what Kivi remembers from your corrections and dictionary. Forget or restore entries and toggle learning from corrections.
- **Spoken shortcuts.** Say a trigger and Kivi types the replacement. Shortcuts sync with your Sarvam account and have an account-defined active limit.
- **Styles.** Set writing styles per app, choose original script or roman letters, and add up to six custom rules. Styles sync with your Sarvam account.
- **Privacy & data.** Incognito stops saving new data and turns off when Kivi restarts. Zero data retention and device-only memory keep new history and learned memory on this PC instead of on the server. Schedule deletion of dictation data from Sarvam's servers in 7 days.
- **Plan and usage.** Shows your plan, weekly or monthly word usage, words remaining, reset date, plan benefits, and any active license. Usage also appears in the sidebar account area and refreshes after dictations and on demand.
- **Omarchy and Hyprland integration.** Kivi follows the Omarchy theme and light or dark appearance, uses Hyprland for active-window detection and pill placement, and ships a dictation provider adapter for Omarchy.

## Screenshots

Screenshots show Kivi's dark appearance with a fictional demo account and demo data. They contain no real account information.

| | |
|---|---|
| ![History](docs/screenshots/history.png) | ![Settings](docs/screenshots/settings.png) |
| History | Settings |
| ![Shortcuts](docs/screenshots/shortcuts.png) | ![Dictionary](docs/screenshots/dictionary.png) |
| Spoken shortcuts | Dictionary |
| ![Memory](docs/screenshots/memory.png) | ![Styles](docs/screenshots/styles.png) |
| Memory | Styles |
| ![Clipboard](docs/screenshots/clipboard.png) | ![Privacy and plan](docs/screenshots/privacy.png) |
| Clipboard | Privacy and plan |

## Requirements

- Linux desktop with Qt 6 and LayerShellQt. Required Qt modules: `Core`, `Gui`, `Network`, `Qml`, `Quick`, `QuickControls2`, `DBus`, `WebSockets`, `Sql`, `Test`, and `Multimedia`.
- CMake 3.21 or newer and a C++17 compiler.
- PipeWire or PulseAudio with `parec` for microphone capture.
- PipeWire with `pactl` for the Lower, Mute, and Muffle audio modes. Pause uses MPRIS over D-Bus.
- Hyprland with `hyprctl` for active-window detection, screen context, and pill placement.
- `wtype` and `wl-clipboard` for keyboard input and clipboard paste.
- A Sarvam account for transcription, memory, dictionary, shortcuts, and styles.

The dependency list in [`packaging/PKGBUILD`](packaging/PKGBUILD) is authoritative. CI installs from that file.

## Build, test, install

```bash
git clone https://github.com/prathamdby/kivi-linux-desktop.git
cd kivi-linux-desktop
bin/build          # cmake configure + build into ./build (Release)
bin/test           # builds, then runs the Qt tests with ctest offscreen
cmake --install build --prefix ~/.local
```

Manual build:

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j"$(nproc)"
QT_QPA_PLATFORM=offscreen ctest --test-dir build --output-on-failure
```

Installing to `~/.local` puts `kivi`, `omarchy-dictation-kivi`, and `omarchy-install-dictation-kivi` on your PATH. It installs the Kivi Muffle plugin under `lib/kivi/`, adds `io.github.prathamdby.kivi.desktop` to the app launcher, and installs icons, font licenses, and the README. A system package installs the same files under `/usr`.

## Packaging

The Arch recipe lives in [`packaging/PKGBUILD`](packaging/PKGBUILD) with `packaging/kivi.install` beside it. CI installs dependencies from that PKGBUILD.

The external copy in [omarchy-pkgs](https://github.com/omacom/omarchy-pkgs) belongs at `pkgbuilds/kivi/PKGBUILD` with `pkgbuilds/kivi/kivi.install` beside it. Keep both copies in sync.

```bash
cd packaging
makepkg --printsrcinfo   # validates the recipe metadata
makepkg -si              # builds from the tag archive once the tag exists
```

`build()` configures with `-DCMAKE_INSTALL_PREFIX=/usr`. `package()` runs `cmake --install` under `$pkgdir`. A package and a manual `cmake --install build --prefix /usr` install the same files: `kivi`, `omarchy-dictation-kivi`, and `omarchy-install-dictation-kivi` in `/usr/bin`, `libkivi_muffle.so` in `/usr/lib/kivi`, `io.github.prathamdby.kivi.desktop` in `/usr/share/applications`, hicolor icons, licenses, and `README.md` under `/usr/share/doc/kivi`.

The CMake `project(kivi VERSION ...)` line is the single version source; `kivi --version` prints it. Releases are cut from `main` by the Release workflow, which updates `CMakeLists.txt` and `packaging/PKGBUILD` together, builds and tests the x86_64 package, and attaches it with a `.sha256` file to the GitHub Release. The first release, `v0.1.0`, starts by hand. The PKGBUILD downloads the GitHub archive for `v$pkgver`, which unpacks to `kivi-linux-desktop-$pkgver`. This repository keeps `sha256sums=('SKIP')` because a tagged commit cannot contain the checksum of its own archive. The external `omarchy-pkgs` copy gets the real checksum manually after each release. Read [docs/releasing.md](docs/releasing.md) for dry runs, the first release, recovery, and the omarchy-pkgs step.

## Usage and hotkeys

Run `kivi` to open the window. With no arguments, it connects to the background service and starts the service if needed. The window uses keys `1` through `8` for record, history, settings, shortcuts, dictionary, memory, styles, and clipboard. Press `Space` to record, `Escape` to cancel, `?` for the shortcut overlay, and `Q` to quit.

Configure global hotkeys in Hyprland or Omarchy:

| Keys | Action |
|---|---|
| `Alt+Space` | Toggle dictation in any app |
| Hold `Right Alt` | Hold to talk in any app |
| `Super+Alt+E` | Edit selected text with Hey Kivi |

Command line:

```bash
kivi [--version] [--help] [--status]
kivi --dictation <start|stop|toggle|cancel>
kivi --edit [start|stop|toggle|cancel]
kivi --context-preview [app-class window-title pid]
kivi --selection-preview
kivi --daemon
```

### Omarchy dictation provider

`omarchy-dictation-kivi` is the adapter for Omarchy's dictation provider, and `omarchy-install-dictation-kivi` selects it:

```bash
omarchy-install-dictation-kivi    # or: omarchy default dictation kivi
omarchy-dictation-kivi <start|stop|toggle>
```

The adapter forwards to `kivi --dictation <command>`. Alt+Space toggles and Right Alt holds to talk. The installer verifies `kivi` is installed and adds Kivi's row under Setup > Defaults > Dictation in `~/.config/omarchy/extensions/omarchy-menu.jsonc`. It saves the selection through `omarchy-dictation-use kivi`, reloads Hyprland bindings with `omarchy-restart-hyprctl`, and sends a ready notification. Open Kivi once to sign in to Sarvam.

## Configuration and data

| Purpose | Path |
|---|---|
| Settings | `~/.config/kivi/settings.json` |
| Saved sign-in | Secret Service via `secret-tool` with `service=kivi` and a per-file auth key. Falls back to `~/.local/share/kivi/session.json` with mode 0600. |
| History database | `~/.local/share/kivi/history.sqlite` |
| Encrypted clipboard history | `~/.local/share/kivi/clipboard-history.json` |
| Retained failed recordings | `~/.local/share/kivi/retained-audio/` |
| Deletion state | `~/.local/share/kivi/deletion.sqlite`, `wipe-owed.json` |
| Local control socket | `$XDG_RUNTIME_DIR/kivi/control.sock`, fallback `/tmp/kivi-<uid>/kivi/control.sock` |

Set `KIVI_CONFIG_DIR`, `KIVI_DATA_DIR`, `KIVI_RUNTIME_DIR`, and `KIVI_SOCKET_PATH` to redirect these paths for testing.

## Privacy

Kivi requires a Sarvam account and sends audio to Sarvam's dictation service for transcription. Kivi does not transcribe locally. Dictionary, memory, spoken shortcuts, and styles sync with your Sarvam account unless zero data retention or device-only memory keeps new history and learned memory on your PC. Incognito prevents saving and turns off when Kivi restarts.

You can schedule deletion from Privacy & data. Server data is wiped after 7 days. Completed deletions also purge covered local history, clipboard history, cached account state, and retained failed-take recordings through the durable local deletion ledger. Kivi warns when a local store cannot be cleared immediately.

## Contributing

Read [CONTRIBUTING.md](CONTRIBUTING.md) for build, test, and commit rules, [docs/releasing.md](docs/releasing.md) for the release pipeline, [SECURITY.md](SECURITY.md) for private vulnerability reporting, and [CODE_OF_CONDUCT.md](CODE_OF_CONDUCT.md) for community expectations.

## Unofficial project

This is an unofficial Linux client. Sarvam AI does not endorse or support it. Kivi, Sarvam, their logos, brand assets, bundled sounds, and fonts belong to their respective owners. The MIT license covers original source code only and does not grant rights to third-party trademarks or assets. Bundled fonts remain under their own licenses in `share/licenses/fonts/`. Use of Sarvam's service is subject to Sarvam's terms.

## License

MIT © 2026 Pratham Dubey. See [LICENSE](LICENSE). Omarchy starter attribution and third-party notices live in [NOTICE](NOTICE).
