# Remaining Windows to Linux parity work

Status after the P0 pass: failed-take retention, Retry, and Retry all, WebSocket
timeouts, ping-pong, reconnect with replay, missing-range resend, late-final
REST recovery, owner-scoped history, Secret Service session secrets, encrypted
clipboard history, the durable deletion ledger, verified paste targets,
multi-format clipboard preservation, and suspect or degraded final handling are
implemented and covered by `bin/test`. Details and evidence live in
`SHADOW_FEATURE_MATRIX.md`, `SHADOW_PROTOCOL_DIFF.md`, and `MASTER_INDEX.md`.

Remaining gaps, in rough priority order. Checkboxes are implementation work, not
done in the P0 pass.

## P1 major shipped flows and security or tenant correctness

- [ ] **Tenant scope and auth restore hardening** (`SHADOW_PROTOCOL_DIFF` Auth
      rows): select and send default personal `org_id`/`workspace_id` when
      minting the org JWT; preserve the rejected/cached tenant scope on refresh
      and 401 re-mint; verify the minted scope matches; require JWT tenant scope
      when resolving org role; validate saved sessions with `whoami` on restore,
      enforce the account-switch fence, and add an explicit session-expired
      prompt/splash instead of falling back silently.
- [ ] **Account creation, password recovery, verification resend, linking**
      (`J4`, `J5`, `J6`, `J7`): Kratos registration, recovery code/new password,
      OTP resend with cooldown, Google linking/merge for existing email; map
      errors and password rules with actionable copy/support fallback.
- [ ] **Settings Shortcuts pane and global chords** (`A9`, `A10`, `A11`, `I5`,
      `N10`): app-level Kivi, Hey Kivi, cancel, and paste-last rows, chord capture
      and validation or clash warnings, write or validate Hyprland binds, install
      `Super+Alt+E` for edit and a global cancel binding (including double-tap or
      Esc where Hyprland supports it), and expose the paste-last ring and hotkey
      (`D6`).
- [ ] **Full Hey Kivi** (`B10`): ask/generate with no selection, multi-turn
      follow-up and clarification, logical session ledger, and transcript-box
      editing/retry beyond current selection-edit (`text_edit` + `v1/edit`).
- [ ] **Interactive pill / transcript box** (`N11`, `I6`, `A6`): non-click-through
      LayerShell orb/pill or companion box with copy/retry/open History/open Kivi,
      tooltips, drag/move, status/banner copy, and click-to-toggle where the
      compositor permits.
- [ ] **Tray or Omarchy bar popover and clipboard parity** (`N1`, `D5` to `D7`):
      recent takes, Retry all, clipboard toggle, settings, quit; Kivi-source
      clipboard cap 100,000; paste-last ring independent of clipboard history;
      permanent/rich clipboard ring policy.
- [ ] **Endpoint/identity configuration and protocol headers**
      (`SHADOW_PROTOCOL_DIFF`): staging, QA, local, and custom endpoint overrides,
      auth realm override, anonymous loopback, dynamic client identity,
      `traceparent`, `X-Kivi-Connection-ID`, and installation ID, REST client,
      platform, version, timezone, and install headers, and auth HTTP identity
      headers.
- [ ] **Residual WebSocket protocol parity**: legacy raw-PCM fallback when
      `addressed_pcm_v1` is not negotiated; 1 s ready-drain fallback; ack privacy
      fields (`zdr_active`, `privacy_mode`, data retention, learning disabled,
      enforced-by-org, incognito); exact catch-up ack stall/repair + EOS-resend
      semantics; complete error classification for connect and stream without
      parsing `errorString`; session/route budget constants where they affect
      behavior.
      (Current reconnect replays the whole take under a new generation and
      resends missing ranges after EOS; it does not maintain the 600-frame
      link-loss ring or exact Windows catch-up ack timers.)
- [ ] **Connection/offline recovery UX** (`B6`, `L5`, `N15`): offline/slow-link
      banner ladder, retained-vs-not-retained hints, reconnect/retrying status,
      error/blocked/soften cues, proactive quota/limit callout before a take
      fails, and proxy selection/diagnostics.
- [ ] **Deletion and account-boundary completeness** (`K5`, `K8`):
      pending-deletion sign-in guard and legacy attribution migration;
      `purges-owed`/`deletes-owed` compatibility and audit; wipe-owed retry on
      scope verification and every account boundary; session-expiry vs deliberate
      sign-out distinction is implemented for audio purge but should be
      exercised in end-to-end account-switch tests; purge remaining temp/log/
      settings-backup planes and support bundles.
- [ ] **At-rest protection and secret health**: encrypt retained failed-take audio
      at rest (currently WAV + JSON with 0700/0600 permissions, not encrypted);
      add Secret Service health canary/round-trip probe and explicit fallback
      diagnostics; avoid plaintext credential files whenever Secret Service is
      available (live migration verified, fallback remains 0600).
- [ ] **Packaging and release blockers**: upstream `omacom/kivi` repository and tag
      availability and external `omacom/omarchy-pkgs/pkgbuilds/kivi`;
      `sha256sums=('SKIP')`; no Windows VM/tooling in this environment for live
      side-by-side parity runs (all Windows behavior is decompile-evidence based).

## P2 convenience and edge workflows

- [ ] **History workflows** (`C2` to `C8`): app, type, and date filters, paging and
      load-error retry, take detail with original and final switch and conversation
      tab, copy original, download and export, undo delete, retried badge,
      report-a-mistake, row keyboard navigation, and context menus.
- [ ] **Home and Record discovery** (`B4`, `B8`, `B9`): recent takes and Retry all
      on Record, "All takes" and "Your space" cards linking to Dictionary, Styles,
      and Voice edit.
- [ ] **Onboarding** (`J1`): skip-able/re-openable first-run flow covering
      permissions, hold-vs-tap, language/script, first take, edit shortcut and
      styles.
- [ ] **Auth polish** (`J6` to `J8`, `J11`): OTP resend countdown, Google linking
      hint, session-expired and splash UX, password requirements, support email
      with trace details, and error mapping parity.
- [ ] **Styles parity** (`E1`, `E8`, `E9`): v3 routing/flags/fallback, rule
      compile feedback (`rules_dropped`, `not_applied`), suggested rules, add/
      move/remove installed apps, app icons and app panels.
- [ ] **Dictionary and memory discovery** (`F2`, `F4`, `F5`): search, category
      filters, sort (recent/A-Z/frequent/taught/learned), account bootstrap, and
      Wispr Flow import (`v1/data-imports`, SQLite reader, 5,000 cap, undo).
- [ ] **Shortcuts authoring polish** (`G3`, `G4`): search/sort/load-more,
      duplicate/one-word/overlap warnings, live character counter.
- [ ] **Help, About, Report, and diagnostics** (`A6`, `M3`, `M5` to `M9`): How-to
      guide, help menu, Report a problem with log bundle and mail fallback,
      contact-email copy, About dialog with version, privacy, social, and updates,
      diagnostics export, and startup-failure reporting dialog.
- [ ] **Settings and accessibility polish** (`A12`, `I3`, `I4`, `N14`):
      settings search, compact back-stack, per-pane reset/confirm, reduced
      motion, autostart toggle, welcome replay, full keyboard/screen-reader row
      model.
- [ ] **Mic and permission diagnostics** (`I8`, `N7`): permission and availability
      probe, open-settings guidance, standalone test meter.
- [ ] **Pill and orb options** (`I6`, `N11`): Pixel or Pill look, wave speed and accent,
      haptics where available, paste-visibility box, multi-monitor refinements.
- [ ] **Single instance, URL protocol, and autostart** (`A15`, `N12`): `kivi://`
      callback handler, GUI single-instance gate, launch-at-login files.
- [ ] **Protocol and transport polish** (`SHADOW_PROTOCOL_DIFF`): auth realm and config
      overrides (`KIVI_AUTH_REALM`, `auth-override.txt`), `kivi://callback`
      relay fallback, campaign service, expiry clock-skew/retry margins,
      deterministic JSON encoding, route-specific timeout and retry classes,
      dynamic client version headers, idle-timeout wire behavior, final
      observation fields (`usage`, `latency`, `server_durable`, `runtime_pack`,
      and more), pending cap 300 versus 600, intermediate final timeout budgets
      and backoff, full decoder `metadata`, `formatting_meta`, and interrupt
      fields, and analytics and telemetry fields.
- [ ] **Local storage and sync leftovers** (`K9`, `K10`, `L1`, `C9`): server history
      sync, revisions, epoch, and tombstones, `.kaud`, index, and owed-file
      retained-audio format if exact Windows store compatibility is needed,
      encrypted retained-audio payloads, installation ID, and expanded orphan
      temp, log, and settings-backup sweeps.
- [ ] **Offline queue and network diagnostics** (`N15`): explicit offline state,
      queued-take UX, proxy settings, and connectivity banner integrated with
      the new reconnect/late-final states.

## Linux-native and out-of-scope notes

- Windows DPAPI, WinRT paste injection, WPF tray, UIA, and Windows notification
  equivalents are intentionally replaced by Secret Service or keyring, `wl-copy`,
  `wl-paste`, `wtype`, LayerShellQt, AT-SPI2, and QtDBus. Rich clipboard restore
  currently restores the richest captured format (`image/*` > `text/html` >
  plain text) because `wl-copy` exposes one MIME type per publication. Full
  simultaneous multi-MIME reintroduction would need a clipboard-manager
  protocol.
- Windows `RetainedAudioStore` `.kaud` encrypted records are represented here by
  validated canonical WAV and JSON files with owner and date metadata and
  0700/0600 permissions. Exact `.kaud` byte compatibility is only needed if files
  are exchanged with Windows.
- No Windows VM is available in this environment, so live Windows behavior was
  not rechecked. All parity claims use decompiled code and specification evidence
  plus Linux tests and live Linux checks.
