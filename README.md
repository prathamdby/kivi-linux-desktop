# Kivi Linux Desktop

Kivi is an unofficial native Linux voice-dictation app built with C++ and Qt Quick, designed for Omarchy and Hyprland. You talk, Kivi types: it streams microphone audio to Sarvam's dictation service, shows a live transcript in a floating pill, and pastes the finished text into the active app.

![Record page](docs/screenshots/record.png)

## Features

- **Dictation** — Toggle recording with Alt+Space or hold Right Alt to talk. Live transcript, auto-paste (or copy to the clipboard when auto-paste is off), configurable language hint and style preset, microphone selection, idle timeout, and cancel with Escape.
- **Hey Kivi edit** — Select text in another app and press Super+Alt+E to edit it with a spoken instruction. Kivi won't edit passwords or sensitive fields.
- **Pill and sounds** — A floating pill that can always rest on screen, appear only while talking, or stay hidden; pin it to the top or bottom of the active screen and adjust its size. Optional tones mark start, stop, completion, errors, and blocked actions.
- **Audio when dictating** — Choose what happens to background music and video while a take is active: keep playing, lower volume, mute, pause MPRIS players, or muffle the treble into a bass-forward, club-next-door effect.
- **History** — Searchable local history of finished dictations, with per-item delete and clear-all.
- **Dictionary** — Teach Kivi names and words, including ways it mishears them, so it spells them your way. Synced with your Sarvam account.
- **Memory** — See what Kivi remembers from your corrections and dictionary. Forget or restore entries, and toggle learning from corrections.
- **Spoken shortcuts** — Say a trigger and Kivi types the replacement. Shortcuts live on your Sarvam account and have an account-defined active limit.
- **Styles** — Per-app writing styles, script choice (original script or roman letters), and up to six custom writing rules. Synced with your Sarvam account.
- **Privacy & data** — Incognito mode (nothing saved; takes still paste; turns off when Kivi restarts), zero-data-retention / device-only memory controls, and scheduled deletion of dictation data from Sarvam's servers in 7 days.
- **Plan & usage** — Shows your plan, weekly or monthly word usage with a progress bar, words remaining, reset date, plan benefits, and any active licence. Usage also appears in the sidebar account area and refreshes after dictations and on demand.
- **Omarchy / Hyprland integration** — Follows the Omarchy theme and light/dark appearance, uses Hyprland for active-window and pill placement, and ships a dictation-provider adapter for Omarchy.

## Screenshots

Screenshots use the dark appearance and a fictional demo account and demo data; no real account information is included.

| | |
|---|---|
| ![History](docs/screenshots/history.png) | ![Settings](docs/screenshots/settings.png) |
| History | Settings |
| ![Shortcuts](docs/screenshots/shortcuts.png) | ![Dictionary](docs/screenshots/dictionary.png) |
| Spoken shortcuts | Dictionary |
| ![Memory](docs/screenshots/memory.png) | ![Styles](docs/screenshots/styles.png) |
| Memory | Styles |
| ![Clipboard](docs/screenshots/clipboard.png) | ![Privacy and plan](docs/screenshots/privacy.png) |
| Clipboard | Privacy & plan |

## Requirements

- Linux desktop with Qt 6 (`Core`, `Gui`, `Network`, `Qml`, `Quick`, `QuickControls2`, `DBus`, `WebSockets`, `Sql`, `Test`, `Multimedia`) and LayerShellQt
- CMake 3.21+ and a C++17 compiler
- PipeWire or PulseAudio with `parec` for microphone capture
- PipeWire with `pactl` for the Lower, Mute, and Muffle audio modes; MPRIS-over-D-Bus for Pause
- Hyprland (and `hyprctl`) for active-window detection, screen context, and pill placement
- A Sarvam account for transcription, memory, dictionary, shortcuts, and styles

The authoritative dependency list is [`packaging/PKGBUILD`](packaging/PKGBUILD); CI installs from it.

## Build, test, install

```bash
git clone https://github.com/prathamdby/kivi-linux-desktop.git
cd kivi-linux-desktop
bin/build          # cmake configure + build into ./build (Release)
bin/test           # builds, then runs the Qt tests with ctest offscreen
cmake --install build --prefix ~/.local
```

Or manually:

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j"$(nproc)"
QT_QPA_PLATFORM=offscreen ctest --test-dir build --output-on-failure
```

Installing to `~/.local` puts `kivi`, `omarchy-dictation-kivi`, and `omarchy-install-dictation-kivi` on your PATH, installs the Kivi Muffle plugin under `lib/kivi/`, adds `kivi.desktop` to the app launcher, and installs icons, font licenses, and the README. A system package installs the same files under `/usr`.

## Packaging

The Arch recipe lives in [`packaging/PKGBUILD`](packaging/PKGBUILD), with `packaging/kivi.install` beside it. CI installs dependencies directly from that PKGBUILD.

The external copy published in [omarchy-pkgs](https://github.com/omacom/omarchy-pkgs) belongs at `pkgbuilds/kivi/PKGBUILD` with `pkgbuilds/kivi/kivi.install` beside it; keep the two copies in sync.

```bash
cd packaging
makepkg --printsrcinfo   # validates the recipe metadata
updpkgsums               # after the upstream v0.1.0 tag exists
makepkg -si
```

`build()` configures with `-DCMAKE_INSTALL_PREFIX=/usr`, and `package()` runs `cmake --install` under `$pkgdir`, so a package and a manual `cmake --install build --prefix /usr` install the same files: `kivi`, `omarchy-dictation-kivi`, and `omarchy-install-dictation-kivi` in `/usr/bin`; `libkivi_muffle.so` in `/usr/lib/kivi`; `kivi.desktop` in `/usr/share/applications`; hicolor icons; licenses; and `README.md` under `/usr/share/doc/kivi`.

> The PKGBUILD points at `https://github.com/prathamdby/kivi-linux-desktop`, assumes a `v0.1.0` tag, and has a placeholder `sha256sums=('SKIP')`; update the checksum once the tag is published.

## Usage and hotkeys

Run `kivi` to open the window; with no arguments it connects to the background service and starts it if needed. The window uses keys `1`–`8` for record, history, settings, shortcuts, dictionary, memory, styles, and clipboard, `Space` to record, `Escape` to cancel, `?` for the shortcut overlay, and `Q` to quit.

Global hotkeys (configured in Hyprland/Omarchy):

| Keys | Action |
|---|---|
| `Alt+Space` | Toggle dictation in any app |
| hold `Right Alt` | Hold to talk in any app |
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

The adapter forwards to `kivi --dictation <command>`; Alt+Space toggles and Right Alt holds to talk. The installer verifies `kivi` is installed, adds Kivi's row to `~/.config/omarchy/extensions/omarchy-menu.jsonc` so it appears under Setup > Defaults > Dictation, saves the selection through `omarchy-dictation-use kivi`, reloads Hyprland bindings with `omarchy-restart-hyprctl`, and sends a ready notification. Open Kivi once to sign in to Sarvam.

## Configuration and data

| Purpose | Path |
|---|---|
| Settings | `~/.config/kivi/settings.json` |
| Session / saved sign-in | Secret Service/`secret-tool` (`service=kivi`, per-file auth key); fallback `~/.local/share/kivi/session.json` mode 0600 |
| History database | `~/.local/share/kivi/history.sqlite` |
| Encrypted clipboard history | `~/.local/share/kivi/clipboard-history.json` |
| Retained failed recordings | `~/.local/share/kivi/retained-audio/` |
| Deletion ledger / purge-owed state | `~/.local/share/kivi/deletion.sqlite`, `wipe-owed.json` |
| Local control socket | `$XDG_RUNTIME_DIR/kivi/control.sock` (fallback `/tmp/kivi-<uid>/kivi/control.sock`) |

Paths can be redirected for testing with `KIVI_CONFIG_DIR`, `KIVI_DATA_DIR`, `KIVI_RUNTIME_DIR`, and `KIVI_SOCKET_PATH`.

## Privacy

Kivi requires a Sarvam account. Audio goes to Sarvam's dictation service for transcription; the app does not transcribe locally. Dictionary, memory, spoken shortcuts, and styles sync with your Sarvam account unless zero data retention / device-only memory settings keep new history and learned memory on your PC. Incognito prevents saving and turns off when Kivi restarts. Deletion of dictation data can be scheduled from Privacy & data and wipes server data after 7 days; completed deletions also purge the covered local history, clipboard history, cached account state, and retained failed-take recordings through the durable local deletion ledger, with a warning if any local plane cannot be cleared immediately.

## Contributing

Contributions are welcome. Read [CONTRIBUTING.md](CONTRIBUTING.md) for build
and test steps, [SECURITY.md](SECURITY.md) for private vulnerability reporting,
and [CODE_OF_CONDUCT.md](CODE_OF_CONDUCT.md) for community expectations.

## Unofficial project

This is an unofficial Linux client, not affiliated with, endorsed by, or supported by Sarvam AI. Kivi, Sarvam, and their logos, brand assets, bundled sounds, and fonts belong to their respective owners. The MIT license covers original source code only and does not grant rights to third-party trademarks or assets. Bundled fonts remain under their own licenses in `share/licenses/fonts/`; use of Sarvam's service is subject to Sarvam's terms.

## License

MIT © 2026 Pratham Dubey — see [LICENSE](LICENSE). Omarchy starter attribution and third-party notices live in [NOTICE](NOTICE).
