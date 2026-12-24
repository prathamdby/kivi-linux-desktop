# Windows Kivi parity archive

These reports compare the Linux rebuild with the official Windows Kivi app.

## Provenance

- Windows binaries were decompiled with ILSpyCmd 11.3 for managed source and XAML and with REA 7.2.0 for assembly identity, features, embedded BAML, and resource evidence.
- No Windows binary was executed. All behavioral findings come from decompiled code, XAML, BAML, and resource inspection.
- The decompiled source, extracted resources, and REA evidence live under `/tmp/kivi-full/` in `app/`, `core/`, `resources/`, and `rea/`. They are working evidence and stay out of the repository.
- The repository includes these indexes and reports:
  - `MASTER_INDEX.md`: complete layout, counts, screens, endpoints, and tooling paths.
  - `SHADOW_FEATURE_MATRIX.md`: 149 feature rows with evidence across UI, services, data planes, and platform integrations.
  - `SHADOW_PROTOCOL_DIFF.md`: comparison of protocol, wire format, REST, persistence, and resilience.

## Snapshot summary

At audit time, the feature matrix recorded 40 implemented, 46 partial, 49 missing, and 14 different-by-design features, with 4 P0 and 11 P1 findings. The largest user-visible gaps:

1. Failed-take retention and retry actions. The module exists but is not wired.
2. In-flight connection-loss recovery, WebSocket liveness, and late-final recovery.
3. Account-scoped local data cleanup and a complete local privacy purge.
4. The full Hey Kivi editing flow, clipboard preservation and target safety, and auth tenant scope.
5. Settings Shortcuts, Plan, and Mic-test panes, history sync, onboarding, Help, Report, and tray.

Linux-native differences include Qt Quick UI, Hyprland hotkeys, PipeWire with `parec`, `wl-clipboard` with `wtype`, AT-SPI2, and pacman packaging. The reports document these differences and do not treat them as defects.

The rebuild later gained account-boundary history purge with SQLite secure delete, clipboard purge on completed deletion, and multi-category dictionary preservation.
