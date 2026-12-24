# Kivi Windows — Exhaustive Master Decompilation Layout

Generated from the completed artifacts under `/tmp/kivi-full` and the untouched binaries under `/tmp/kivi-re`. No Windows executable was run, no build/test suite was run, and `/home/prathamd/Projects/kivi` was not modified.

This file is the top-level navigator. Detailed evidence lives in:

- `/tmp/kivi-full/app/INDEX.md` — decompiled `Kivi.App.dll` (WPF UI, copy, navigation, surfaces, assets, flags)
- `/tmp/kivi-full/core/INDEX.md` — decompiled `Kivi.Core.dll` + `Kivi.Platform.dll` (REST/WS, storage, hotkeys, audio, paste, automation)
- `/tmp/kivi-full/resources/INDEX.md` — payload, embedded resources, installer resources, localization satellites, proprietary-asset flags
- `/tmp/kivi-full/resources/MANIFEST-extracted.tsv`, `/tmp/kivi-full/resources/MANIFEST-payload.tsv` — machine-readable inventories
- `/tmp/kivi-full/app/COPY_INVENTORY.tsv`, `/tmp/kivi-full/app/COPY_CONSTANTS.tsv` — searchable copy/constants
- `/tmp/kivi-full/rea/` — REA evidence bundles and BAML analyses

---

## 1. Provenance and binary digests

All digests are SHA-256. Sizes are bytes. Paths verified present under `/tmp/kivi-re`.

| Artifact | Path | Size | SHA-256 |
|---|---|---:|---|
| Windows installer/self-contained package | `/tmp/kivi-re/kivi-win-x64.exe` | 116,870,128 | `c95f6d078c776aef483a87a8539a1a62dd049b9c03986b4b856d7570c323b2f1` |
| Velopack payload archive | `/tmp/kivi-re/payload.zip` | 109,290,283 | `30444a2ccf604b9788de9c78be183283ab4e3b70fe5a45e0ed3a8f8042997507` |
| Main WPF application assembly | `/tmp/kivi-re/payload/lib/app/Kivi.App.dll` | 27,887,088 | `e6fed62352d2eddf0908b6e0d3ff373a33f46b59a2452f99cfc280900b54fdf7` |
| Core flow/wire/rest/storage assembly | `/tmp/kivi-re/payload/lib/app/Kivi.Core.dll` | 5,195,248 | `a6150e1eb38da85b3a5795ec0ff718cee5c82a0d1a22d8d996374c1dfcc9b49e` |
| Windows platform integration assembly | `/tmp/kivi-re/payload/lib/app/Kivi.Platform.dll` | 2,508,272 | `23699d5f157c1b352897ed27e464ae4eda8a6902f1955b5052ef47e650c8ca2d` |
| App raw `.resources` container | `/tmp/kivi-full/resources/extracted/_raw-containers/Kivi.App.g.resources` | 12,749,513 | `d9fb19446ca9678225318a12394995f476b074f392860e6adcaada34f09307ff` |
| Platform raw `.resources` container | `/tmp/kivi-full/resources/extracted/_raw-containers/Kivi.Platform.g.resources` | 1,445 | `319c8b78bfa238219c40f6e6d4b54f1f6f3b81447528beaf781ef24336dd3db2` |
| Installer raw `.resources` container | `/tmp/kivi-full/resources/extracted/_raw-containers/Kivi-Setup.g.resources` | 2,919,770 | `83adc3bfb2c64bbd1dd4ff31de83de7d7ea4e0c7d95ad8fac31314a3884aec46` |

Payload identity notes (from `/tmp/kivi-full/resources/INDEX.md`):

- `/tmp/kivi-re/payload.zip` is the decompressed Velopack payload of `kivi-win-x64.exe`; extraction command documented in resources index: `tail -c +4508161 Kivi.setup.exe | head -c 109290283 | sha256sum` reproduces the payload ZIP digest.
- Kivi assemblies report `net10.0-windows7.0`, x64, C# 14 in their `.csproj` files.
- `Kivi.App.dll` is PE32+ .NET/WPF; `Kivi.Core.dll` and `Kivi.Platform.dll` are sibling net10 Windows assemblies.
- `kivi.ico` in `Kivi.App.g.resources` is byte-identical to payload `setup.ico` (`5b3c1ac4c8fadb774694862094fd467410ce2caa00fa315b981bee97ffe0740e`).

---

## 2. Toolchain and exact commands

### 2.1 ILSpyCmd 11.3

Tool/version: `ilspycmd 11.3.0.10298` (`ICSharpCode.Decompiler 11.3.0.10298`), installed under `/tmp/kivi-re/tools/ilspycmd` (and an older copy under `/tmp/kivi-re/tools/ilspycmd-old`).

Exact application decompile (from `/tmp/kivi-full/app/INDEX.md`):

```bash
ilspycmd -p -o /tmp/kivi-full/app/src /tmp/kivi-re/payload/lib/app/Kivi.App.dll
```

Result: exit 0, empty `/tmp/kivi-full/app/ilspy.log`, 907 files, 754 `.cs`, 40 `.xaml`, zero decompiler errors/warnings, all 40 BAML resources decompiled to XAML.

Exact core/platform decompile (from `/tmp/kivi-full/core/INDEX.md`):

```bash
ilspycmd -p -o /tmp/kivi-full/core/core-src /tmp/kivi-re/payload/lib/app/Kivi.Core.dll
ilspycmd -p -o /tmp/kivi-full/core/platform-src /tmp/kivi-re/payload/lib/app/Kivi.Platform.dll
```

Result: both exit 0; `core-src` 813 files, `platform-src` 241 files; no BAML/source failures.

### 2.2 Resource listing/extraction (`ilspycmd`)

Exact commands documented in `/tmp/kivi-full/resources/INDEX.md`:

```bash
mkdir -p /tmp/kivi-full/resources/extracted
ilspycmd --list-resources Kivi.App.dll
ilspycmd --list-resources Kivi.Core.dll
ilspycmd --list-resources Kivi.Platform.dll
ilspycmd --list-resources /tmp/kivi-re/kivi-win-x64.exe
ilspycmd --resource <name> <assembly> -o <tmpdir>   # BAML decompiles to .xaml
ilspycmd --resource Kivi.App.g.resources Kivi.App.dll -o extracted/_raw-containers
ilspycmd --resource Kivi.Platform.g.resources Kivi.Platform.dll -o extracted/_raw-containers
ilspycmd --resource Kivi-Setup.g.resources kivi-win-x64.exe -o extracted/_raw-containers
# 221 satellite .resources.dll under lib/app/<lang>/:
ilspycmd --list-resources <sat.dll> ; ilspycmd --resource <container> <sat.dll> -o <tmpdir>
# installer static inspection (never executed):
file /tmp/kivi-re/kivi-win-x64.exe ; binwalk /tmp/kivi-re/kivi-win-x64.exe ; strings kivi-win-x64.exe
tail -c +4508161 Kivi.setup.exe | head -c 109290283 | sha256sum   # == payload.zip SHA-256
```

Extraction outcome: 159 Kivi embedded resources extracted (App 150, Platform 8, Core 1), 14 installer resources (13 WPF resources/assets + nested `Kivi.setup.exe`), 3 raw containers, 221 satellite containers; 397 files under `extracted/`, 0 failures.

### 2.3 REA 7.2.0 evidence artifacts

REA evidence is stored as REA evidence-format 2 bundles and analysis-view projections. The artifact files do not preserve a shell invocation, but they record exact provider operations and parameters:

- Assembly identity/features/views: provider `rea-analysis-view` v1; operations `inspect_analysis_view` / `inspect_pe` / `inspect_managed_features`; subjects are the three DLLs by digest above.
- Raw `.resources` extraction: provider `rea-artifact-graph` (`extract_artifact`), input `/tmp/kivi-full/resources/extracted/_raw-containers/Kivi.Platform.g.resources`, output root `/tmp/kivi-full/rea/platform-extracted`.
- BAML reader: provider `rea-baml` (`REA WPF BAML reader`, v1), operation `inspect_baml`, e.g. `path=/tmp/kivi-full/rea/platform-extracted/tray/traypopover.baml`, limits `max_file_bytes=16777216`, `max_records=262144`, `max_elements=16384`, `max_text_bytes=67108864`.
- REA version in the extraction brief: **REA 7.2.0**; artifacts themselves carry `evidence_format: 2`.
- Some REA evidence bundles include explicit coverage/limitations (e.g. 40 metadata issues in `Kivi.App.dll`; serialized WPF values listed by serializer, not decoded).

Exact REA pointer paths and per-file summaries are in §9 below.

### 2.4 Copy/search aids

- `/tmp/kivi-full/app/COPY_INVENTORY.tsv`: 12,072 rows (`file`, `line`, `kind`, `text`) covering every string literal in every `.cs` plus UI-bearing XAML attributes (`Text`, `Content`, `Header`, `Title`, `Subtitle`, `ToolTip`, `Placeholder`, `Label`, `AutomationProperties.Name/HelpText`, `ClearLabel`, `Watermark`).
- `/tmp/kivi-full/app/COPY_CONSTANTS.tsv`: 412 named `const string` declarations (`file`, `line`, `name`, `value`).
- No localization/resource layer exists in `Kivi.App.dll`; English copy is directly in C#/XAML.

---

## 3. Directory tree map and file counts

Root layout verified under `/tmp/kivi-full`:

```text
/tmp/kivi-full/
├── MASTER_INDEX.md                     # this file
├── app/                                # Kivi.App.dll decompile (24 MiB)
│   ├── INDEX.md                        # 566 lines, UI/feature index
│   ├── src/                            # 907 decompiled files
│   ├── COPY_INVENTORY.tsv              # 12,072 rows
│   ├── COPY_CONSTANTS.tsv              # 412 rows
│   ├── resources-list.txt              # 150 manifest resources
│   ├── g-names.txt                     # g.resources entry names
│   └── ilspy.log                       # empty (successful)
├── core/                               # Kivi.Core + Kivi.Platform (6.3 MiB)
│   ├── INDEX.md                        # 510 lines, core/platform index
│   ├── core-src/                       # Kivi.Core.dll: 813 files
│   └── platform-src/                   # Kivi.Platform.dll: 241 files
├── resources/                          # payload + resource extraction (154 MiB)
│   ├── INDEX.md                        # 1,154 lines, resource index
│   ├── MANIFEST-extracted.tsv          # 397 rows
│   ├── MANIFEST-payload.tsv            # 543 rows
│   └── extracted/                      # 397 extracted files
│       ├── Kivi.App/                   # 150 files
│       ├── Kivi.Core/                  # 1 file
│       ├── Kivi.Platform/              # 8 files
│       ├── Installer/                  # 14 files
│       ├── FrameworkSatellites/        # 221 files across 13 languages
│       └── _raw-containers/            # 3 raw .resources files
└── rea/                                # REA evidence (33 MiB)
    ├── *.json / *-summary.json / *.err # 37 top-level files
    ├── baml/                           # 80 files = 40 *.baml.json + 40 *.summary.json
    ├── g-extracted/                    # 148 extracted Kivi.App.g.resources entries
    └── platform-extracted/             # 1 file: tray/traypopover.baml
```

### 3.1 Count table

| Area | Count | Notes |
|---|---:|---|
| `app/src` total | **907** | 754 `.cs`, 40 `.xaml`, 60 `.png`, 20 `.jpg`, 13 `.ttf`, 12 `.otf`, 3 `.json`, 2 `.ico`, `app.manifest`, `Kivi.App.csproj`, Mermaid JS |
| App XAML | 40 | 25 UI/control/window + 5 onboarding asset XAML + 10 theme dictionaries |
| App BAML | 40/40 | all decompiled to XAML |
| App `g.resources` entries | 148 | 40 BAML + 108 assets/fonts |
| App manifest resources | 150 | 148 in `g.resources` + 2 direct (`WhatsNew.json`, `mermaid.min.js`) |
| App images | 80 | 60 PNG + 20 JPG under `assets/` |
| App fonts | 25 | 13 TTF + 12 OTF under `fonts/` |
| `app/src` top-level dirs | 36 + files | 195 Services, 87 assets, 77 Views.Shell, 53 Views.Pages, 50 Controls.Kit, 42 Views.Pages.Dictionary, 40 ViewModels.History, 40 Drawing, 37 Views.Onboarding, 33 StylesV3, 31 Shortcuts, 27 Controls.Shell, 25 fonts, 21 Services.Analytics, 17 Kivi.App, 13 Personas, 13 Controls.History, 12 Auth, 10 themes, 10 Services.Personas, 10 Data, 9 ViewModels.Personas, 8 ViewModels, 7 PageHelp, 7 Onboarding.WindowsApps, 7 ViewModels.StylesV3, 5 Themes, 3 Views, 2 Tray, 2 Services.Flags, plus 11 small dirs/files |
| `core/core-src` | **813** | 811 `.cs` + `Kivi.Core.Shortcuts.ShortcutPhraseLists.txt` + `Kivi.Core.csproj` |
| `core/platform-src` | **241** | 232 `.cs` + 7 WAV earcons + `TrayPopover.xaml` + `tray/` empty dir + `Kivi.Platform.csproj` |
| `resources/extracted` total | **397** | 150 App + 1 Core + 8 Platform + 14 Installer + 221 FrameworkSatellites + 3 raw containers |
| Payload files | **543** | 243,808,787 bytes uncompressed; categories below |
| Payload categories | 8 | dotnet-runtime 248; satellite-localization 221; thirdparty-lib 53; app-assets-config 7; kivi-app 7; package-metadata 4; velopack-updater 2; native-loader 1 |
| REA top-level | 37 | identity/features/boundaries summaries + full JSON, `.err` files, extraction summaries |
| REA BAML evidence | 80 | 40 `.baml.json` analyses + 40 `.summary.json` views |
| REA `g-extracted` | 148 | extracted entries mirroring `Kivi.App.g.resources` (40 BAML + 108 assets/fonts) |
| REA `platform-extracted` | 1 | `tray/traypopover.baml` |
| REA total files | **266** | 37 + 80 + 148 + 1 |

### 3.2 App `src` subdirectory breakdown

Largest namespaces/directories (file counts verified with `find`):

```text
Kivi.App.Services                 195
assets                             87
Kivi.App.Views.Shell               77
Kivi.App.Views.Pages               53
Kivi.App.Controls.Kit              50
Kivi.App.Views.Pages.Dictionary    42
Kivi.App.ViewModels.History        40
Kivi.App.Drawing                   40
Kivi.App.Views.Onboarding          37
Kivi.App.Views.Pages.StylesV3      33
Kivi.App.Views.Pages.Shortcuts     31
Kivi.App.Controls.Shell            27
fonts                              25
Kivi.App.Services.Analytics        21
Kivi.App                            17
Kivi.App.Views.Pages.Personas      13
Kivi.App.Controls.History          13
Kivi.App.Views.Auth                12
themes                             10
Kivi.App.Services.Personas         10
Kivi.App.Data                      10
Kivi.App.ViewModels.Personas        9
Kivi.App.ViewModels                 8
Kivi.App.Views.Pages.PageHelp       7
Kivi.App.Views.Onboarding.WindowsApps 7
Kivi.App.ViewModels.StylesV3        7
Kivi.App.Themes                     5
Kivi.App.Views                      3
Kivi.App.Views.Tray                 2
Kivi.App.Services.Flags             2
CommunityToolkit.Mvvm.ComponentModel.__Internals 2
Properties                          1
Kivi.App.Services.StylesV3          1
Kivi.App.Controls                   1
plus top-level app.manifest, Kivi.App.csproj, app.ico, kivi.ico,
Kivi.App.WhatsNew.json, Kivi.App.Assets.Mermaid.mermaid.min.js,
and generated Collection-expression helpers
```

---

## 4. Exhaustive table of contents of the artifact indexes

### 4.1 `/tmp/kivi-full/app/INDEX.md` (566 lines)

1. `## 1. Decompilation inventory and failures`
2. `## 2. Application shell and startup lifecycle`
   - `### 2.1 Process entry and command-line handling (Kivi.App/Program.cs)`
   - `### 2.2 App startup (Kivi.App/App.xaml.cs)`
   - `### 2.3 Main window (Kivi.App/MainWindow.xaml, .xaml.cs)`
3. `## 3. Navigation model`
   - `### 3.1 Sections (ViewModels/AppSection.cs)`
   - `### 3.2 Declared rail groups (ViewModels/AppNavigation.cs:39-57)`
   - `### 3.3 Settings pane aliases (ViewModels/SettingsModel.cs:93-100)`
4. `## 4. Global keyboard map`
5. `## 5. Surface catalog`
   - `### 5.1 Top-level windows / hosted surfaces`
   - `### 5.2 Page classes (all UserControls)`
6. `## 6. Page-by-page UI and behavior`
   - `### 6.1 Record (Home)`
   - `### 6.2 History`
   - `### 6.3 Clipboard`
   - `### 6.4 Styles V3`
   - `### 6.5 Personas (legacy Styles fallback)`
   - `### 6.6 Dictionary / Memory`
   - `### 6.7 Shortcuts`
   - `### 6.8 Settings`
   - `### 6.9 Hidden Analytics page`
   - `### 6.10 Hidden Leaderboard / Shared terms / Stub`
   - `### 6.11 Sidebar and account surfaces`
   - `### 6.12 Shell overlays and dialogs`
   - `### 6.13 Tray`
   - `### 6.14 Authentication`
   - `### 6.15 Onboarding`
   - `### 6.16 Orb, transcript box and floating overlays`
7. `## 7. Feature behavior by theme`
   - `### 7.1 Privacy & data`
   - `### 7.2 Dictionary / Memory`
   - `### 7.3 Styles`
   - `### 7.4 Shortcuts`
   - `### 7.5 Clipboard`
   - `### 7.6 Analytics / telemetry`
   - `### 7.7 Updates`
   - `### 7.8 Microphone`
   - `### 7.9 Theme / appearance`
8. `## 8. Settings search catalog (all 36 entries, exact titles/sections)`
9. `## 9. Feature flags, kill switches, environment gates`
10. `## 10. Assets, resources, and fonts`
11. `## 11. Things not in this assembly / not decompilable from Kivi.App.dll`
12. `## 12. Quick file-to-surface map`
- `### Verification note`

### 4.2 `/tmp/kivi-full/core/INDEX.md` (510 lines)

1. `## 1. Endpoints, hosts and headers`
   - `### 1.1 Service endpoints (Endpoints.cs, KiviEndpoint.cs)`
   - `### 1.2 HTTP headers and request conventions`
2. `## 2. REST API (KiviRestClient + related clients)`
   - `### 2.1 Health, readiness, box snapshot`
   - `### 2.2 Sessions, edit, usage, billing, telemetry, feedback`
   - `### 2.3 POST v1/edit wire shapes`
   - `### 2.4 Personas and formatting preferences (v1)`
   - `### 2.5 Memory forest, dictionary metadata, account bootstrap`
   - `### 2.6 Privacy, ZDR, retention, deletion`
   - `### 2.7 Spoken shortcuts and imports`
   - `### 2.8 History sync, snippet sync and revisions`
   - `### 2.9 Feature flags`
   - `### 2.10 Styles v2/v3 REST`
3. `## 3. WebSocket dictation protocol`
   - `### 3.1 Connection and handshake`
   - `### 3.2 Audio binary frames and KAF1`
   - `### 3.3 Server JSON message types`
   - `### 3.4 Budgets and timing`
   - `### 3.5 Failure/close model`
4. `## 4. Prompts, personas, instructions, and session prompt models`
5. `## 5. Cue / sound / haptic catalog`
6. `## 6. Hotkeys and keyboard parsing`
   - `### 6.1 Defaults and binding`
   - `### 6.2 Chord storage/parsing`
7. `## 7. Persona/style v1 catalog and local storage`
8. `## 8. Memory, dictionary, shortcut local models`
9. `## 9. Clipboard, paste and clipboard-monitor logic`
   - `### 9.1 Contracts`
   - `### 9.2 Platform paste mechanics`
10. `## 10. Analytics`
    - `### 10.1 Record and transport`
    - `### 10.2 REST telemetry and feedback`
11. `## 11. Feature flags and kill switches`
12. `## 12. Storage formats and data locations`
13. `## 13. Other modules / user-visible behavior`
    - `### 13.1 Audio and microphone`
    - `### 13.2 Orb UI model`
    - `### 13.3 Evidence/box snapshot`
    - `### 13.4 Editing, autocomplete, spreadsheet`
    - `### 13.5 Platform automation/context/frontmost/tray/lifetime`
14. `## 14. Undecodable / absent / caveats`

### 4.3 `/tmp/kivi-full/resources/INDEX.md` (1,154 lines)

- `## Summary`
- `### Payload breakdown`
- `## Extracted tree`
- `## Extraction commands (exact)`
- `## 1. Embedded resources - Kivi.App.dll (150)`
- `## 2. Embedded resources - Kivi.Core.dll (1)`
- `## 3. Embedded resources - Kivi.Platform.dll (8)`
- `## 4. Installer kivi-win-x64.exe embedded resources (14)`
- `## 5. Raw resource containers (3)`
- `## 6. Non-embedded payload assets and metadata`
  - `### Bundled fonts inventory (25 unique fonts)`
  - `### Audio (7 WAV earcons, Kivi.Platform.dll)`
- `## 7. Localization / satellite resource assemblies (221)`
- `## 8. Proprietary assets and missing resources (flags)`
- `## 9. Complete payload file manifest (543 files)`

---

## 5. Application surfaces: all windows, pages, dialogs, overlays, panes

### 5.1 Top-level windows and hosted surfaces

| Surface | File / type | Trigger / role |
|---|---|---|
| Startup window | `Kivi.App.Views/StartupWindow.cs` | Initialization; failure UI with quit/send report |
| Splash | `Kivi.App.Views.Auth/SplashWindow.cs` | Slow restore >250 ms; hidden on sign-in launch |
| Sign-in / account | `Kivi.App.Views.Auth/SignInScreen.xaml(.cs)` | Not signed in / sign-out / sign-in request |
| Main window | `Kivi.App/MainWindow.xaml(.cs)` | Normal shell (title `kivi`, 1180x760, min 640x400, custom chrome) |
| Main onboarding host | `MainWindow.OnboardingHost` + `Kivi.App.Views.Onboarding/OnboardingExperience.cs` | First-run/replay/new-account onboarding |
| Microphone-off overlay | `Kivi.App.Views.Shell/MicrophoneOffPage.cs` | Mic refused/off |
| Tray popup | `Kivi.App.Views.Tray/TrayLedgerView.xaml(.cs)` | Notification-area icon popup |
| Orb + transcript box | `Kivi.App.Drawing/*` + `App.xaml.cs`/`MainWindow.xaml.cs`/`DictationOrchestrator.cs` | Resident layered GDI/D3D-drawn overlay, no WPF window XAML |
| Box edit popup | `Kivi.App.Views.Onboarding/BoxEditPopup.cs` | Editing transcript box / ask Kivi to edit |
| Clarification popup | `Kivi.App.Views.Onboarding/ClarificationPopup.cs` | Hey Kivi clarification question |
| Notice window | `Kivi.App.Views.Shell/KiviNoticeWindow.cs` | Fatal/startup/sign-in/already-running/usage notices |
| Licence notice | `Kivi.App.Views.Shell/LicenceNotice.cs` | Partner licence activation |
| Partner offer banner | `SignInScreen.xaml` (`PartnerOfferBanner`) | Campaign offer during sign-in |

### 5.2 Pages (all `UserControl`s)

| AppSection | Page file | Reachable | Notes |
|---|---|---|---|
| Record (Home) | `Kivi.App.Views.Pages/RecordPage.xaml(.cs)` | Yes, sidebar/Ctrl+1 | Main home |
| History | `.../HistoryPage.xaml(.cs)` | Yes, sidebar/Ctrl+2 | Lists/sheets/help |
| Clipboard | `.../ClipboardPage.xaml(.cs)` | Programmatic only | Accessible but no rail row |
| Styles V3 | `Kivi.App.Views.Pages.StylesV3/StylesV3Page.cs` (pure C#) | Yes, sidebar/Ctrl+5 | Flag `styles_v3_page`; fallback Personas |
| Personas fallback | `.../PersonasPage.xaml(.cs)` + `Views.Pages.Personas/*` | When StylesV3 fallback | Legacy styles UI |
| Presets | mapped to Styles by `LaunchDestination` | No standalone page | Legacy enum |
| Memory (Dictionary) | `.../MemoryPage.xaml(.cs)` | Yes, sidebar/Ctrl+3 | Dictionary/import |
| Shortcuts | `.../ShortcutsPage.xaml(.cs)` | Yes, sidebar/Ctrl+4 | Shortcut phrases |
| Settings | `.../SettingsPage.xaml(.cs)` | Yes, Ctrl+, / menus / tray | Nine pane aliases / panes below |
| Analytics | `.../AnalyticsPage.xaml(.cs)` | Hidden | Local analytics dashboards |
| Shared terms | `.../SharedTermsPage.xaml(.cs)` | Hidden | Team dictionary prototype |
| Leaderboard | `.../LeaderboardPage.xaml(.cs)` | Hidden | Weekly leaderboard prototype |
| Stub | `.../StubPage.xaml(.cs)` | Dead (`ClipboardStub()`) | Placeholder |

Declared sections (`AppSection`): `Record`, `History`, `Clipboard`, `Styles`, `Presets`, `Memory`, `Shortcuts`, `Analytics`, `SharedTerms`, `Leaderboard`, `Settings`. Visible launch rail: **Home, History, Dictionary, Shortcuts, Styles** (Settings via account/help/tray/Ctrl+,; Clipboard programmatic).

### 5.3 Settings panes and row groups

Pane aliases (`ViewModels/SettingsModel.cs`): `dataPrivacy -> privacy`, `system -> microphone`, `advanced -> about`, `org -> plan`.

Groups: **Kivi** (`General`, `Shortcuts`, `The orb`, `Microphone`, `Permissions`); **You** (`Privacy & data`, `Plan & billing`, `Account`); **App** (`About`). General rows include Appearance (`Light`, `Dark`, `System`) and Behavior (`Open at restart`, inactivity timeout, etc.); Shortcuts has Kivi key and Hey Kivi mode; The orb has position/look/size/pill size; Microphone has access status/test; Permissions has microphone and nearby-text capture; Privacy & data has ZDR banner, device-only memory, Incognito, retry failed dictations, deletion scheduling, org policy; Plan & billing has plan/usage rows; Account has profile and sign out; About has version/help/privacy links. Settings search catalog has **36 entries** with exact titles/sections in `app/INDEX.md` §8.

### 5.4 Dialogs, menus, sheets, popups, notices

- `Kivi.App.Views.Shell/HowToDialog.cs`, `HowToView.cs`, `HowToScript.cs` — How to use Kivi (`Dictate`, `Voice edit`, `Hey Kivi` tabs)
- `Kivi.App.Views.Shell/HelpMenu.cs`, `HelpMenuContent.cs`, `HelpMenuRow.cs`, `HelpCheck.cs`, `HelpProblemBlock.cs` — help menu and problem blocks
- `Kivi.App.Views.Shell/AccountMenu.cs`, `AccountCard.cs`, `AccountUsagePresentation.cs`, `MenuRow.cs` — account/usage menu
- `Kivi.App.Views.Shell/ShortcutsSheet.cs` — keyboard shortcuts sheet
- `Kivi.App.Views.Shell/ReportDialog.cs`, `ReportDialogView.cs`, `HistoryReportSender.cs` — problem/history report dialogs
- `Kivi.App.Views.Shell/MistakeReportDialogView.cs` — mistake report dialog
- `Kivi.App.Views.Shell/WhatsNewDialog.cs` — what's-new dialog
- `Kivi.App.Views.Shell/ProfilePicker.cs` — profile image picker
- `Kivi.App.Views.Shell/KiviNoticeWindow.cs`, `LicenceNotice.cs` — notices
- `Kivi.App.Views.Shell/PermissionStrip.cs`, `ConnectivityBanner.cs` — banners
- `Kivi.App.Views.Pages/DictMenuItem.cs`, `RecordShareSheet.cs`, `SettingsStorageHealthNotice.cs`; `Kivi.App.Views.Pages.Dictionary/DictImportDialog.cs`
- `Kivi.App.Controls.Kit/KitDialogLayer.cs`, `KitDialogLayout.cs`, `KitDialogStage.cs`, `KitMenuLayer.cs`, `KitMenuPill.cs`, `KitToastLayer`, `KitHints`, `KitSearchCapsule`, `KitSegmented`, `KitSwitch`
- `Kivi.App.Controls.History/HistoryMenuItem.cs`, `HistoryMenus.cs`
- `Kivi.App.Controls.Shell/OverlayScrollBars.cs`
- `Kivi.App.Views.Onboarding/BoxEditPopup.cs`, `ClarificationPopup.cs`, `SceneHost.cs`, `OnboardingExperience.cs`, `OnboardingView.xaml`
- Floating overlays: `Kivi.App.Drawing/FloatingOverlayChrome.cs`, `FloatingOverlayClipboard.cs`, `FloatingOverlayNotice.cs`, `EmbeddedOrbView`, renderers
- `Kivi.App.Views.Shell/HistoryReport.cs` and outcomes; `Kivi.App.Services/TrayMenuPresentation.cs`

### 5.5 Onboarding, auth, tray component families

- Auth: `AuthBusyContent`, `AuthDeadline`, `AuthPasswordRules`, `OtpCodeBox`, `PasswordRequirements`, `PasswordReveal`, `RegionRefusal`, `ResendCooldown`, `SignInScreen.xaml(.cs)`, `SignInSupportMail`, `SplashWindow`
- Onboarding: `BoxEditEdges/Kind/Popup/Result`, `ClarificationPopup`, `OnboardingExperience`, `SceneHost`, `OnboardingWindowSizing`, `OnboardingView.xaml`, plus `WindowsApps/*` (`DecorativeLayer`, `KiviText`, `OnboardingLessonApp`, `OnboardingWindowsDesktop`, `WindowsApp`, `WindowsAppMarks`, `WindowsChrome`)
- Tray: `TrayLedgerView.xaml(.cs)`; Platform `TrayPopover.xaml`
- Orb/transcript drawing: `OrbRenderer`, `TranscriptBoxRenderer`, `SatellitesRenderer`, `HintPillsRenderer`, `ConversationLayout`, `ConversationCard`, `StepFaultGuard`, etc. under `app/src/Kivi.App.Drawing`

---

## 6. REST, WebSocket, hosts, and protocol highlights

### 6.1 Service endpoints (verified in `core/INDEX.md` §1.1)

| Kind | WebSocket | REST base |
|---|---|---|
| Qa | `wss://kivi.aws-qa.sarvam.ai/v1/dictate/stream` | `https://kivi.aws-qa.sarvam.ai/` |
| Staging | `wss://kivi.aws-staging.sarvam.ai/v1/dictate/stream` | `https://kivi.aws-staging.sarvam.ai/` |
| Prod | `wss://kivi.sarvam.ai/v1/dictate/stream` | `https://kivi.sarvam.ai/` |
| Local | `ws://127.0.0.1:8788/v1/dictate/stream` | `http://127.0.0.1:8788/` |
| Custom | normalized `/v1/dictate/stream` | scheme derived `wss`→`https`, `ws`→`http` |

Additional endpoints: auth landing `<REST>/auth/done/windows`, Google start `<REST>/auth/google/start` (Prod), campaigns Prod `https://campaigns.sarvam.ai` / Staging `https://campaigns.aws-staging.sarvam.ai` / Qa `https://campaigns.aws-qa.sarvam.ai`, ProductName header `kivi-app-windows`. Override precedence: `KIVI_ENDPOINT_OVERRIDE` env, `%APPDATA%/Kivi/endpoint-override.txt`, assembly metadata `KiviEndpointLock`; campaign overrides `KIVI_CAMPAIGN_OVERRIDE` / `%APPDATA%/Kivi/campaign-override.txt`. Auth realm: Prod Kratos `https://login.sarvam.ai/identity/` + org `https://auth.sarvam.ai/`; Staging `https://login.azure-stage01.sarvam.ai/identity/` + `https://auth.azure-stage01.sarvam.ai/`.

Headers: `User-Agent: Kivi/<version> (Windows NT <os>; <arch>)`, `X-Client-Platform: windows`, `X-Client-Version`, `X-Client-Timezone`, optional `X-Client-Build`, `Authorization: Bearer <JWT>`, `X-Client-Install-Id`, `X-History-Sync-Epoch`, `traceparent`. WS also sends `X-Kivi-Connection-ID` (not incognito). All routes below are relative to REST base.

### 6.2 Complete REST endpoint list (from `core/INDEX.md` §2 and route literals)

| Method | Route | Purpose / wire highlights |
|---|---|---|
| GET | `health` | Health probe status |
| GET | `ready` | Readiness; checks `contracts.hey_kivi_edit`, `contracts.hey_kivi_edit_enabled`; capability read for Box snapshot |
| POST | `v1/box-snapshot` | Caller-supplied JSON → `BoxSnapshotReceipt` (`Sent|Retryable|Dropped`) or `BoxSnapshotResult` (`ok`, `stored`, `reason`, `code`, `claimable`, `brain_enqueued`) |
| POST | `v1/edit` | `EditEndpointRequest` → `EditEndpointResult` (`formatted_text`/`text`, `request_id`, `resolved_preset`, etc.); Hey Kivi envelope v2 (`HeyKiviResponseEnvelope/Step`) |
| GET | `v1/sessions/{session_id}/final` | `LateFinalResult` (`Completed|InProgress|NotReady|Failed|UnknownOrExpired|RouteUnavailable`); 409/404 mapped |
| GET | `v1/usage` | Usage JSON; optional tenant-scoped `JwtTenantScope` |
| GET | `v1/billing/entitlement` | Billing entitlement JSON |
| POST | `v1/billing/campaign-grant` | Partner grant serialized (`PartnerRedeemResult`) |
| POST | `v1/telemetry/dictation_completed` | Dictation completion telemetry JSON |
| POST | `v1/telemetry/client_events` | Batch JSON string from spool → accepted count/status |
| POST | `v1/feedback` | `DictationFeedback.Body` (`verdict up|down|clear`, take/result/target/platform/version) |
| POST | `v1/reports` | `ProblemReportUpload` or `HistoryReportUpload` (`kind`, note, logs/zip, version/os/build/device/locale) |
| POST | `v1/entity/extract` | Dictation evidence record → `EvidenceReceipt` + optional `brain_job_id` |
| GET | `v1/background-jobs?limit=500` | Memory-brain job status |
| GET | `v1/personas` | `PersonaListResponse` |
| GET | `v1/personas/apps` | `PersonaAppListResponse` |
| PUT | `v1/personas/apps/assignment` | Assign app to persona (`expected_persona_slug?`) |
| GET | `v1/persona-cosmetic-styles?persona_slug=` | Cosmetic style list |
| PUT | `v1/persona-cosmetic-styles` | Upsert cosmetic style (`display_name`, noise/formality/punctuation/romanize, custom instructions) |
| GET | `v1/format-preferences?persona_slug=` | `FormatPreferencesRow` |
| PUT | `v1/format-preferences` | Base/selected presets, overrides, custom instructions, conflict choices |
| POST | `v1/compile-custom-instructions` | `CompiledInstructions{bullets,compiled,rejected,rejection_reason,directives}` |
| POST | `v1/format-preview` | Preview or `FormatPreviewResult` with degradation/recovery |
| POST | `v1/persona-app-style-overrides/apply-to-persona` | Apply app override to persona, returns cleared count |
| GET | `v1/persona-app-style-overrides?app_bundle_id=` | App override envelope |
| PUT | `v1/persona-app-style-overrides` | Upsert app override |
| DELETE | `v1/persona-app-style-overrides?app_bundle_id=` | Delete app override |
| POST | `v1/account-memory/bootstrap` | Account/org bootstrap with `request_id`, profile, organizations |
| GET | `v1/memory-forest?dictionary_metadata=1` | `MemoryForest` (trees/tombstones/scopes) |
| POST | `v1/memory-forest?dictionary_metadata=1` | Create memory (`creation_id`, canonical words, description, scope refs, aliases, categories) |
| PATCH | `v1/memory-forest/objects/{id}?dictionary_metadata=1` | Edit memory object (non-empty PATCH guard) |
| PUT | `v1/memory-forest/objects/{id}/learning-enabled?dictionary_metadata=1` | Toggle learning |
| DELETE | `v1/memory-forest/objects/{id}?dictionary_metadata=1&mode=object|subtree` | Delete object/subtree |
| POST | `v1/memory-forest/objects/{owner_id}/aliases?dictionary_metadata=1` | Add heard alias |
| POST | `v1/memory-forest/tombstones/{tombstone_id}/restore?dictionary_metadata=1` | Restore tombstone |
| GET | `v1/privacy-settings` | `PrivacySettingsWire` |
| PUT | `v1/privacy-settings` | `{data_retention_enabled}` |
| POST | `v1/privacy-settings/deletion-request` | Schedule purge (`pending`, `purge_at`) |
| DELETE | `v1/privacy-settings/deletion-request` | Cancel purge (`cancelled`) |
| PUT | `v1/org/privacy-policy` | ZDR/privacy policy (`enforce_zdr`, `privacy_mode`, `enforce_privacy_mode`) |
| GET | `v1/spoken-shortcuts?limit=1..100&cursor=` | Paged shortcuts (`next_cursor`, counts) |
| POST | `v1/spoken-shortcuts` | Create (`creation_id`, trigger, replacement, description) |
| PATCH | `v1/spoken-shortcuts/{id}` | Edit trigger/replacement/description |
| DELETE | `v1/spoken-shortcuts/{id}` | Delete shortcut |
| GET | `v1/data-imports/status?source=wispr_flow` | Import status/undo state |
| POST | `v1/data-imports` | Import up to 5,000 items, 300 s timeout |
| GET | `v1/history/sync?limit=1..1000[&include_unscoped=1][&cursor=...]` | History page (`contract_version==1`, upserts/tombstones/revisions/cursor/scope/epoch) |
| GET | `v1/snippets?select=*&user_id=...&order=updated_at.desc&limit=...` | Latest snippets |
| GET | `v1/snippets/sync?epoch_scope=workspace&limit=1..2000[&cursor=...]` | Snippet sync page |
| POST | `v1/snippets?on_conflict=id` | Push snippet (`SnippetRowWire`); 409 conflict lookup/CAS handling |
| DELETE | `v1/snippets?select=*&id=eq.<id>` | Delete snippet with idempotency/epoch handling |
| GET | `v1/flags` | `FeatureFlagSet` JSON `{rev, flags:{name:{enabled,variant?,attributes?}}}` |
| GET | `v2/persona-styles` or `v3/persona-styles` (prefix) | Styles snapshot |
| PATCH | `{prefix}/personas/{slug}` | Save persona active card (`compile_fallback`, `saved_as_typed`) |
| PUT | `{prefix}/app` | Save app style (`bundle_id`, `persona_slug`, active card) |
| PUT | `{prefix}/rules` | Save rules for `everywhere|persona|app` with revision/exclusions; returns `StylesRulesSaveResult` |
| PUT | `{prefix}/script` | `{romanize}` |
| DELETE | `{prefix}/app?app_bundle_id=` | Remove app override → `{undo_available}` |
| POST | `{prefix}/app/undo-reset` | Undo reset app |
| POST | `{prefix}/app/apply-to-style` | Apply app override to style |
| PUT | `{prefix}/apps/assignment` | Assign app target persona |
| POST | `{prefix}/apps/place` | Batch place apps in personas |
Styles v3 routing is enabled by `styles_v3_page` / `StylesPlatformRouting.Enabled`, owner-scoped per account; `StylesPath.Apply(owner)` sets WS `custom_rules_mode: "stacked"`.

### 6.3 WebSocket dictation protocol (`/v1/dictate/stream`)

- Connect: optional proxy route, `KeepAliveInterval=0`, 8 KiB receive buffer; headers as above; HTTP 401/403 → `UNAUTHORIZED`/“sign-in needed”; 12 s connect timeout.
- Handshake: server `ack` (may include `session_id`, privacy fields, `audio_protocols[]`); client sends `context` text frame (`type:"context"`, `transcription_mode` default `"codemix"`, `formatting_enabled` true, `session_id`, `auto_persona_resolution`, `client_capabilities.spoken_shortcuts_v1`, `supports_formatting_progress`, `incognito`, …).
- End of speech: `type:"end_of_speech"` plus optional `trace_id`, app style preset, language hint, focused field/app metadata, screen nodes, context fields (`general_app_style_preset`, persona assignments, format prefs, `custom_rules_mode`, rules/script).
- Audio: legacy raw PCM binary chunks; addressed `addressed_pcm_v1` uses `KAF1` big-endian packets (magic `KAF1`, sequence/timing metadata; see `core/INDEX.md` §3.2). Client sends `audio_ack`/`audio_incomplete` handling with sequence ranges.
- Server JSON kinds (`WireDecoder`): `speech_start`, transcript/partial/final/formatting-progress messages, `error` (`code` default `ERROR`, `message`), `pong`, `auth_refresh_ack`, `audio_ack`, `audio_incomplete` (`socket_generation`, `highest_contiguous_sequence`, `accepted_frame_count`, `missing_ranges`), `audio_complete` (`frame_count`, `pcm_sha256`), unknown raw type preserved.
- Budgets: ack 4000 ms; auth refresh 4000 ms; ping 20 s / 2 pong misses; 300 pending frames; final 20 s; formatting cap 120 s; delivery wait 60 s; recovery visible cap 60 s; offline escalate 60 s; see `/tmp/kivi-full/core/core-src/Kivi.Core.Wire/DictationBudgets.cs`.
- Failure model: `WireException(code,message,ConnectionFailure?)`, `ConnectionFailureClassifier` (transport/proxy/DNS/TLS/HTTP), `WireCancelReasons` (`user_discard`, `internal_supersede`, `final_timeout`), proxy route selection/diagnostics.

---

## 7. Embedded resources and assets — complete categories

### 7.1 Resource counts by assembly

| Source | Embedded resources | Details |
|---|---:|---|
| `Kivi.App.dll` | 150 | 148 in `Kivi.App.g.resources`: 40 BAML + 108 assets/fonts; 2 direct: `Kivi.App.WhatsNew.json`, `Kivi.App.Assets.Mermaid.mermaid.min.js` |
| `Kivi.Core.dll` | 1 | `Kivi.Core.Shortcuts.ShortcutPhraseLists.txt` (256 lines) |
| `Kivi.Platform.dll` | 8 | 7 WAV earcons + `TrayPopover.xaml` (normal XAML, not BAML) |
| `kivi-win-x64.exe` | 14 | 13 WPF resources/assets + nested `Kivi.setup.exe` |
| Raw `.resources` containers | 3 | `Kivi.App.g.resources`, `Kivi.Platform.g.resources`, `Kivi-Setup.g.resources` |
| Framework satellites | 221 | 13 languages; 111,735 framework string entries represented as raw containers, not enumerated individually |

Extracted tree paths (all verified):

- `resources/extracted/Kivi.App/` — 150 files: `app.xaml`, `mainwindow.xaml`, `kivi.ico`, `Kivi.App.WhatsNew.json`, `Kivi.App.Assets.Mermaid.mermaid.min.js`, plus `assets/` (87), `fonts/` (25), `themes/` (10), `controls/` (2), `views/` (21).
- `resources/extracted/Kivi.Core/` — 1 file.
- `resources/extracted/Kivi.Platform/` — 8 files: 7 `Kivi.Platform.Cues.Earcons.*.wav` + `tray/traypopover.xaml`.
- `resources/extracted/Installer/` — 14 files: `Kivi.setup.exe`, `app.xaml`, `mainwindow.xaml`, `assets/icon.png`, `assets/kivi-laptop.png`, 8 fonts under `assets/fonts/` (`kalice-regular.otf`, `matter-medium.otf`, `matter-regular.otf`, `matter-semibold.otf`, `petrona-semibold.ttf`, `spacegrotesk-{bold,medium,regular,semibold}.ttf`).
- `resources/extracted/FrameworkSatellites/<lang>/` — 221 files across `cs`, `de`, `es`, `fr`, `it`, `ja`, `ko`, and other locales (framework `*.resources.dll` satellite containers).
- `resources/extracted/_raw-containers/` — 3 raw containers.

### 7.2 App embedded categories

| Category | Count | Path / notes |
|---|---:|---|
| BAML / views and themes | 40 | Decompiled to 40 XAML: 2 app/window, 2 shell controls, 1 auth, 1 onboarding host, 6 Personas, 11 pages, `Sidebar.xaml`, `TrayLedgerView.xaml`, 5 onboarding asset XAML, 10 theme dictionaries |
| Themes | 10 | `themes/base`, `controls`, `dark`, `light`, `kit`, `kitdark`, `kitlight`, `kithighcontrast`, `onboarding`, `shellpresentation` |
| Fonts | 25 | 13 TTF + 12 OTF, listed below |
| Images | 80 | 60 PNG + 20 JPG under `assets/` |
| JSON data | 3 | `assets/onboarding/languages.json` (13 languages), `assets/onboarding/onboarding-motion.json`, `Kivi.App.WhatsNew.json` |
| Icons | 2 | `kivi.ico` (application icon, byte-identical to `setup.ico`), `app.ico` top-level |
| JS | 1 | `Kivi.App.Assets.Mermaid.mermaid.min.js` (3.57 MB; used by `--kivi-mermaid-helper`) |
| Manifest/csproj | 3 | `app.manifest`, `Kivi.App.csproj`, generated helpers |

### 7.3 Bundled fonts (25 files; all present under `app/src/fonts/`)

- Kalice: `kalice-regular.otf` (commercial, proprietary; no license shipped)
- Matter: `matter-light.otf`, `matter-regular.otf`, `matter-medium.otf`, `matter-semibold.otf`, `matter-bold.otf` (commercial Displaay; no license shipped)
- Matter SemiMono: `mattermono-regular.otf`
- Kivi custom: `kividisplay-500.ttf`, `kivieditorial-500.ttf`, `kivieditorial-500italic.ttf`, `kivireading-500.ttf`, `kivireading-500italic.ttf`, `kivireading-600.ttf`, `kivireading-700.ttf`, `kivireading-700italic.ttf`
- Petrona: `petrona-semibold.ttf` (SIL OFL 1.1 text shipped in payload)
- Season Mix: `seasonmix-light.otf`, `seasonmix-regular.otf`, `seasonmix-medium.otf`, `seasonmix-semibold.otf`, `seasonmix-bold.otf` (commercial/license unclear)
- Space Grotesk: `spacegrotesk-regular.ttf`, `spacegrotesk-medium.ttf`, `spacegrotesk-semibold.ttf`, `spacegrotesk-bold.ttf` (SIL OFL 1.1)
- WPF families loaded: `Kivi Reading`, `Matter`, `Matter SemiMono`, `Kivi Display`, `Kivi Editorial`, `Kalice`, `Petrona`, `Season Mix`, `Space Grotesk`; GDI loader `Kivi.App.Drawing/BundledGdiFonts.cs`.
- License flags: `OFL-plusjakartasans.txt` is orphan (no corresponding font); proprietary fonts have no license text. See `resources/INDEX.md` §8.

### 7.4 Sounds (7 earcons, `Kivi.Platform.dll`)

`Kivi.Platform.Cues.Earcons.start.wav`, `stop.wav`, `soften.wav`, `notify.wav`, `error.wav`, `complete.wav`, `blocked.wav`; all extracted under `resources/extracted/Kivi.Platform/` and `core/platform-src/`. Cue mapping and waveform specs in `core/INDEX.md` §5 (Start/Stop/Complete/Soften/Error/Blocked/Notify, debounce 250 ms, haptic equivalents).

### 7.5 Images (80 assets; grouped)

- Brand/auth/dictionary: `assets/brand/kivi-app-icon.png` (1024x1024), `assets/auth/folio-art-1.jpg`, `assets/dictionary/kivi-bird.png`
- Design-kit effect glyphs (6): `kit/fx-heart.png`, `fx-note.png`, `fx-petal.png`, `fx-question.png`, `fx-sparkle.png`, `fx-zz.png`
- Kiwi mascot stickers (12): `kit/sticker-kiwi-{chai,confused,headphones,heart,laptop,phone,reading,singer,sleepy,welcome,wink,writing}.png`
- Kit analytics art (8): `kit/statsart-{night,paper}-{all-time,time-saved,top-app,words-today}.jpg`
- Kit worlds (6 worlds × front/plates/marks): `kit/world-{desert,kite,lotus,meadow,night,sea}-{front-day,front-night,plate-day,plate-night,mark-a,mark-b,mark-edit,mark-c}.png/.jpg` (exact per-world variants in `resources/INDEX.md` §1 and `app/src/assets/kit/`)
- Onboarding: `assets/onboarding/wallpaper.png`, `google.png`, `arjun.png`, `maya.png`, `group.png`, `appicons/{notepad,outlook,slack,vscode,whatsapp}.png`, plus 5 asset XAML (`characters`, `illustrations`, `microphone`, `nest`, `windowsappicons`) and 2 JSON (`languages.json`, `onboarding-motion.json`)

### 7.6 Payload non-embedded assets and metadata

Payload breakdown (`resources/INDEX.md`): 543 files, 243,808,787 bytes. Categories: `dotnet-runtime` 248, `satellite-localization` 221, `thirdparty-lib` 53, `app-assets-config` 7, `kivi-app` 7, `package-metadata` 4, `velopack-updater` 2, `native-loader` 1. Notable payload files: `Kivi.nuspec`, `[Content_Types].xml`, `_rels/.rels`, `setup.ico`, runtime `lib/app/*`, updater `Squirrel.exe` / `Velopack.dll`, native `WebView2Loader.dll`, OFL license texts under `lib/app/fonts/`.

---

## 8. Key App behavior and navigation summary

- Entry `Program.Main`: `ComUiaHelper` argument handling → `--kivi-clipboard-reader` resident worker → `--kivi-mermaid-helper <path>` → OAuth callback relay → Velopack lifecycle (`AppUserModelId = SarvamAI.Kivi`), `kivi://` protocol registration/removal, launch-at-login removal (§2.1).
- Startup: `App.xaml` merges `themes/base`, `dark`, `controls`, `kit`; `ShutdownMode=OnExplicitShutdown` (close hides to tray). Startup window + splash thresholds, sign-in loop, onboarding gate, quiet launch, explicit exit cleanup (§2.2).
- Main window layout: `SidebarView` 232 px + `DetailRoot` (`ShellBackground`, titlebar controls, `AdvisoryBanners`, `PageHost`, `ShellToasts`); page mounting by section; custom chrome 38 px (§2.3).
- Theme manager: `System|Light|Dark` default Dark via `HKCU\Software\Kivi\kiviAppearance`, follows Windows light/dark, high-contrast switches to `themes/kithighcontrast.xaml`, merged dictionaries and Kit tokens (§7.9).
- Hidden pages and dev gates: `Analytics`, `SharedTerms`, `Leaderboard` filtered from launch groups; `StubPage` dead path; environment variables `KIVI_ORB_BOX_LEGACY`, `KIVI_ORB_BOX_SHIFTS_WHOLE_FLOW`, `KIVI_TELEMETRY`, `KIVI_PRODUCT_ANALYTICS`, `KIVI_TELEMETRY_STAGING`, `KIVI_POSTHOG_TOKEN`, `KIVI_POSTHOG_HOST`, `KIVI_DIAGNOSTICS`, `KIVI_CAMPAIGN_SERIAL` (§9).
- Feature flag `styles_v3_page` switches Styles V3 vs Personas; flags cached under `<KiviDataRoot>/flags/flags.json` with 15 min refresh; Box snapshot readiness backoff 30 s→10 m.
- Core kill switches (`core/INDEX.md` §11): `windows_paste`, `windows_talk_key`, `windows_box_snapshot_v2` (+ `clipboard_check`), `windows_clipboard_bounds`, `windows_empty_box_spacing`, `windows_paste_readonly_post`, `windows_silent_mic_guard`, `windows_proxy_ui_*`; styles routing `styles_v3_page`.

---

## 9. REA evidence and BAML pointer paths

### 9.1 Top-level REA evidence bundles

All paths verified under `/tmp/kivi-full/rea/`:

**Assembly identity (PE metadata, types, references, signatures):**

- `/tmp/kivi-full/rea/Kivi.App-identity.json` (full evidence; summary `Kivi.App-identity-summary.json`; evidence ID `ev_920a202472bc5ba6496300de7899549645f2aa070b6c8211569ce4f4c0b3799e`)
- `/tmp/kivi-full/rea/Kivi.Core-identity.json` + `Kivi.Core-identity-summary.json` (`ev_d5968ddf36a9cb08d...`)
- `/tmp/kivi-full/rea/Kivi.Platform-identity.json` + `Kivi.Platform-identity-summary.json` (`ev_60a8e4da5df3de043...`)

**Managed feature inventory (methods, call sites, features):**

- `/tmp/kivi-full/rea/Kivi.App-features.json` + `Kivi.App-features-summary.json` (`ev_f63023ada6c0e9f78ccd3cbc7a8d554aba2710169a28724251e4ea6e0b56fc0c`; parent evidence `ev_30fe0aa2a6bae4507ab193b1f0d85b29b651a6f6509b7a68de6d5ceb91d413fa`; 100/100 examined; limitations include 40 metadata issues)
- `/tmp/kivi-full/rea/Kivi.Core-features.json` + `Kivi.Core-features-summary.json` (`ev_dd4087be82491bebff25cbb3e64baa1ffb4ec58f8918c0a85ac44fe25713badc`)
- `/tmp/kivi-full/rea/Kivi.Platform-features.json` + `Kivi.Platform-features-summary.json` (`ev_78ee1754a04b8830d63d51e60f929d6bad71e157cf3e5f3940f56935ab0c8b65`)

**Resource containers:**

- `/tmp/kivi-full/rea/Kivi.App.g.resources.json` + `Kivi.App.g.resources-summary.json` (`ev_e0b7301c6b3727303b72ce48a809f15367face64c2efdf654aace0f67099905f`; subject raw container digest `d9fb1944...`; 446/446 examined; parent `ev_af886fea26136f251e431170914e21175af7c2daec0a56cd3cece93178656559`)
- `/tmp/kivi-full/rea/Kivi.Platform.g.resources.json` + `Kivi.Platform.g.resources-summary.json` (`ev_a13d9c5154b72792b...`; subject digest `319c8b78...`)
- `/tmp/kivi-full/rea/g-extract-summary.json` + `g-extract.err` (extraction view; subject `Kivi.App.g.resources`; 1/1 examined; evidence ID `ev_db433f3b492126a8e...`; parent `ev_6e9d227312d2491d9fa8bd5fcdd622a1de2a9041b0174b4d8e5b08b2df048d04`)
- `/tmp/kivi-full/rea/platform-extract-summary.json` + `platform-extract.err` (provider `rea-artifact-graph`; `extract_artifact`; output `/tmp/kivi-full/rea/platform-extracted`; subject digest `319c8b78...`; evidence `ev_999b5839a30f6a945d5ae7f6799077645d7175df1116d15c8969ecc2fb19e1c5`)

**Boundaries/errors:** `Kivi.App-boundaries-summary.json`, `Kivi.Core-boundaries-summary.json`, `Kivi.Platform-boundaries-summary.json` (each has `{"code","message","retryable"}` and paired `.err`; no boundary error payloads), plus `*.err` files for features/identity/resources/BAML.

### 9.2 BAML evidence (`rea/baml/`, 40 analyses + 40 summaries = 80 files)

Each `*.baml.json` is a full REA BAML analysis view; matching `*.baml.summary.json` is its compact projection. Exact filenames:

```text
app.baml.json
assets_onboarding_characters.baml.json
assets_onboarding_illustrations.baml.json
assets_onboarding_microphone.baml.json
assets_onboarding_nest.baml.json
assets_onboarding_windowsappicons.baml.json
controls_shell_highlightsweep.baml.json
controls_shell_pageheader.baml.json
mainwindow.baml.json
themes_base.baml.json
themes_controls.baml.json
themes_dark.baml.json
themes_kit.baml.json
themes_kitdark.baml.json
themes_kithighcontrast.baml.json
themes_kitlight.baml.json
themes_light.baml.json
themes_onboarding.baml.json
themes_shellpresentation.baml.json
views_auth_signinscreen.baml.json
views_onboarding_onboardingview.baml.json
views_pages_analyticspage.baml.json
views_pages_clipboardpage.baml.json
views_pages_historypage.baml.json
views_pages_leaderboardpage.baml.json
views_pages_memorypage.baml.json
views_pages_personas_personasapppicker.baml.json
views_pages_personas_personasdetailpane.baml.json
views_pages_personas_personasoverview.baml.json
views_pages_personas_personaspreviewchoice.baml.json
views_pages_personas_personasvoiceapps.baml.json
views_pages_personas_personasvoicenotes.baml.json
views_pages_personaspage.baml.json
views_pages_recordpage.baml.json
views_pages_settingspage.baml.json
views_pages_sharedtermspage.baml.json
views_pages_shortcutspage.baml.json
views_pages_stubpage.baml.json
views_shell_sidebar.baml.json
views_tray_trayledgerview.baml.json
```

Platform BAML evidence:

- `/tmp/kivi-full/rea/platform-baml.json` (or `platform-baml-summary.json`) — provider `rea-baml`, operation `inspect_baml`, subject `/tmp/kivi-full/rea/platform-extracted/tray/traypopover.baml`, 39 records / 1 element, evidence `ev_d14132ff1561b0d4d29ef4f42af42c1191e667a46e0ece5469cc51c18f707286`
- `/tmp/kivi-full/rea/platform-extracted/tray/traypopover.baml` — extracted raw BAML
- `/tmp/kivi-full/rea/sample-baml.json` / `sample-baml-summary.json` — BAML sample evidence for `trayledgerview.baml` (95/95 examined; evidence `ev_561850311acd4cf89f80dbc371eabbdefe6a0bd451c14efd5465ffdc723591b0`; parent `ev_20cf888783af0fd35c2a3a807147992b21f9473dcbecee3455663ff34323d8d1`)

### 9.3 Extracted evidence trees

- `/tmp/kivi-full/rea/g-extracted/` — 148 files mirroring `Kivi.App.g.resources` (`app.baml`, `assets/` 87, `controls/` 2, `fonts/` 25, `kivi.ico`, `mainwindow.baml`, `themes/` 10, `views/` 21); 40 `.baml` + 108 assets/fonts.
- `/tmp/kivi-full/rea/platform-extracted/` — 1 file: `tray/traypopover.baml`.
- `/tmp/kivi-full/rea/baml/` — 40 BAML JSON analyses + 40 summaries; total REA tree 266 files.

REA evidence IDs are also embedded in every JSON (`evidence_id`, `evidence_format: 2`); use those IDs when cross-referencing parent/child projections. The `.err` files are 0 bytes for successful runs.

---

## 10. Storage, local models, and platform notes (navigational highlights)

- Data root `%APPDATA%/Kivi`; installation ID `%LOCALAPPDATA%/Sarvam/Kivi/installation-id` (legacy `%LOCALAPPDATA%/Kivi/installation-id`); DPAPI machine seal; secrets under `%APPDATA%/Kivi/secrets/<UPPERHEX(SHA256(key))>.dpapi` with DPAPI CurrentUser + entropy `Kivi.Secrets.v1`.
- Retained audio `%APPDATA%/Kivi/TakeAudio/`: up to 1 GiB / 100 takes, `.kaud` (`KWAUDIO1` header, big-endian record lengths, per-take DPAPI), `index.json` / `index.pending.json`, corrupt index preservation.
- Flow store `%APPDATA%/Kivi/flowstore.json`; style catalog `%APPDATA%/Kivi/style-catalog.json`; orb learned marker `%APPDATA%/Kivi/orb-learned-voice-edit`; debug `%APPDATA%/Kivi/paste-debug.log`; feature flag cache path injected; analytics spools `.kspool`/`.outbox`.
- Clipboard/paste contracts and Win32 SendInput behavior: `/tmp/kivi-full/core/core-src/Kivi.Core.Contracts/*`, `/tmp/kivi-full/core/platform-src/Kivi.Platform.Paste`, `/tmp/kivi-full/core/platform-src/Kivi.Platform.Automation/{BoxAppPolicy.cs,BoxFieldPolicy.cs}`; safety denies own process, password managers, credential prompts, remote sessions, terminal execution; paste methods Ctrl+V / Ctrl+Shift+V / Shift+Insert / console.
- Platform hotkeys: default talk chord Left Ctrl + Left Win (`A2-5B`), Hey Kivi chord Left Win + `Collect 500 ms` window (`HotkeyChord`/`LowLevelKeyboardHookService`), PasteLast `RegisterHotKey` id 19280; chord storage uppercase hex VK joined with `-`; double-tap cancel 500 ms.
- Platform modules: automation/UIA helper, context capture/selection, frontmost app resolver, tray (`TrayPopover.xaml`), layered click-through orb host, single-instance/uninstall/launch-at-login, device claim/identity, proxy/WinHTTP, secrets/DPAPI, audio/microphone (`core/INDEX.md` §13).
- Telemetry: `POST v1/telemetry/client_events` spooled batches, `POST v1/telemetry/dictation_completed`, feedback/reports, `RestAnalytics` route/phase classification.

---

## 11. Known limitations and omissions

1. **Framework satellites** — 221 `*.resources.dll` in 13 languages; 111,735 framework localization string entries are represented only as raw `.resources` containers; individual framework strings were not decompiled.
2. **Native PE resources** — icon/version/native resources inside `Kivi.App.exe`, `Kivi.App_ExecutionStub.exe`, `Squirrel.exe`, `Kivi.setup.exe`, and native DLLs were inspected only via `file`/`binwalk`/`strings`; no `.NET` embedded resources found there. Raw PE resource sections are not mirrored.
3. **Installer runtime behavior** — `kivi-win-x64.exe` was never executed; Velopack install/update/uninstall, protocol registration, elevation redirect, and launch-at-login behavior are inferred statically. `kivi-win-x64.exe` embedded WPF resources were extracted statically; the nested `Kivi.setup.exe` was not run.
4. **Windows-only APIs** — WPF/XAML, WinForms, DPAPI/Pkcs, PerformanceCounter, DirectoryServices, UIA/COM, Win32 SendInput/RegisterHotKey, layered windows, WinHTTP, `SystemEvents`, DPAPI machine seal, and Installer native loader cannot be executed in this environment; findings are static.
5. **No BAML round-trip** — BAML was decompiled to XAML by `ilspycmd --resource`; original `.baml` bytes are preserved in raw containers and `rea/g-extracted` for fidelity, but no BAML compiler round-trip was performed.
6. **No build/test execution** — no Windows binary execution, no full build, no unit/integration test suite, and no repository modifications; no runtime UI/i18n/telemetry/network verification.
7. **REA caveats** — `Kivi.App-features` reports 40 metadata issues leaving some names/signatures/members/literals uncertain; enum arguments computed from fields/locals/branches are not attributed; serialized WPF values are named by serializer and not decoded; REA CLI shell invocations are not stored in the artifact JSON (only provider/operation/parameters/evidence IDs).
8. **Out-of-scope sibling assemblies and runtime** — `CommunityToolkit.Mvvm`, Microsoft.Extensions, EF Core, SQLite, Velopack, NAudio, WebView2, and .NET 10 runtime/WPF satellites were not decompiled; their behavior is not covered beyond references from Kivi assemblies. `Kivi.App.exe` bootstrapper launch is not part of the target decompile.
9. **Localization/copy** — no `.resx`/strongly-typed resources in `Kivi.App.dll`; copy is in C#/XAML and searchable via COPY TSVs. 36-entry Settings search catalog and all hard-coded copy are indexed in `app/INDEX.md`.
10. **Ownership of unknown/absent behavior** — feature flag definitions beyond App consumption and full backend prompts/error strings live in server/Core; `IncognitoSession` internals and exact server errors are partially visible only through Core models. Some `Kivi.Core`/`Platform` modules are documented at class level rather than every private helper.

### Verification note

Every path cited above was checked to exist under `/tmp/kivi-full` or `/tmp/kivi-re`. Counts were recomputed from the filesystem (`find`, manifest TSV, artifact line counts): app 907 files / 754 `.cs` / 40 `.xaml`; core 813 + platform 241; resources/extracted 397; REA 266 (37 top-level + 80 BAML evidence + 148 g-extracted + 1 platform-extracted); app index 566 lines; core index 510 lines; resources index 1,154 lines; COPY inventory 12,072 rows; COPY constants 412 rows. No decompilation, extraction, or BAML processing failures were recorded.

---

*End of master layout.*
