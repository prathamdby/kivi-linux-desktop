# Windows Kivi vs Linux Kivi — Shadow Feature Matrix

Scope: every Windows Kivi UI surface and user-facing capability in the decompilation under `/tmp/kivi-full`, shadowed against the current Linux app in `/home/prathamd/Projects/kivi`. Windows binaries were not run; no repo files were modified. UI styling/layout differences are not scored unless they change capability, behavior, correctness, or convenience.

## Evidence and status key

- `A` = `/tmp/kivi-full/app/INDEX.md` (decompiled `Kivi.App.dll` UI/behavior index)
- `C` = `/tmp/kivi-full/core/INDEX.md` (decompiled `Kivi.Core.dll` + `Kivi.Platform.dll` index)
- `W` = `/tmp/kivi-full/app/src/<path>` or `/tmp/kivi-full/core/{core-src,platform-src}/<path>`
- `L` = `/home/prathamd/Projects/kivi/<path>` (current Linux repository)
- `RI` = `/tmp/kivi-full/resources/INDEX.md`

Status: **Implemented** = parity for the user-visible behavior; **Partial** = surface/flow exists but misses material behavior or edge handling; **Different-by-design** = platform-appropriate divergence with no required feature loss (or a hidden/non-shipped Windows surface); **Missing** = no Linux implementation; **Blocked** = could not be verified from available evidence (none used below).

Severity: **P0** = data loss, privacy/security breach, or blocks a core task for a normal user; **P1** = major shipped flow materially absent/degraded with a workaround; **P2** = substantial convenience/edge workflow missing; **P3** = polish, documentation, or minor parity.

## Coverage summary

- Rows: **149** across shell/hotkeys (A), Record (B), History (C), Clipboard (D), Styles/Personas (E), Memory/Dictionary (F), Spoken Shortcuts (G), hidden Analytics/Shared Terms/Leaderboard (H), Settings (I), auth/onboarding (J), privacy/retention (K), failed-take retry (L), updates/help/reports/logs (M), platform integrations (N).
- Status: **Implemented 40; Partial 46; Missing 49; Different-by-design 14.**
- Severity: **P0 4; P1 11; P2 55; P3 79.**
- Headline: Linux has a solid core for dictation, history, clipboard, dictionary/memory, spoken shortcuts, styles (v2), and privacy controls. The largest gaps are failed-take retention/retry (data loss), sign-up/password recovery, full Hey Kivi, interactive orb/transcript box, clipboard preservation during paste, local purge on deletion, plan/usage, in-app hotkey configuration, tray, and onboarding/help/report flows.

---

## 1. Shell, navigation, tray, hotkeys

| ID | Surface / capability | Windows evidence | Linux evidence | Status | Concrete user-visible disparity | Severity |
|---|---|---|---|---|---|---|
| A1 | Launch, startup window, startup-failure handling | `A:28-88`, `A:155-171`, `A:333-354`; `W:Kivi.App.Views/StartupWindow.cs`, `W:Kivi.App.Views.Auth/SplashWindow.cs` | `L:src/main.cpp:237-296`; `L:src/Main.qml:582-587`; `L:src/control.cpp:25-49` | Partial | Linux shows "Starting the Kivi service…" and stays blank if the daemon never connects; no startup-failure/quit/send-report dialog, no splash for slow session restore. | P2 |
| A2 | Main window shell and service connection | `A:69-88`, `A:155-171`; `W:Kivi.App/MainWindow.xaml.cs` | `L:src/main.cpp:237-296`; `L:src/Main.qml:6-30`; `L:src/backend.cpp:47-141` | Implemented | Core shell and live daemon state work; styling/geometry differ intentionally. | P3 |
| A3 | Sidebar/rail page set and navigation | `A:94-118` (5 launch rows: Home, History, Dictionary, Shortcuts, Styles; Settings via menu/tray; Clipboard programmatic only) | `L:src/Main.qml:478-515` (8 rows, including Settings and Clipboard), `L:src/Main.qml:403-410` (1-8 keys) | Different-by-design | Linux exposes Settings and Clipboard directly; this is more discoverable, not a loss. | P3 |
| A4 | Rail collapse, persisted collapse, auto-fold | `A:100-118` (`kiviRailCollapsed`, fold under 980 px) | `L:src/Main.qml:446-457` (fixed 232 px rail) | Missing | No way to collapse the rail on narrow windows; loses horizontal space. | P3 |
| A5 | Account card/menu, incognito in menu, profile access | `A:327-332`; `W:Kivi.App.Views.Shell/AccountMenu.cs` | `L:src/Main.qml:519-565` (name/email, incognito chip), `L:src/Main.qml:2145-2195` (Account section) | Partial | Linux shows account identity and sign-out but has no account menu, usage summary, or profile editor; incognito is in Settings plus a sidebar chip. | P2 |
| A6 | Help menu, "How to use Kivi", shortcut sheet | `A:333-354`; `W:Kivi.App.Views.Shell/HelpMenu.cs`, `HowToDialog.cs`, `ShortcutsSheet.cs` | `L:src/Main.qml:4586-4630` (only `?` shortcut overlay) | Partial | Linux has a flat 8-row shortcut list; no help menu, no guided "How to use", no mic/offline fix links, no Settings/Report rows. | P2 |
| A7 | System tray icon and popover (recent takes, retry, clipboard toggle, settings, quit) | `A:355-359`; `C:489-500` (`Kivi.Platform.Tray`); `W:Kivi.Platform.Tray/TrayPopover.xaml` | Missing (`src/` has no tray/StatusNotifier/QSystemTrayIcon; `share/` has only app launcher) | Missing | No tray presence on Linux: no recent-take popover, no retry-all, no clipboard toggle, no quick settings/quit from the panel. | P2 |
| A8 | Global talk hotkeys (toggle and hold-to-talk) | `C:353-371` (low-level hook; default Left Ctrl+Win; hold/tap; double-tap cancel) | `L:README.md:81-87` (Hyprland: Alt+Space toggle, hold Right Alt); `L:src/main.cpp:122-146` (`--dictation`) | Different-by-design | Hyprland/Omarchy owns global chords; functionality exists if the user's Hyprland config binds them. | P3 |
| A9 | In-app hotkey settings, chord capture, validation, reserved-key/clash warnings | `A:122-152`, `A:285-310` (Settings Shortcuts pane); `C:353-371` | Missing (no Settings Shortcuts pane; no chord capture; chords only in external config) | Missing | Users cannot change Kivi/Hey Kivi/cancel/paste-last chords in the app, and get no validation or clash warnings; must hand-edit Hyprland config. | P1 |
| A10 | Edit (Hey Kivi) key binding | `A:285-310`, `C:353-371`; default Hey Kivi Left Win+Left Alt | `L:README.md:83-87` (Super+Alt+E), `L:src/main.cpp:151-178` (`--edit`), `L:share/omarchy-dictation-kivi:5-9` (only start/stop/toggle) | Partial | Edit command exists, but the Omarchy adapter/installer does not install Super+Alt+E; it only selects the dictation provider. Linux help advertises the key even when unbound. | P2 |
| A11 | global cancel (Esc) and double-tap cancel | `A:285-310`, `C:353-371` (EscapeCancelSetting, 500 ms double-tap) | `L:src/Main.qml:421-429` (window-local Esc only) | Partial | Esc cancels only while the Kivi window has focus; there is no global Esc or double-tap cancel while talking in another app. | P2 |
| A12 | In-app keyboard navigation, row menus, help buttons | `A:122-152` | `L:src/Main.qml:396-429` (global 1-8, Space, ?, Q, Esc only); list rows are mouse/button driven | Partial | No Up/Down row selection, Enter/Space row actions, Ctrl+F search focus, Delete/Ctrl+Backspace delete, or row context menus; keyboard-only workflow is substantially weaker. | P2 |
| A13 | Theme, appearance, high contrast, reduced motion | `A:453-457`; `W:Kivi.App.Themes/ThemeManager.cs` | `L:src/theme.cpp:203-273`; `L:src/Main.qml:1333-1370`; `L:src/Main.qml:1385-1408` | Partial | Light/Dark/System and Omarchy palette following work; Linux has no high-contrast palette and no reduce-animation switch. | P3 |
| A14 | Localization of the shell | `RI` §7 (221 satellite resources); `A:1-27` | `L:src/translator.cpp:14-70`; `L:src/i18n/en.json`, `L:src/i18n/da.json` | Partial | Linux follows Omarchy's language file but ships only English and Danish catalogs; other languages fall back to English. | P3 |
| A15 | Single instance, URL protocol, launch at login | `C:444-465` (protocol registration, `kivi://callback`), `C:489-500` (`SingleInstanceGate`, `LaunchAtLogin`) | `L:src/daemon.cpp:119-136` (daemon socket singleton); no URL protocol or autostart files | Partial | Daemon is single-instance, but Linux has no `kivi://` handler and no "Open at restart"/autostart installation; multiple GUI windows can open. | P2 |
| A16 | Quit Kivi | `A:122-152` (Ctrl+Q tray), `A:333-354`, `A:355-359` | `L:src/Main.qml:397` (`Q` quits GUI; daemon and pill remain) | Different-by-design | `Q` closes the window, not the background daemon/pill; there is no single "Quit Kivi" action because the tray is absent. | P2 |

---

## 2. Record / Home

| ID | Surface / capability | Windows evidence | Linux evidence | Status | Concrete user-visible disparity | Severity |
|---|---|---|---|---|---|---|
| B1 | Record page: start/stop/cancel dictation, phase, errors | `A:193-210`; `W:Kivi.App.Views.Pages/RecordPage.xaml(.cs)` | `L:src/Main.qml:850-1014`; `L:src/backend.cpp:323-337` | Implemented | Core start/stop/cancel and error display work; Linux layout differs. | P3 |
| B2 | Live partial transcript and mic level/wave | `A:193-210`, `C:472-478`; `W:Kivi.App.Drawing/OrbRenderer.cs` | `L:src/Main.qml:934-1060`; `L:src/RecordWave.qml`; `L:src/Pill.qml` | Implemented | Linux has live transcript, error text, and a wave visualizer in the Record page and pill. | P3 |
| B3 | Last dictation display and Copy | `A:193-210` | `L:src/Main.qml:954-1004`; `L:src/backend.cpp:498-517` | Implemented | Last text is shown and copyable. | P3 |
| B4 | Recent takes list on Home, "All takes", Retry all | `A:193-210` (`RecordPage` recent rows, Retry all, All takes) | Missing (`L:src/Main.qml:575-1018` has only last dictation; recent list lives only in History) | Missing | No recent-take preview/retry-all on Home and no one-click path from Home to a failed take; user must open History. | P2 |
| B5 | Failed-take retry and retained audio recovery | `A:193-210`, `A:407-416`; `C:444-452` (1 GiB/100 takes, unresolved never evicted); `W:Kivi.App.Views.Pages/RecordPage.xaml.cs:833,1213-1238` (Retry/Retry all) | Missing: `L:src/retainedaudio.cpp` / `retainedaudio.h` exist but are not referenced by daemon or QML; `L:src/daemon.cpp:2204-2234` only records a failed history row | Missing | A failed take's audio is discarded on Linux; no Retry/Clear, no Retry all, no recovery after network error. This is irreversible loss of the recording. | P0 |
| B6 | Offline state, retry hint, usage-limit callout | `A:193-210` (`Offline`, `LimitCallout`, `LimitText`), `A:407-416` | Missing: `L:src/Main.qml:910-932` only shows backend.error; `L:src/daemon.cpp:2204-2234` records error | Missing | No offline banner or queued-take guidance, and no proactive quota/limit warning; users only learn after a take fails. | P1 |
| B7 | Stats card (words today, time saved, top app, all-time) and image share | `A:193-210` (`RecordStats`, `RecordShare`) | Missing | Missing | No daily/all-time stats or share image on Linux. | P3 |
| B8 | "Your space" cards (Voice edit, Dictionary, Styles) | `A:193-210` (`RecordSpaceBuilder`) | Missing | Missing | Home does not surface or deep-link to Dictionary, Styles, or Voice edit; discovery depends on the sidebar. | P2 |
| B9 | Voice edit of selected text (external selection) | `A:193-210`, `A:333-354`, `A:393-404`; `C:94-113` (`text_edit`, selection) | `L:src/daemon.cpp:1899-2005` (capture selected text, sensitive-field block, config.formattingEnabled false), `L:src/daemon.cpp:2112-2202` (`v1/edit`), `L:src/Main.qml:4616` | Implemented | Selection editing, sensitive-field refusal, paste target check, and history record exist; uses clipboard fallback when AT-SPI selection is unavailable. | P2 |
| B10 | Hey Kivi ask/generate, no-selection requests, follow-up conversation, clarification, box edit | `A:370-404` (onboarding practice and conversation), `A:393-404` (transcript box, conversation, clarification); `C:94-113` (Hey Kivi envelope, logical session ledger) | Missing: `L:src/daemon.cpp:1907-1916` requires a non-empty selection; `L:src/daemon.cpp:2112-2202` sends only one `text_edit` request; no conversation UI in `Main.qml` | Missing | Linux "Hey Kivi" is edit-selection only. It cannot generate content from an empty cursor, continue a multi-turn conversation, answer clarifications, or edit a floating transcript box. | P1 |
| B11 | Incognito/status indication while recording | `A:327-332`, `A:407-416` | `L:src/Main.qml:519-542`, `L:src/Main.qml:1452-1486`; `L:src/daemon.cpp:68-70` | Partial | Incognito chip and switch exist and takes still paste; Linux does not dim the shell, but that is stylistic. Incognito resets on daemon restart, as documented. | P3 |

---

## 3. History

| ID | Surface / capability | Windows evidence | Linux evidence | Status | Concrete user-visible disparity | Severity |
|---|---|---|---|---|---|---|
| C1 | History list, search, refresh, delete, clear | `A:211-225`; `W:Kivi.App.Views.Pages/HistoryPage.xaml(.cs)` | `L:src/Main.qml:1019-1187`; `L:src/history.cpp:60-124`; `L:src/daemon.cpp:1141-1155` | Partial | Linux has substring SQL search only, latest 200 rows, per-item delete and clear-all; works, but search is not token/diacritic-aware and there is no page-level loading/retry state beyond empty/no-match. | P3 |
| C2 | Filters: app, type (dictation/voice edit/Hey Kivi), date/custom range | `A:211-225` (`AppsPill`, `TypesPill`, `DatePill`, `HistoryMenus`) | Missing | Missing | Users cannot narrow history by app, take type, or date range. | P2 |
| C3 | Paging, loading errors, retry, first-run guidance | `A:211-225` (`HistoryPager`, `Couldn't load History`, `Retry`, `Try your first take`) | `L:src/backend.cpp:478-483` (limit 200), `L:src/Main.qml:1081-1100` | Partial | No load-more/incremental paging and no retry button after a load failure; empty state is generic and does not point to first take. | P2 |
| C4 | Row actions: Copy, Copy original, download, delete, undo delete, Retried badge | `A:211-225` (`HistoryRowViewModel`, undo toast, retried badge) | `L:src/Main.qml:1140-1182` (Copy, Delete only); `L:src/daemon.cpp:1146-1155` | Partial | No copy-original, download/export, delete undo, retried badge, or original/final switch. | P2 |
| C5 | Retry failed take from History | `A:211-225` (`Retry`, `RowRetry`, failure pane), `A:407-416` | Missing (`L:src/Main.qml:1140-1182` disables Copy on failed rows; no Retry button) | Missing | Failed rows in Linux are dead ends: cannot retry the saved text or retained audio. | P0 |
| C6 | Take detail sheet: original/final switch, conversation tab, notes, next/previous | `A:211-225`, `A:393-404` | Missing | Missing | No detail view to compare what was heard vs. what was written, no conversation reply view, no keyboard next/previous. | P2 |
| C7 | Report a mistake from a take | `A:211-225`, `A:333-354`; `W:Kivi.App.Views.Shell/ReportDialog*.cs` | Missing | Missing | Users cannot flag a mis-transcription with corrected text to the Kivi team. | P2 |
| C8 | History keyboard model, row context menu, help | `A:122-152`, `A:211-225` | Missing (only global shortcuts; no row navigation or context menu) | Partial | Keyboard-only users cannot open, copy, delete, or move through history rows. | P2 |
| C9 | Cross-device/server history sync and server deletion awareness | `C:199-214` (`v1/history/sync`, contract/epoch/tombstones/revisions), `A:211-225` | `L:src/history.cpp:1-124` (local SQLite only), `L:README.md:112-117` ("local history") | Partial | Linux history stays on one PC; no history-sync/revision/epoch handling. Local-only is documented, so this is a product-scope gap rather than a defect. | P2 |
| C10 | Empty/search-empty states | `A:211-225` | `L:src/Main.qml:1081-1100` | Partial | Linux has "No dictations yet"/"No matching dictations" but no one-click clear-filters/reset and no help link. | P3 |

---

## 4. Clipboard

| ID | Surface / capability | Windows evidence | Linux evidence | Status | Concrete user-visible disparity | Severity |
|---|---|---|---|---|---|---|
| D1 | Persistent clipboard history, capacity 100, sources kivi/general/clubbed, max lengths | `A:226-232`; `W:Kivi.App.Services/ClipboardHistoryService.cs:23,219,287,381-417` | `L:src/clipboard.h:14-83`; `L:src/clipboard.cpp:83-210` | Implemented | Core history, 100-item cap, clubbing within 10 minutes, and general/kivi sources match. Kivi text limit differs (see D7). | P3 |
| D2 | System clipboard monitor capture | `A:226-232`; `C:392-411` (WM_CLIPBOARDUPDATE listener) | `L:src/daemon.cpp:303-342` (`wl-paste --watch`), `L:src/main.cpp:83-101` (`--clipboard-capture`) | Implemented | Works when `wl-clipboard` is installed and signed in; only text is captured. Linux exposes capture failure text. | P3 |
| D3 | Search, filters All/Kivi/General, row click copy, age labels, 500-char preview | `A:226-232` | `L:src/Main.qml:4290-4565`; `L:src/clipboard.cpp:168-208` | Implemented | Feature parity; case/diacritic-insensitive search and row status exist. | P3 |
| D4 | Forget one clip, clear all, disabled state, empty/no-match | `A:226-232` | `L:src/Main.qml:4237-4560`; `L:src/clipboard.cpp:140-166` | Implemented | Confirmation dialogs, disabled state, and clear-search exist. | P3 |
| D5 | Tray quick toggle for system clipboard | `A:355-359` (TrayLedgerView ClipboardToggle) | Missing (no tray; switch only in Settings) | Missing | Users cannot toggle clipboard capture from a tray; must open Settings. | P3 |
| D6 | Paste-last ring and configurable paste-last hotkey | `A:226-232`, `A:285-310` (`PasteLastController`); `C:392-411` | Missing | Missing | No "paste last content" hotkey; Kivi outputs are not kept in a separate last-text ring when clipboard history is off. | P2 |
| D7 | Source max lengths | `A:226-232`; `W:Kivi.App.Services/ClipboardHistoryService.cs:381-387` (general 20,000; kivi 100,000) | `L:src/clipboard.h:23` (`MaxTextLength = 20000`, applied to both sources in `clipboard.cpp:106-116`) | Partial | Linux truncates Kivi outputs above 20,000 chars (and rejects general capture above 20,000); Windows keeps Kivi outputs up to 100,000. | P3 |
| D8 | Account scoping, incognito pause, sign-out boundary | `A:226-232`, `A:407-416` | `L:src/daemon.cpp:296-304`; `L:src/clipboard.cpp:84-100`; `L:src/Main.qml:519-542` | Implemented | Owner reload, incognito drop, and sign-out owner reset work (sign-out calls `clearShortcuts` → `syncClipboard`). | P3 |
| D9 | Persistence error copy | `A:226-232` | `L:src/clipboard.cpp:15-19`, `L:src/Main.qml:4279-4286` | Implemented | Save/load/delete errors are surfaced on the page. | P3 |
| D10 | Clipboard page reachability | `A:94-118` (programmatic only, no rail row) | `L:src/Main.qml:484` (rail row), `L:src/Main.qml:4196-4581` | Different-by-design | Linux makes Clipboard a normal sidebar destination, which is more convenient. | P3 |

---

## 5. Styles / Personas (v1/v2, scoped rules, app overrides, script/language)

| ID | Surface / capability | Windows evidence | Linux evidence | Status | Concrete user-visible disparity | Severity |
|---|---|---|---|---|---|---|
| E1 | Styles v2/v3 route and snapshot, `styles_v3_page` flag/fallback | `A:233-250`; `C:220-245`; `W:Kivi.App.Services.StylesV3/StylesV3Host.cs:101,160-167` | `L:src/daemon.cpp:624` (`v2/persona-styles` only); `L:src/styles.cpp` | Partial | Linux always uses v2; no v3 routing, no flag latch, and no handling of v3-only `rules_dropped`/`notApplied` feedback. Works while v2 remains served. | P2 |
| E2 | Legacy Personas v1 fallback UI | `A:251-258`; `C:114-138` (v1 personas, format-preferences, cosmetic styles) | Missing (v2 always) | Different-by-design | No v1 fallback on Linux; not required while the v2 endpoint is available. | P3 |
| E3 | Persona cards (Standard/Formal/Custom) and tone description | `A:233-250` (`SXVoice`, `SXTones`) | `L:src/Main.qml:3662-3788`; `L:src/daemon.cpp:668-708` | Implemented | Cards save active card per persona and show rule bullets; Linux labels/descriptions are simpler. | P3 |
| E4 | App-to-persona assignment and per-app tone override | `A:233-250`; `C:220-245` (`apps/assignment`, `PUT /persona-styles/app`) | `L:src/Main.qml:4015-4100`; `L:src/daemon.cpp:709-800` | Implemented | App rows expose persona combo + Tone combo (Inherited/Standard/Formal/Custom) and summary text. | P3 |
| E5 | App reset, undo reset, "use across" style | `A:233-250`; `C:220-245` | `L:src/Main.qml:4100-4190`; `L:src/daemon.cpp:813-951` | Implemented | Reset, undo-reset availability, confirmation, and apply-to-style exist; toast/expiry messages are less detailed. | P3 |
| E6 | Scoped custom rules: everywhere, persona, app; 6 rules; 750 chars; revisions | `A:233-250`; `C:220-245` (rule model and save result) | `L:src/Main.qml:3789-3915`; `L:src/daemon.cpp:956-1018`; `L:src/styles.cpp:441-505` | Implemented | Rules appear in a scope picker with per-scope revision and 6-rule/750-char limits. | P3 |
| E7 | Inherited rules toggles per app | `A:233-250` (`From <voice>`, `From global rules`, `Off in <app>`) | `L:src/Main.qml:3915-3985`; `L:src/daemon.cpp:1078-1110` | Implemented | App scope lists inherited rules with switches and "Off in this app". | P3 |
| E8 | Add apps from PC, move/remove, installed-app discovery, app icons, app panel | `A:233-250` (`StylesV3AppsPanel`, `SXInstalledApps`, `Add App`, file filter `*.exe`) | Missing: `L:src/Main.qml:3995-4188` renders only apps present in the server snapshot; no add/remove/move app controls; no icon fields | Missing | Linux can only style apps Kivi has already seen/assigned; cannot add another installed app, move it between personas, or remove it. | P2 |
| E9 | Rule compile feedback, rejected/unsafe rules, suggested rules, saved-as-typed | `A:233-250`; `C:220-245` (`StylesSaveResult`, `rules_dropped`, `not_applied`) | `L:src/styles.cpp:30-48` parses `notApplied`/suggestion fields but QML never renders them or shows per-rule errors; only generic `Styles request failed` | Partial | Linux accepts rule text and shows generic failures; it does not explain why a rule was rejected, offer suggested rules, or show "saved as typed". | P2 |
| E10 | Styles help, tone examples/samples, voice descriptions | `A:233-250` (`StylesV3Help`, `SXExample`, `SXTones`) | Missing | Missing | No in-app Styles help, voice descriptions, or native/roman sample previews. | P3 |
| E11 | Native/Roman script toggle | `A:233-250` (`SXScript`, Native/Roman), `A:251-258` | `L:src/Main.qml:3601-3646`; `L:src/daemon.cpp:642-667` | Implemented | Script switch and `v2/persona-styles/script` save work; no sample text feedback. | P3 |
| E12 | Language, auto-detect, second language | `A:251-258` (Personas "language and script": language, auto-detect, second language) | `L:src/Main.qml:55-70`, `L:src/Main.qml:1238-1275` (single language hint only) | Partial | Linux has one language hint (11 languages); no second language and no per-persona language; does not include Assamese, which Windows onboarding offers. | P3 |
| E13 | App search and app list empty states | `A:233-250` | `L:src/Main.qml:3995-4020` | Implemented | Search filters by name/bundle id and shows no-match/empty text. | P3 |

---

## 6. Memory / Dictionary

| ID | Surface / capability | Windows evidence | Linux evidence | Status | Concrete user-visible disparity | Severity |
|---|---|---|---|---|---|---|
| F1 | Dictionary CRUD: word, description, category, wrong forms/aliases, delete | `A:259-272`; `C:139-162` | `L:src/Main.qml:2629-3160`; `L:src/memory.cpp:153-181`; `L:src/daemon.cpp:1495-1615` | Implemented | Add/edit/delete, category selection, alias add/remove, usage count, and shared marker work. | P3 |
| F2 | Dictionary search, category filters, sort (recent/A-Z/frequent/taught/learned) | `A:259-272`; `C:139-162` (`dictionary_metadata`) | Missing: no search field, category filters, or sort control in `L:src/Main.qml:2629-3160` | Missing | On a large dictionary users must scroll the entire list; cannot filter by category or sort by usage. | P2 |
| F3 | Team/shared terms read-only, learned/imported badges | `A:259-272` | `L:src/memory.cpp:102-121` (`readOnly` for non-personal scopes), `L:src/Main.qml:3118-3148` | Partial | Linux shows a "Shared" label and hides Edit/Delete for read-only terms; no team-owner notice or imported marker. | P3 |
| F4 | Import words from Wispr Flow (SQLite reader, 5,000 cap, status/undo) | `A:259-272`; `C:186-198` (`v1/data-imports`) | Missing | Missing | No import flow; users cannot bring dictionary words/shortcuts from Wispr Flow. | P2 |
| F5 | Account memory bootstrap (name/organization seed) | `A:259-272`, `A:417-422`; `C:139-162` (`v1/account-memory/bootstrap`) | Missing (no bootstrap endpoint in `L:src/*`) | Missing | First sign-in does not seed the user's name/organization or show the "Kivi already knows you" starter state. | P3 |
| F6 | Memory page: remembered items, learn-from-corrections toggle, forget, restore tombstone | `A:259-272` (Dictionary doubles as memory); `C:139-162` | `L:src/Main.qml:3161-3448`; `L:src/daemon.cpp:1565-1615` | Implemented | Linux has a dedicated Memory page with Forget, Restore for tombstones, and per-item learning switch. | P3 |
| F7 | Loading/error/empty states | `A:259-272`; `C:139-162` | `L:src/Main.qml:2818-2834`, `L:src/Main.qml:3240-3290` | Implemented | Loading, reload error with retry, and empty states exist. | P3 |
| F8 | Editor conflict/partial-save/draft preservation | `A:259-272`; `C:139-162` (`MemoryFormPartialSaveException`) | `L:src/Main.qml:2695-2725` (form resets only after successful save; no draft cache) | Partial | If save/add-alias partially succeeds or the page reloads, Linux does not keep a draft or explain partial save; server errors are generic. | P3 |
| F9 | Dictionary keyboard shortcuts (Ctrl+F, N, Ctrl+Enter, Esc) | `A:122-152`, `A:259-272` | Missing | Missing | No keyboard shortcuts within Dictionary; all actions require pointer/tab traversal. | P3 |

---

## 7. Spoken Shortcuts

| ID | Surface / capability | Windows evidence | Linux evidence | Status | Concrete user-visible disparity | Severity |
|---|---|---|---|---|---|---|
| G1 | List, create, edit, delete shortcuts; trigger/replacement/description | `A:273-284`; `C:186-198` | `L:src/Main.qml:2200-2628`; `L:src/daemon.cpp:1378-1494` | Implemented | CRUD works against `v1/spoken-shortcuts` with edit form and confirmation delete. | P3 |
| G2 | Active limit enforcement and count | `A:273-284`, `C:186-198` (`active_limit`) | `L:src/Main.qml:2510-2518`; `L:src/daemon.cpp:1096-1099` | Implemented | Shows "N of M shortcuts used", disables add at limit, and explains the limit. | P3 |
| G3 | Search, sort, pagination/load-more | `A:273-284` (`Search shortcuts`, `MatchCount`, load more) | Missing: `L:src/daemon.cpp:1110` fetches only `limit=100`; no search field in `L:src/Main.qml:2200-2628` | Missing | More than 100 shortcuts are not reachable, and users cannot search or count matches. | P2 |
| G4 | Client-side validation: duplicate trigger, one-word/no-letters warnings, overlap, 16,000 counter | `A:273-284`; `C:383-391` (`ShortcutWarnings`) | Partial: `L:src/daemon.cpp:50-60` checks empty/length only; server errors pass through | Partial | No duplicate/one-word/overlap warnings before save, no live character counter; conflicts only surface as server errors. | P2 |
| G5 | Undo delete | `A:273-284` (`Ctrl+Z` undo delete) | Missing | Missing | Deleting a shortcut is permanent immediately; no undo toast/action. | P3 |
| G6 | First-run empty state, sample shortcut, help | `A:273-284` | Partial: generic "No spoken shortcuts yet" in `L:src/Main.qml:2530-2548`; no sample/help | Partial | No example sign-off or help frames; less guidance for first-time users. | P3 |
| G7 | Offline cache / stale-data notice | `A:273-284` (`ShortcutsModelCache`, stale notice) | Partial: errors/reload only (`L:src/Main.qml:2339-2368`); no local cache | Partial | Without network the list is empty/error rather than showing the last loaded shortcuts. | P3 |

---

## 8. Analytics, Shared Terms, Leaderboard (hidden Windows pages)

| ID | Surface / capability | Windows evidence | Linux evidence | Status | Concrete user-visible disparity | Severity |
|---|---|---|---|---|---|---|
| H1 | Local Analytics page (30-day rollup, pace, top apps) | `A:311-321`; `A:94-118` (hidden, not launch-accessible); `W:Kivi.App.Views.Pages/AnalyticsPage.xaml` | `L:src/analytics.h:14-132`, `L:src/analytics.cpp` (pure helpers; no UI or daemon command) | Different-by-design | Hidden on Windows and not reachable there either; Linux has the rollup helpers but no page. No user-visible loss from a shipped surface. | P3 |
| H2 | Client telemetry/analytics event pipeline | `A:436-443`; `C:412-430` (PostHog, spool/outbox, `v1/telemetry/client_events`) | Missing (no telemetry/PostHog/spool code in `L:src`) | Missing | No product/operational telemetry is sent from Linux. Not user-facing; a privacy benefit, but a product-measurement parity gap. | P3 |
| H3 | Shared Terms page | `A:322-326` (hidden; sample data in `PageData.SharedTerms`; no live store); `W:Kivi.App.Views.Pages/SharedTermsPage.xaml` | Missing page; team terms appear read-only in Dictionary/Memory via scope (`L:src/memory.cpp:102-121`) | Different-by-design | Hidden and sample-only on Windows, so not a mandatory shipped feature. Linux lacks only the prototype page, not the live read-only team-term behavior. | P3 |
| H4 | Leaderboard page | `A:322-326` (hidden; sample data in `PageData`; no live endpoint) | Missing | Different-by-design | Hidden and mock-only on Windows; no live contract to port. | P3 |
| H5 | Stub page (`ClipboardStub`) | `A:322-326` (unused) | Missing | Different-by-design | Dead/unused Windows placeholder; no action needed. | P3 |

---

## 9. Settings

| ID | Surface / capability | Windows evidence | Linux evidence | Status | Concrete user-visible disparity | Severity |
|---|---|---|---|---|---|---|
| I1 | General: Appearance (System/Light/Dark), Language, Style preset | `A:285-310` (General pane); `A:453-457` | `L:src/Main.qml:1238-1370`; `L:src/settings.h:8-35`; `L:src/daemon.cpp:141-155` | Implemented | All three settings exist and persist; Linux groups them under General. | P3 |
| I2 | Idle/inactivity timeout | `A:285-310` (`Inactivity timeout`, 3 min default/custom) | `L:src/Main.qml:1510-1540`; `L:src/settings.h:26` (180 s default) | Implemented | Equivalent control; Linux label is "Idle timeout" and range 30-1800 s. | P3 |
| I3 | Open at restart, Reduce animation, Welcome demo replay | `A:285-310` (General Behavior/Getting started) | Missing | Missing | No autostart toggle, reduced-motion option, or way to replay onboarding. | P2 |
| I4 | Settings search, compact mode, per-pane Reset/Confirm reset | `A:285-310`, `A:458-500` | Missing | Missing | No search across settings, no compact back-stack, no reset-to-defaults for panes. | P2 |
| I5 | Shortcuts pane (Kivi key, Hey Kivi key, Cancel take, Esc cancel, Paste last) | `A:285-310`; `C:353-371` | Missing (chords live only in external Hyprland config) | Missing | Users cannot configure or inspect the talking/cancel/paste-last shortcuts in the app. | P1 |
| I6 | Orb/pill look and behavior (Pixel/Pill, size, wave speed, accent, tooltips, drag, paste visibility, haptics) | `A:285-310`; `C:472-478` | Partial: `L:src/Main.qml:1647-1765` (visibility, position, scale, sounds); `L:src/Pill.qml` (pill only, no interaction) | Partial | Linux can pin the pill and scale it, but has no Pixel/Mini orb, drag-to-move, tooltips, wave speed/accent, paste-visibility box, or haptics. | P2 |
| I7 | Microphone device picker, System default, refresh | `A:285-310` (Microphone pane) | `L:src/Main.qml:1560-1590`; `L:src/backend.cpp:386-409`; `L:src/platform.cpp:33-81` | Implemented | System default plus device list with Refresh; device labels come from `pactl`. | P3 |
| I8 | Microphone permission status, "Open settings", test meter | `A:285-310` (`Microphone access`, `Test your mic`), `A:449-452` | Missing (only capture error text from `parec` in `L:src/audio.cpp:85-103`) | Missing | No permission/availability diagnosis or standalone mic test; users with silent/blocked capture get a generic error while recording. | P2 |
| I9 | Permissions: Read nearby text (screen context) | `A:285-310`; `A:449-452` | `L:src/Main.qml:1428-1445` (under Dictation); `L:src/daemon.cpp:1985`; `L:src/screencontext.cpp` | Implemented | Equivalent toggle and capture gating, including incognito block; placement differs. | P3 |
| I10 | Privacy & data controls (retention/ZDR, incognito, deletion, org policy, policy link) | `A:285-310`, `A:407-416` | `L:src/Main.qml:1777-2140`; `L:src/privacy.cpp`; `L:src/daemon.cpp:470-580` | Implemented | Device-only memory, ZDR banner, org training/ZDR toggles, deletion schedule/cancel, and privacy policy link are present. | P3 |
| I11 | "Retry failed dictations" toggle and 1 GiB/100-take retention limits | `A:285-310`, `A:407-416`; `C:444-452` | Missing (no setting in `L:src/settings.h`; `RetainedAudioStore` unused) | Missing | No way to opt into or inspect retained failed recordings; failed audio is never kept. | P0 |
| I12 | Plan & billing, usage, entitlement, limit messaging | `A:285-310` ("Plan & billing"); `C:77-93` (`v1/usage`, `v1/billing/entitlement`) | Missing (no usage/entitlement calls in `L:src/*`) | Missing | Linux has no plan/usage/entitlement view and no proactive limit notice; users cannot see remaining quota or renewal state. | P1 |
| I13 | Account pane: profile card, workspace, sign out confirm, account identity | `A:285-310`, `A:327-332` | `L:src/Main.qml:2145-2195` (email/name + direct Sign out) | Partial | No profile/workspace card, no confirm step, no account menu; sign-out works directly. | P2 |
| I14 | About pane: help/email logs, updates, social links, privacy, diagnostics | `A:285-310`; `A:444-457` | Missing (privacy link exists only in Privacy & data, `L:src/Main.qml:2127-2136`) | Missing | No About page, support/log email, update section, social links, or diagnostics. | P2 |
| I15 | Settings storage health/recovery notices | `A:285-310` (`SettingsStorageHealthNotice`) | Missing; `L:src/settings.cpp:48-65` silently falls back to defaults on unreadable JSON | Missing | Corrupt/unreadable settings are silently replaced by defaults instead of explaining recovery. | P3 |

---

## 10. Onboarding, authentication, account

| ID | Surface / capability | Windows evidence | Linux evidence | Status | Concrete user-visible disparity | Severity |
|---|---|---|---|---|---|---|
| J1 | First-run onboarding host: welcome, signed-in, permissions, lessons, practice, "Go" | `A:370-392`; `W:Kivi.App.Views.Onboarding/OnboardingExperience.cs`, `OnboardingJourney.cs` | Missing (no onboarding code; sign-in leads directly to Record in `L:src/Main.qml:596-1018`) | Missing | New users get no walkthrough of hotkeys, hold vs tap, permissions, or first-take practice; the help overlay is the only discovery aid. | P2 |
| J2 | Onboarding language, role, styles/script, Hey Kivi examples | `A:370-392` (`OnboardingLanguage`, `OnboardingRole`, `OnboardingStyles`) | Missing | Missing | Language/script choice, role-based personalization, and style setup at first run are absent. | P3 |
| J3 | Sign-in: Continue with Google, email OTP, email+password | `A:360-369`; `C:444-465` | `L:src/Main.qml:614-848`; `L:src/auth.cpp:263-380,559-650`; `L:src/daemon.cpp:1160-1272` | Implemented | All three methods work, with cancel-Google, password/code toggle, and error display. | P3 |
| J4 | Create account / sign-up | `A:360-369` (`Create account`) | Missing: `L:src/auth.cpp` has only `self-service/login/api`; no registration call/UI | Missing | A user without an existing Sarvam account cannot create one in the Linux app; must go to the website. | P1 |
| J5 | Forgot password / reset / recovery code | `A:360-369` (`Forgot password`, `RecoveryCode`, `RecoveryNewPassword`) | Missing: no recovery endpoint or UI in `L:src/auth.cpp`/`Main.qml` | Missing | Users who forget their password cannot recover from the Linux app. | P1 |
| J6 | Email verification, resend code and 30 s cooldown | `A:360-369` (`Verification`, `ResendCooldown`) | Partial: `L:src/Main.qml:731-753` OTP field; `L:src/daemon.cpp:1172-1218`; no resend action once `otpSent` | Partial | If the code is lost, the UI hides "Send code" and offers no resend; no cooldown/countdown. | P2 |
| J7 | Google linking/merge with existing email account | `A:360-369` (`Linking`, `UpdateLinkingHint`) | Partial: `L:src/auth.cpp:510-530` refuses when Google returns an existing-account condition and tells user to use password; no link flow | Partial | No in-app account-linking flow; users must sign in with password instead. | P2 |
| J8 | Session restore, expiry, splash, "session expired" | `A:360-369`, `A:155-171` | `L:src/auth.cpp:175-190` loads saved token without expiry UI; `L:src/daemon.cpp:2204-2234` surfaces `UNAUTHORIZED` as an error | Partial | Expired sessions silently fall back to sign-in/error; no dedicated "session expired" prompt or splash. | P2 |
| J9 | Partner campaign/licence offer, banner, licence notice | `A:360-369` (`PartnerOfferBanner`), `A:333-354` (`LicenceNotice`) | Missing | Missing | No partner offer or licence activation banner; campaign endpoints are absent from Linux. | P3 |
| J10 | Sign-out confirmation and shell re-lock | `A:285-310`, `A:327-332` | `L:src/Main.qml:2170-2192` (direct Sign out), `L:src/daemon.cpp:1275-1295` | Partial | Linux signs out immediately without confirmation; it does return to the sign-in screen. | P3 |
| J11 | Auth validation, password requirements, error mapping, support email | `A:360-369` | Partial: basic errors in `L:src/auth.cpp:37-60`, `L:src/Main.qml:812-842`; no password requirements/support mail | Partial | Linux does not validate password rules, explain recovery, or offer a support email with trace details. | P2 |
| J12 | Profile picture / sticker avatar picker | `A:327-332` (`ProfilePicker`) | Missing | Missing | No avatar/profile editor; account shows only name/email. | P3 |

---

## 11. Privacy, deletion, retention, account boundary

| ID | Surface / capability | Windows evidence | Linux evidence | Status | Concrete user-visible disparity | Severity |
|---|---|---|---|---|---|---|
| K1 | Incognito mode (Settings + persistent chip, resets on quit) | `A:407-416`, `A:327-332` | `L:src/daemon.cpp:68-70,148-149,2088`; `L:src/Main.qml:519-542,1452-1486` | Implemented | Takes still paste, history/memory/clipboard/context are gated, state resets at daemon start. | P3 |
| K2 | Device-only memory / ZDR toggle and banner | `A:407-416`; `C:163-185` | `L:src/Main.qml:1889-1962`; `L:src/privacy.cpp:82-116`; `L:src/daemon.cpp:517-545` | Implemented | Banner and `data_retention_enabled` save work; switch disabled under org-enforced ZDR. | P3 |
| K3 | Organization policy: training opt-out and ZDR, owner-only | `A:407-416`; `C:163-185` | `L:src/Main.qml:2040-2140`; `L:src/privacy.cpp:30-79,117-160`; `L:src/daemon.cpp:1020-1050` | Implemented | Role resolution and `PUT v1/org/privacy-policy` exist; caption covers owner/member/unknown states. | P3 |
| K4 | Schedule/cancel deletion (7 days) | `A:407-416`; `C:163-185` | `L:src/Main.qml:1965-2035`; `L:src/daemon.cpp:550-580` | Implemented | "Schedule deletion…"/confirm "Confirm wipe in 7 days"/"Cancel deletion" exist, with pending purge date. | P3 |
| K5 | Local purge when deletion completes; account residue sweep; partial-failure copy | `A:407-416`; `C:163-185` (`ContentPurge`, `OwnerDeletionState`, `purges-owed`) | Partial: `L:src/daemon.cpp:444-462` clears only history and memory; clipboard/styles/retained audio not purged; no partial/local-failure copy | Partial | After a server deletion completes, Linux clears History and Memory but leaves Clipboard history and any cached styles; no warning if local purge was incomplete. | P1 |
| K6 | Retained failed audio store (1 GiB / 100 takes; unresolved never evicted; remove on disable) | `A:407-416`; `C:444-452` | `L:src/retainedaudio.h:14-119`, `L:src/retainedaudio.cpp` implemented standalone but unused; no setting/daemon integration | Partial | The safe storage component exists but is not wired; users never get retained audio, limits, or purge-on-disable behavior. | P2 |
| K7 | Screen context consent ("Read nearby text") | `A:407-416`, `A:449-452`; `C:466-500` | `L:src/Main.qml:1428-1445`; `L:src/daemon.cpp:1985`; `L:src/screencontext.cpp:499-520` | Implemented | Consent toggle gates AT-SPI2 capture and incognito blocks it; no Windows-style permission page. | P3 |
| K8 | Sign-out/account boundary (owner data clearing/reload) | `A:407-416`; `C:163-185` | `L:src/daemon.cpp:258-270` (`clearShortcuts` clears memory/privacy/styles and syncs clipboard); history not owner-scoped | Partial | Sign-out clears account-scoped caches and reloads clipboard owner; local History is not reset and remains visible to the next signed-in account on the same PC. | P2 |
| K9 | Privacy policy link | `A:285-310`, `A:407-416` | `L:src/Main.qml:2127-2136` (`https://heykivi.ai/privacy`) | Implemented | Opens the same privacy URL. | P3 |
| K10 | At-rest protection of local secrets/data | `C:444-465` (DPAPI secrets, retained audio, encrypted clipboard), `A:407-416` | `L:src/auth.cpp:192-209` (session file mode 0600, plaintext JSON); `L:src/clipboard.cpp` plaintext JSON; `L:src/history.cpp` SQLite | Partial | Session token, clipboard history, and history are plaintext on disk (owner-readable); Windows uses DPAPI for secrets/clipboard/retained audio. | P2 |
| K11 | Analytics privacy gate (incognito/ZDR) | `C:412-430` | Missing (no analytics pipeline) | Different-by-design | No telemetry exists to gate; privacy is stronger, measurement weaker. | P3 |

---

## 12. Failed-take retry and recovery

| ID | Surface / capability | Windows evidence | Linux evidence | Status | Concrete user-visible disparity | Severity |
|---|---|---|---|---|---|---|
| L1 | `RetainedAudioStore` implementation (quota, unresolved retention, corrupt index handling, owner purge) | `A:407-416`; `C:444-452`; `W:Kivi.Platform.Audio/RetainedAudioStore.cs` | `L:src/retainedaudio.h:14-130`, `L:src/retainedaudio.cpp:112-916` (standalone; not included in daemon state or commands) | Partial | Component exists and compiles, but no caller records failed audio, so the user-visible retention feature does not exist. | P2 |
| L2 | Retry UI: per-take Retry/Clear, Retry all, progress, recovered/failed result | `A:193-210`, `A:211-225`, `A:355-359` | Missing | Missing | No Retry button on failed Record/History rows and no Retry all; failed dictations cannot be recovered. | P0 |
| L3 | Retry mechanics: reformat saved raw text or replay retained audio; clear resolved | `A:193-210`, `A:407-416`; `C:444-452` | Missing | Missing | No retry command/API in `L:src/daemon.cpp`; users must re-dictate. | P1 |
| L4 | Offline recording, connection-loss recovery, reconnect/replay, link-loss ring | `C:248-314`, `C:304-307` (`LinkLostRingCapFrames`), `A:407-416` | `L:src/dictation.cpp:342-361` fails immediately on socket error/disconnect; no reconnect or offline queue | Missing | A brief network drop or server close turns an in-progress take into a failed history row and loses the audio; Windows reconnects/replays and can retain the take. | P1 |
| L5 | Failure cues and visibility (error/blocked/soften cues, failed take state) | `A:193-210`; `C:328-350`; `C:466-500` | Partial: `L:src/daemon.cpp:2204-2234` sets error + failed row; `L:src/cues.cpp` only Start/Stop/Complete are played (`L:src/daemon.cpp:1877,1940,2001,2098,2178`) | Partial | Failures show text but play no error/blocked cue and offer no recovery action. | P2 |

---

## 13. Updates, help, reports, logs, diagnostics

| ID | Surface / capability | Windows evidence | Linux evidence | Status | Concrete user-visible disparity | Severity |
|---|---|---|---|---|---|---|
| M1 | Automatic update check and install | `A:444-448`; `W:Kivi.App.Services/UpdateService.cs:80-86` (Velopack, 4 h recheck) | Missing; package-managed via `L:packaging/PKGBUILD` | Different-by-design | Linux updates via the system package manager; there is no in-app update check/download. Acceptable for Arch/Omarchy, but users get no "update ready" notice. | P3 |
| M2 | Update UI: sidebar card/mini, progress, restart-after-take, What's new, failure copy | `A:285-310`, `A:333-354`, `A:444-448` | Missing | Missing | No update status, What's new dialog, or restart-after-take behavior. | P3 |
| M3 | "How to use Kivi" guide and Help menu actions | `A:333-354` | Missing (only `?` shortcut list; `L:src/Main.qml:4586-4630`) | Missing | No guided help for dictation/voice edit/Hey Kivi, no mic/offline fix links, no Settings/Report entries. | P2 |
| M4 | Keyboard shortcuts overlay | `A:122-152`, `A:333-354` (`ShortcutsSheet`) | `L:src/Main.qml:4586-4630` | Implemented | `?` toggles an overlay with the main Linux shortcuts; list is shorter but accurate. | P3 |
| M5 | Report a problem with logs, email fallback, contact email copy | `A:333-354`; `C:77-93` (`v1/reports`), `C:424-430` | Missing | Missing | No in-app report form, log bundle, mail draft, or contact-email copy; feedback loop is absent. | P2 |
| M6 | Report a mistake on a history take | `A:211-225`, `A:333-354`; `C:77-93` (`v1/reports` history/take) | Missing | Missing | Cannot send a corrected take or explanation from Linux. | P2 |
| M7 | About/social/privacy links | `A:285-310` | Partial: privacy link in Settings (`L:src/Main.qml:2127-2136`); no About page/social links | Partial | Privacy policy is reachable; no About, X/Instagram, or version/build info page. | P3 |
| M8 | Startup failure report and "already running" notice | `A:28-88`, `A:333-354` | Missing | Missing | Linux startup failures are silent/blank; no notice window or send-report action. | P3 |
| M9 | Diagnostics/logs location and export | `A:285-310` (`Diagnostics` dev section), `A:407-416` | Missing (no log bundle/export code) | Missing | No diagnostics view or exportable logs for support. | P3 |
| M10 | CLI `--help`, `--version`, `--status` | `A:32-45` (Windows CLI handling) | `L:src/main.cpp:61-80,109-120,195-230` | Different-by-design | Linux has a useful CLI surface; commands differ by platform. | P3 |

---

## 14. Platform integrations

| ID | Surface / capability | Windows evidence | Linux evidence | Status | Concrete user-visible disparity | Severity |
|---|---|---|---|---|---|---|
| N1 | Tray host, icon, popover, tray actions | `A:355-359`; `C:489-500`; `W:Kivi.Platform.Tray/TrayPopover.xaml` | Missing | Missing | No tray icon/popover, no recent takes/retry/clipboard toggle/settings/quit from the desktop panel. | P2 |
| N2 | Clipboard monitor | `C:392-411` (`SystemClipboardMonitor`) | `L:src/daemon.cpp:303-342` (`wl-paste --watch`), `L:src/main.cpp:83-101` | Implemented | Text clipboard capture works via `wl-clipboard`; no image/rich capture, which is not required for text history. | P3 |
| N3 | Paste mechanics: clipboard preservation, rich formats, target verification, secure-field refusal, terminal handling | `C:392-411`; `W:Kivi.Platform.Paste/SendInputPasteService.cs` | `L:src/platform.cpp:102-195` (`wl-paste --no-newline`, `wl-copy`, `wtype`), `L:src/daemon.cpp:1907-1916` sensitive block, `L:src/platform.cpp:85-100` terminal class | Partial | Linux saves/restores only text: dictating while an image/rich clipboard is present overwrites it permanently; no paste verification, target-change recovery, or restore of non-text formats. | P1 |
| N4 | Selection context (external selection capture for Voice edit) | `C:489-500` (`UiaSelectionReader`, `ClipboardSelectionReader`) | `L:src/screencontext.cpp:499-520`; `L:src/platform.cpp:154-175`; `L:src/daemon.cpp:1899-1916` | Implemented | AT-SPI2 selection plus clipboard fallback; blocks password/sensitive focus. | P2 |
| N5 | Screen context (frontmost app, focused field, UI tree) | `C:248-264`, `C:466-500` (`UiaContextCapture`) | `L:src/screencontext.cpp:1-520`; `L:src/daemon.cpp:1985`; `L:src/dictation.cpp:287-314` | Implemented | AT-SPI2 context is captured into end_of_speech when enabled and not incognito; Linux depends on accessibility bus availability. | P3 |
| N6 | Audio capture: 16 kHz mono PCM, device selection, default source | `C:466-471` (WASAPI + resampler); `C:265-281` (KAF1 addressed audio) | `L:src/audio.cpp:44-103` (`parec --rate=16000 --format=s16le --channels=1`); `L:src/platform.cpp:33-81`; `L:src/dictation.cpp:206-240` | Implemented | Capture and addressed KAF1 protocol match; device list uses `pactl`. | P3 |
| N7 | Microphone permission/access probe, privacy switch, test | `C:466-471`; `A:449-452` | Missing | Missing | No permission status, OS settings deep-link, or mic test; only capture failure text. | P2 |
| N8 | Earcons + haptics catalog, debounce, phase mapping | `C:328-350`; `W:Kivi.Platform.Cues/*` | `L:src/cues.cpp:10-104` (7 assets mapped, only Start/Stop/Complete played); `L:src/daemon.cpp:1877,1940,2001,2098,2178` | Partial | Linux has sounds for start/stop/complete only; no error/blocked/soften/notify cues, cancel-confirmation cue, or haptics. | P2 |
| N9 | Global low-level keyboard hook | `C:351-371` | `L:README.md:81-87`; `L:src/main.cpp:122-178` (external Hyprland bindings) | Different-by-design | Hyprland owns chords; no in-app hook, and no in-app validation/rebinding (covered by A9). | P3 |
| N10 | Omarchy integration: theme/language following, provider adapter, installer | `A:453-457`; Windows equivalents are native theme/Win32 integration | `L:src/theme.cpp:203-273`; `L:src/translator.cpp:14-70`; `L:share/omarchy-dictation-kivi:1-9`; `L:share/omarchy-install-dictation-kivi:1-54`; `L:README.md:99-110` | Partial | Theme/language/provider discovery work; installer only binds/selects a dictation provider, not the edit (Super+Alt+E) or cancel chords promised by help/README. | P2 |
| N11 | Floating pill/orb placement, top/bottom, multi-monitor, click-through | `C:472-478`; `A:393-404`; `C:489-500` (`LayeredOrbHost`) | `L:src/main.cpp:300-430`; `L:src/Pill.qml`; `L:src/pill.h`; `L:src/Main.qml:1647-1725` | Partial | Pill is top/bottom centered on the focused Hyprland monitor and scales, but it is visually only: `WindowTransparentForInput`/`KeyboardInteractivityNone` (`L:src/main.cpp:339,353`), no drag, no click-to-talk, no menus, no transcript box. | P2 |
| N12 | Single instance, launch at login, URL protocol | `C:444-465`, `C:489-500` | `L:src/daemon.cpp:119-136` (socket singleton); no autostart/protocol registration | Partial | Daemon singleton works; no autostart or URL scheme; GUI can be launched multiple times. | P2 |
| N13 | OAuth callback transport | `C:444-465` (`kivi://callback` protocol relay) | `L:src/auth.cpp:28-30,559-650` (loopback `127.0.0.1:51234`; landing probe) | Different-by-design | Loopback callback is a valid Linux alternative; requires port 51234 free and a browser. | P3 |
| N14 | Accessibility/automation names and keyboard operation | `A:122-152`; `A:193-404` (AutomationIds throughout) | `L:src/Main.qml` has `Accessible.name` on many fields; no row keyboard model/settings search | Partial | Screen-reader labels exist on key controls, but keyboard operation and named row actions are far less complete than Windows. | P2 |
| N15 | Network/offline/proxy handling | `C:248-314` (offline probe, reconnect budgets), `C:489-500` (WinHTTP proxy), `A:407-416` (connectivity banner) | `L:src/api.cpp`, `L:src/daemon.cpp` direct HTTPS; no offline state/proxy UI/queue | Partial | No proxy selection, offline indicator, or reconnect/queue; a network drop immediately fails a take. | P2 |

---

## 15. Prioritized top 15 concrete gaps and fixes

Ordered by user impact. All paths are in `/home/prathamd/Projects/kivi`.

1. **P0 — Wire retained failed takes and Retry/Retry all (B5, C5, I11, L1-L2).** `RetainedAudioStore` exists but is dead code; failed audio is discarded in `DictationSession::fail`/`KiviDaemon::handleFailure`. Wire capture chunks into the store on failure, add `take_retry`/`take_retry_all` daemon commands that replay retained PCM or reformat saved raw text, expose per-row Retry/Clear and Retry all in History/Record, add the Privacy & data "Retry failed dictations" toggle with 1 GiB/100-take limits and purge-on-disable, and surface recovered/failed counts. Files: `src/retainedaudio.*`, `src/daemon.cpp`, `src/history.*`, `src/settings.*`, `src/Main.qml`.
2. **P0 — Persist and recover in-flight takes across connection loss (L4).** `DictationSession::onSocketError/onDisconnected` immediately fails (`src/dictation.cpp:342-361`). Add reconnect with a bounded audio replay ring and resume/final recovery, or at minimum retain the PCM and route to Retry; show "reconnecting/next take" status instead of losing the take.
3. **P1 — Add account creation and password recovery (J4-J5).** `AuthClient` only calls Kratos `self-service/login/api`; add `self-service/registration/api` and recovery flows plus UI ("Create account", "Forgot password", recovery code/new password) and validation messages. Files: `src/auth.cpp`, `src/daemon.cpp`, `src/Main.qml`.
4. **P1 — Make the floating pill useful, not click-through-only (N11, I6, A6).** `Pill.qml` has no input and is opened with `WindowTransparentForInput`/`KeyboardInteractivityNone`. Add a non-click-through interactive transcript box (copy, retry, open History, open Kivi) or at least click-to-toggle/copy/retry and orb menus; add tooltips/move support where compatible with Wayland layer-shell.
5. **P1 — Preserve the user's clipboard when pasting (N3).** `pasteToActiveApp` only snapshots/restores text; dictating over an image/rich clipboard destroys it and leaves Kivi text behind. Snapshot all `wl-paste --list-types` formats (or avoid overwriting while auto-paste runs), restore after the paste window, verify the active target, and warn when restoration is uncertain. Files: `src/platform.cpp`, `src/daemon.cpp`.
6. **P1 — Complete local purge after deletion and account changes (K5, K8).** `applyPrivacyRemote` clears History and Memory only. On completed deletion and sign-out/account switch, purge the owner's clipboard history, style cache, retained audio, and any cached draft; report partial local failures. Files: `src/daemon.cpp`, `src/clipboard.cpp`, `src/styles.cpp`, `src/retainedaudio.*`.
7. **P1 — Show plan, usage, and limits before a take fails (B6, I12).** Add `GET v1/usage` and `v1/billing/entitlement` calls, a Settings Plan & billing pane, a Record/home usage line, and offline/quota callouts; disable or warn near limits. Files: `src/api.cpp`, `src/daemon.cpp`, `src/backend.*`, `src/Main.qml`.
8. **P1 — Add the Settings Shortcuts pane with real chord setup and global cancel/edit bindings (A9-A11, I5, N10).** Provide Kivi/Hey Kivi/cancel/paste-last rows, capture/validation, and write or validate Hyprland bindings; at minimum install Super+Alt+E and a cancel binding via the Omarchy adapter and document conflict behavior.
9. **P1 — Implement full Hey Kivi beyond selection editing (B10).** Allow an empty-cursor ask/generate request, multi-turn follow-up with session ledger, clarification prompts, and transcript-box editing; reuse `v1/edit` envelope fields from `C:94-113`. Files: `src/edit.h`, `src/daemon.cpp`, `src/Main.qml`.
10. **P1 — Restore clipboard and style purge plus richer clipboard parity (D5-D7, N1).** Add the system tray (or Omarchy bar plugin) with clipboard toggle, recent takes, retry, settings, quit; add paste-last hotkey/ring; raise Kivi-source clipboard cap to 100,000 and keep text history independently for paste-last.
11. **P2 — Add first-run onboarding (J1-J2).** A compact flow covering permissions, hold-vs-tap hotkeys, language/script, first take, edit shortcut, and styles; skip-able and re-openable from Settings/Help, replacing the current direct jump to sign-in/Record.
12. **P2 — Finish History workflows (C2-C8).** Add app/type/date filters, paging, load-error retry, take detail sheet (original/final, conversation), copy original/download, undo delete, report-mistake, and row keyboard navigation/context menus.
13. **P2 — Add About/Help/Report/logs (A6, M3, M5-M9).** Implement a help menu with How-to, Report a problem (log bundle + mail fallback), contact email copy, About (version, privacy/social), diagnostics export, and startup-failure reporting; wire the existing `v1/reports` endpoints if available.
14. **P2 — Restore Dictionary/Memory discovery features (F2, F4-F5).** Add search, category filters, and sort (metadata already parsed), account name/org bootstrap, and Wispr Flow import (`v1/data-imports`, SQLite reader) plus a starter state.
15. **P2 — Finish Styles and Shortcuts authoring parity (E8-E9, G3-G4).** Add an app picker/add-move-remove flow (`v2/persona-styles/apps/place` already in core), app icons, rule compile feedback/suggested rules, and Shortcuts search, pagination, duplicate/one-word warnings, and character counter. Then add microphone test/permission guidance (I8/N7) and settings search/reset (I4).

---

## 16. Short "no change needed" list

- **Hidden Windows Analytics, Shared Terms, Leaderboard, Stub pages (H1, H3-H5):** hidden/mock-only on Windows with no live user-facing contract; Linux's absence (or pure analytics helpers) is acceptable.
- **Styles v1 Personas fallback (E2):** Linux consistently uses the v2 persona-styles API; no need to port the legacy v1 fallback while v2 is served.
- **Theme following Omarchy and Hyprland rounding (A13):** intentionally platform-native; only high-contrast/reduced-motion are optional polish.
- **Global talk hotkeys via Hyprland (A8, N9):** platform-appropriate; keep as external configuration as long as installer/docs and validation cover the promised chords (A9-A10 remain the actionable part).
- **Sidebar exposing Settings/Clipboard directly (A3, D10):** improvement, not a disparity.
- **CLI `--help`/`--status`/`--dictation` surface (M10):** useful Linux-native administration; no Windows parity required.
- **Obsolete destructive `/tmp` artifacts or Windows-only automation (UIA, DPAPI, WinHTTP, Velopack, Win32 SendInput):** correctly replaced by AT-SPI2/DBus, `wl-clipboard`, `wtype`, PipeWire `parec`, and pacman; only the user-visible behaviors called out above need work.
