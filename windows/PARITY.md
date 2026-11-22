> Current Windows input update (2026-11-22): shortcuts now use Shift, or
> Ctrl+Shift for former Alt+Shift chords. Exclusive typing falls back to shared
> raw input while retaining the selected field. The amber indicator identifies
> sharing. See [keyboard resilience](KEYBOARD_RESILIENCE.md) for current behavior,
> evidence and native acceptance; older exclusive-only descriptions below are historical.

# Windows parity and verification

## v1.6.0 keyboard and overlay recovery — 2026-11-22

The x64 WebView2-enabled cross-build passes 24 CTests and 89 runtime assertions
under isolated Wine/Xephyr. Coverage includes competing hooks, shared input,
independent hook/raw worker suspension and restart, a 400 ms UI stall retaining
40 collected letters, typing-session cancellation, outside-click release during
a hook-worker stall, native window repair and bounded IPC/action ownership.
Real Chromium tests exercise the injected editor guard. Native WebView2 text entry
could not run locally because its Windows runtime is unavailable.

Some host-connected Wine runs missed external EDIT text; a diagnostic run recorded
a held Alt state in the receiver despite normal routing. The complete suite passed
on Xvfb-backed Xephyr. Native Windows
acceptance must include repeated release/reselection after competing hooks and
lock/unlock. Physical layouts/IME, elevated applications, protected desktops and
the unidentified conflicting application are not certified by these checks.
The release workflow separately runs MSVC build, CTest and installer regressions;
that CI is not an interactive WebView2 compatibility test.

See [v1.6.0 release notes](v1.6.0.md), [keyboard resilience](KEYBOARD_RESILIENCE.md)
and [the interference audit](OVERLAY_INTERFERENCE_AUDIT.md). Older results below
remain historical evidence for the features and versions they identify.

## Current screenshot status — 2026-11-13

**Deepak's protected focus-app capture remains OPEN: the user reports that the
implemented solutions did not work.** No target binary, per-backend logs or
controlled native reproduction has been supplied. Source review confirmed that
the foreground-affinity precheck can return before any backend runs; it has not
been changed. A raw diagnostic mode and target-specific bypass remain proposals.
See [the complete investigation](SCREENSHOT_INVESTIGATION.md) and
[current capture behavior](SCREENSHOTS.md).

Both v1.3.0 Windows CI runs passed MSVC build, CTest, installer regressions and
packaging. This supersedes the older MSVC status below, but does not establish
interactive Windows 11 GPU capture or success against the focus app.

## v1.1.1 capture protection — PENDING native verification

| Area | Evidence | Open |
| :--- | :--- | :--- |
| Overlay excluded from capture (`WDA_EXCLUDEFROMCAPTURE`) | Cross-compiles; config default unit-tested | Verify on real Windows with Zoom, Meet, OBS and `getDisplayMedia`: overlay absent, still visible locally |
| WebView2 popups/menus | Cannot be excluded (other process). Disabled instead: context menus, DevTools, accelerator keys, autofill/password bubbles, script dialogs, permission prompts, download bubble, `title` tooltips (page script + UI). The old 150 ms process-tree sweep was removed: cross-process `SetWindowDisplayAffinity` is refused | Confirm none of these appear; `<select>` lists and the file picker remain visible by design |
| Fail-closed on unsupported Windows | Code path only | Test on Windows 10 older than 2004 |

## v1.0.0 native Windows update — 2026-11-05

The following checks now have native Windows evidence in addition to the historical audit below:

- `theme_runtime_test`: WebView2 Light/Dark and transparent palettes, page-wrapper background removal,
  page reloads, configuration persistence, and visible black/white text over two changing desktop underlay colors.
- `lock_hotkey_runtime_test.ps1`: Shift+K hides and disables normal shortcuts, Shift+X cannot bypass the lock,
  and both key orders of Shift+K+X restore the overlay.
- `camouflage_hotkey_runtime_test.ps1`: Shift+C toggles camouflage; Shift+T changes text color without
  changing transparency; the temporary lock blocks both.
- `corner_hotkey_runtime_test.ps1`: Shift+Left/Right preserve size and bottom alignment, retain the selected
  corner through hide/show and configuration reload, and respect temporary locking. A separate installed-app
  restart check verified that the saved corner is restored.

These checks use an isolated local ChatGPT-style fixture for browser styling. They do not certify live
ChatGPT OAuth, every third-party page, games, IME/layout combinations, or all multi-monitor configurations.
The older per-feature statuses below remain the evidence baseline for features outside these checks.

The remaining rows below retain historical evidence from the integration audit of 2026-10-22; they must not be interpreted as fresh acceptance of the current refactor. It supersedes broad verification claims in the individual
phase reports. Windows retains shared behavior for the surviving features; its configuration defaults are now independently maintained, and native Windows acceptance
is still required before calling the port complete.

- **VERIFIED (Wine)** means the specific behavior was exercised under Wine. WebView2 was unavailable, so
  this does not establish real browser rendering, OAuth, clipboard permissions or browser focus behavior.
- **UNIT TESTED** means deterministic logic or a native API test passed. It does not establish all desktop integration.
- **UNVERIFIED (Windows)** maps to the numbered steps in [README.md](README.md#windows-acceptance-checklist).
- **DIFFERENT (intentional)** follows [the shared behavior specification](../shared/spec/behavior.md).

## Features and remaining acceptance

| Feature | Evidence | Status / Windows checklist |
| --- | --- | --- |
| Overlay creation, show/hide, compact/expanded geometry | Smoke: creation, visibility, clamping, app expansion | VERIFIED (Wine); native styling/focus: 3, 5 |
| Shift+X/G/F/D/M | SendInput through the actual low-level hook; state and geometry assertions | VERIFIED (Wine); external Alt menus and held chords: 4 |
| Shift+A/S opacity bounds and hotkey dedupe | Implemented; CLI opacity changes exercised | UNVERIFIED (Windows): 4 |
| Shift+P capture | DXGI primary + GDI fallback; padded rows/rotations unit-tested; real GDI pixels, black rejection, cancellation, daemon PNG/clipboard equality and clipboard contention VERIFIED (Wine) | Focus-app acceptance unsuccessful by user report; actual backend/error unconfirmed. Controlled native DXGI/protection checks PENDING; see SCREENSHOT_INVESTIGATION.md |
| Shift+O temporary WGC experiment | Separate WGC-only backend, shortcut and output folder; cross-build and unavailable-backend behavior exercised | No successful focus-app result; precheck can prevent WGC call. Controlled native frames PENDING; `capture_runtime_test --require-wgc` |
| Ctrl+Shift+O WGC window / GPU recovery | Foreground-window WGC item dimensions, monitor-associated GPU selection, one device-loss retry, explicit diagnostics | No successful focus-app result; native window pixels, hybrid GPUs and device-loss validation PENDING; `capture_runtime_test --require-wgc-window` |
| Normal / overlay-only typing | Shift+M selects the target; hook swallows overlay keys and preserves key-up ownership. Runtime fixture checks foreground/edit focus and delivery to the underlying app. | Cross-build + Wine checks; live WebView2 acceptance: 8–10 |
| Modifier snapshots, layout translation | Pure key table tests; captures modifier/scan/lock/repeat state at hook time | UNIT TESTED; native layouts, AltGr, IME: 8 |
| Clipboard shield and paste | Dispatch implemented; DIB24/32 conversion bounds and PNG codec tested | UNIT TESTED; real text/image paste and stale-image regression: 10 |
| Native WebView2 views and persistent profile | SDK compile check, lifecycle/source/ownership review; graceful missing-runtime fallback | UNVERIFIED (Windows): 6–9 |
| ChatGPT allowlist, history policy and script | ChatGPT pure tests; ChatGPT/Home switching and Back/Reset fallback checks | UNIT TESTED; actual page navigation/OAuth: 6, 7 |
| Popups | Uses the live popup controller as key target; closes stale requests/deferrals safely | UNVERIFIED (Windows): 7, 8 |
| Reset behavior | Home + Normal typing + Solid; releases routing and clears retained text | VERIFIED (Wine), matching owner's Linux choice |
| Toast layering | Windowed WebView content reserves room during the 2.2-second toast | UNVERIFIED (Windows): 3, 6 |
| Drag/resize and height maximize | Implemented; corner math covers taskbars and offset monitors | UNIT TESTED math; native interaction: 3, 5 |
| Invalid monitor index | Runtime falls back to actual primary monitor, not enumeration index zero | Source reviewed; UNVERIFIED (Windows): 5 |
| DPI movement | Preserves physical rectangle, updates control scale; Default Size uses current DPI | DIFFERENT (intentional); UNVERIFIED (Windows): 5 |
| Stay-on-top loop guard | Token bucket and watcher implemented; basic topmost operation in Wine | Games, competing topmost windows and rate limiting UNVERIFIED (Windows): 3, 17 |
| Resume/unlock / Explorer restart | Explicit hook reinstall and topmost recovery; lock/suspend release routing | UNVERIFIED (Windows): 16 |
| CLI and IPC | Smoke exercises status, geometry, visibility, size, opacity, modes, app state, Back, modal query, Reset and kill | VERIFIED (Wine) for those paths; browser actions require 6, 7 |
| Supervisor | Force-killed child restarts; clean kill stops supervision and restart history is written | VERIFIED (Wine); real sign-in behavior: 2 |
| Crash diagnostics | Deliberate child exception produces exception/module-offset/x64-register report and nonzero exit | VERIFIED (Wine) |
| Log rotation | Pure 64-bit size decision tests; startup rotation implementation reviewed | UNIT TESTED; native file behavior: 17 |
| Per-user installer | Inno 6.7.3 compile; isolated Wine install, running supervised upgrade, binary/version, Run/PATH, normal retention and interactive purge checks | VERIFIED (Wine); actual runtime download/sign-in/upgrade: 1, 2, 18 |
| Runtime bootstrap failure | Checks launch, exit code and post-install detection; gives fallback instructions | UNVERIFIED (Windows): 1 |
| Optional UIAccess | Both cross-build and embedded uiAccess manifest checked; retains UIAccess exe when supervised | Compiled; signing, secure installation and elevated targets UNVERIFIED (Windows): 15 |
| MSVC build | v1.3.0 main/release Windows CI passed native build, CTest, installer regressions and packaging | VERIFIED (CI); interactive desktop/focus-app acceptance remains separate; links in SCREENSHOT_INVESTIGATION.md |
| Stability | Full fixed-binary memory soak and smoke logs recorded in integration report | Wine has no usable handle counter; native WebView2/handle/GDI soak: 17 |

## Configuration keys (`config.ini`)

Verified by automated parity test: `windows/tests/parity_config_test.cpp`.

| Section | Key Name | Linux Default | Windows Default | Permitted Range | Parity Status |
| --- | --- | --- | --- | --- | --- |
| `[General]` | `width` | 360 | 360 | 200..3840 | **UNIT TESTED** |
| `[General]` | `height` | 640 | 640 | 300..2160 | **UNIT TESTED** |
| `[General]` | `margin` | 12 | 12 | 0..500 | **UNIT TESTED** |
| `[General]` | `corner` | `bottom-left` | `bottom-left` | 4 corners | **UNIT TESTED** |
| `[General]` | `monitor` | `primary` | `primary` | `primary`, index | **UNIT TESTED** |
| `[General]` | `opacity` | 1.0 | 1.0 | 0.1..1.0 | **UNIT TESTED** |
| `[General]` | `start_visible` | false | false | boolean | **UNIT TESTED** |
| `[ChatGPT]` | `allowlist` | 18 domains | 18 domains | Comma-separated | **UNIT TESTED** |
| `[Hotkeys]` | `toggle_key` | `x` | `x` | char | **UNIT TESTED** |
| `[Hotkeys]` | `mode_key` | `m` | `m` | char | **UNIT TESTED** |
| `[Hotkeys]` | `ghost_key` | `g` | `g` | char | **UNIT TESTED** |
| `[Hotkeys]` | `snap_key` | `p` | `p` | char | **UNIT TESTED** |
| `[Hotkeys]` | `shield_clipboard_keys` | true | true | boolean | **UNIT TESTED** |
| `[Snap]` | `snap_scope` | `monitor` | `monitor` | `monitor`, `all` | **UNIT TESTED** |
| `[Snap]` | `snap_delay_ms` | 80 | 80 | 60..5000 | **UNIT TESTED** |
| `[Snap]` | `snap_save` | true | true | boolean | **UNIT TESTED** |
| `[Snap]` | `snap_keep_count` | 20 | 20 | 1..500 | **UNIT TESTED** |

---

## Toasts and diagnostics

Snap uses camera/snapping/checkmark/failure states and reports actual capture, save and clipboard publication outcomes separately.

## Automated results

See [REPORT_INTEGRATION.md](../antigravity/REPORT_INTEGRATION.md) for exact build/test counts, soak measurements,
installer checks and limitations. Historical phase reports remain as implementation history, not current proof.
Linux source, build, tests, scripts and assets were not edited during this integration review.
