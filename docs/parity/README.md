# Windows Kivi parity archive

These reports compare the Linux rebuild against the official Windows Kivi app.

## Provenance

- Windows binaries were decompiled with **ILSpyCmd 11.3** (managed source/XAML) and **REA 7.2.0** (assembly identity/features, embedded BAML, and resource evidence).
- No Windows binary was executed; all behavioral findings come from decompiled code, XAML/BAML, and resource inspection.
- The decompiled source, extracted resources, and REA evidence live under `/tmp/kivi-full/` (`app/`, `core/`, `resources/`, `rea/`). They are working evidence and intentionally stay out of the repository.
- Indexes and comparison reports are checked in here:
  - `MASTER_INDEX.md` — complete layout, counts, surfaces, endpoints, and tooling paths.
  - `SHADOW_FEATURE_MATRIX.md` — 149 evidence-backed feature rows across UI, services, data planes, and platform integrations.
  - `SHADOW_PROTOCOL_DIFF.md` — protocol, wire, REST, persistence, and resilience comparison.

## Snapshot summary

At audit time the feature matrix recorded **40 implemented, 46 partial, 49 missing, 14 different-by-design**, with 4 P0 and 11 P1 findings. The largest user-visible gaps:

1. Failed-take retention and Retry / Retry all (module exists, not wired).
2. In-flight connection-loss recovery, WebSocket liveness, and late-final recovery.
3. Account-scoped local data cleanup and complete local privacy purge.
4. Full Hey Kivi editing flow, clipboard preservation/target safety, and auth tenant scope.
5. Settings Shortcuts/Plan/Mic-test panes, history sync, onboarding, Help/Report/tray.

Linux-native differences (Qt Quick UI, Hyprland hotkeys, PipeWire/`parec`, `wl-clipboard`/`wtype`, AT-SPI2, pacman packaging) are called out separately in the reports and are not defects by themselves.

After the reports were written, the rebuild gained account-boundary history purge with SQLite secure delete, clipboard purge on completed deletion, and multi-category dictionary preservation.
