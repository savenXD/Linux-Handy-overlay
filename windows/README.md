# Eclipse Java for Windows

Eclipse Java is a floating companion window shaped like a phone (nominal 360x640 pixels,
fitted to the monitor work area) that stays above ordinary desktop and borderless-fullscreen
windows without activating itself. It contains the offline Python Lab, ChatGPT with persistent login sessions,
the offline Local Model (LM) Page with bundled llama.cpp, Snap capture, experimental selected-text copy/paste,
and input routing that preserves focus in the underlying app. Home is a compact error-page interface: double-click
**recovery** to open ChatGPT. Four faint footer dots run Back, Home, Reset and Snap.
In **coi-ov (2.1.3)**, double-click **404** to open the offline COI question search. Enter words
from the question or its choices to see matching questions and answers.

The Windows release is a native C++17 implementation using Win32 and Microsoft Edge WebView2.
Windows shortcuts use Alt, matching Linux. Version 1.7.0 adds the offline Local Model (LM) Page with bundled llama.cpp,
multi-root model discovery (Ollama directories, pen drives / USB media), native file browsing, dynamic RAM estimation,
long-code composer enhancements, and supervisor PID tracking.
See [release notes](v1.7.0.md), [keyboard resilience](KEYBOARD_RESILIENCE.md) and
[PARITY.md](PARITY.md) for evidence and limits.

[Download the latest Windows installer](https://github.com/savenXD/Linux-Handy-overlay/releases/latest/download/eclipse-java-setup.exe).

**Known screenshot issue (2026-11-13):** the user reports that v1.3.0's proposed
capture solutions still do not capture Deepak's protected focus/Pomodoro app.
The issue remains open. An affinity precheck can stop capture before a backend
runs; changing that behavior has been proposed, not implemented. See the
[investigation record](SCREENSHOT_INVESTIGATION.md) before continuing this work.

## Windows documentation map

See the [Windows tool removal review](REMOVAL_REVIEW.md) for current scope, preservation checks and validation limits.

Moving from the Linux investigation to a Windows machine? Read
[WINDOWS_AGENT_HANDOFF.md](../WINDOWS_AGENT_HANDOFF.md) first. It identifies the
current CodeTantra target, preserved evidence, remaining task and native test plan.

| Document | Purpose |
| --- | --- |
| [This README](README.md) | Install, configure, operate and run general acceptance checks |
| [Screenshot behavior and tests](SCREENSHOTS.md) | Current capture pipeline, shortcuts, files, diagnostics and native commands |
| [Screenshot investigation](SCREENSHOT_INVESTIGATION.md) | Full continuation context: attempts, negative user results, confirmed code limitation, research, tooling and next work |
| [CodeTantra SEA findings](docs/codetantra-sea/README.md) | Target-specific recovered implementation, Windows affinity log and evidence provenance |
| [Windows 11 capture review](CAPTURE_REVIEW_WINDOWS11.md) | Possible protection mechanisms and capture limits, distinguished from confirmed target findings |
| [Parity and verification](PARITY.md) | Evidence and outstanding acceptance by feature |
| [UIAccess](UIACCESS.md) | Optional signed build for elevated-app interaction; not a general screenshot-protection bypass |
| [Windows interference audit](OVERLAY_INTERFERENCE_AUDIT.md) | Electron and native interference, implemented repairs, remedies and hard limits |
| [Keyboard conflicts and recovery](KEYBOARD_RESILIENCE.md) | Hook failure analysis, fallback controls, diagnostics and native acceptance |
| [v1.7.0 notes](v1.7.0.md) | Current release changes, local model runtime, pen drive discovery and validation |
| [Download frontend](../frontend/README.md) | Stable installer URL, release asset naming and download-gate checks |

Earlier `v*.md` files and [phase handoff reports](../antigravity/00_START_HERE.md)
are historical records. Use the current investigation and parity documents for
today's screenshot status; do not infer acceptance from an older phase completion.

---

## System Requirements

- **Operating System:** Windows 10 (version 2004 / build 19041 or later) or Windows 11 (64-bit x64).
- **Runtime:** Microsoft Edge WebView2 Evergreen Runtime (pre-installed on Windows 11 and recent Windows 10; automatically detected and installed by the setup installer if missing).
- **Privileges:** Standard user privileges (no Administrator rights required for normal installation and operation).

The screenshot investigation and temporary capture experiments target **Windows
11 x64 only**. The broader installer minimum above is retained for the existing
port; it does not certify screenshot behavior on every Windows 10/11 build.

---

## Installation & Setup

### Option 1: Graphical Setup Installer (Recommended)
Download and run `eclipse-java-setup.exe`:
- Installs per-user to `%LOCALAPPDATA%\Programs\Eclipse Java` (no UAC prompt required).
- Creates an **Eclipse Java** Start menu shortcut.
- Automatically detects and bootstraps the WebView2 runtime if missing.
- Option to autostart Eclipse Java on user sign-in (`HKCU\Software\Microsoft\Windows\CurrentVersion\Run`).
- Option to add `eclipse-java-cli` to the user's `PATH`.

### Option 2: PowerShell Developer Install
From a PowerShell terminal in the repository root:
```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File windows/installer/install.ps1
```

### Option 3: Portable / Developer Build
```powershell
cmake -S windows -B windows/build -A x64
cmake --build windows/build --config Release
ctest --test-dir windows/build -C Release --output-on-failure
```
Executables are placed in `windows/build/Release/`:
- `system-updater-cli.exe`: Command-line interface and background launcher.
- `system-updater.exe`: Windowless overlay executable (runs silently in the background or supervised).
Keep `system-updater-cli.exe`, `system-updater.exe`, `WebView2Loader.dll`, and the `ui/` folder together in the same directory.

---

## Quick Start & Usage

```powershell
system-updater-cli                  # Launch and show the overlay (or bring to front if already running)
system-updater-cli show             # Ensure overlay is visible
system-updater-cli hide             # Hide the overlay
system-updater-cli toggle           # Toggle visibility
system-updater-cli status           # Query current state (mode, visibility, target, grab)
system-updater-cli --app chatgpt    # Switch to ChatGPT view
system-updater-cli snap             # Capture screenshot (excluding overlay) to clipboard and disk
system-updater-cli snap-wgc         # Temporary Windows 11 WGC monitor experiment
system-updater-cli snap-wgc-window  # Temporary Windows 11 WGC foreground-window experiment
system-updater-cli kill             # Terminate running background overlay and supervisor
system-updater-cli update           # Check GitHub for a newer version; verifies the download's SHA-256, then runs setup
```

---

See [GOD_COPY.md](GOD_COPY.md) for the experimental selection reader, retained paste, limitations, and native Windows acceptance checklist. CodeTantra support remains unverified.

## Global Keyboard Shortcuts

**Shortcuts use Alt on both Windows and Linux; Shift+letter types capitals normally.**
Most global shortcuts use **Alt + key**; experimental god-copy uses **Ctrl + Left Alt + C/V**. The focused application does not lose focus. Hook-handled shortcuts are swallowed;
raw fallback shortcuts may also reach the underlying app.

While the overlay is **hidden**, Ctrl+Alt+C/V, Alt+X, Alt+P, Alt+O, Alt+Shift+O, Alt+K and Alt+Shift+K belong to System Updater. The window-layout shortcuts
(Alt+G/A/S/F/D/M/C/T and Alt+Left/Right) then reach your applications normally, so for example Alt+Left keeps navigating back in your app.
Alt+M remains active to release an existing hidden typing session.

| Shortcut | Action | Configurable Key | Default |
| --- | --- | --- | --- |
| **Alt+X** | Toggle overlay visibility (Show / Hide) | `toggle_key` | `x` |
| **Alt+G** | Toggle Ghost Mode (click-through transparency) | `ghost_key` | `g` |
| **Alt+A** | Decrease overlay opacity by 10% (minimum 20%) | *fixed* | `a` |
| **Alt+S** | Increase overlay opacity by 10% (maximum 100%) | *fixed* | `s` |
| **Alt+F** | Toggle Fullscreen mode | *fixed* | `f` |
| **Alt+D** | Reset to default size (360x640) and corner position | *fixed* | `d` |
| **Alt+P** | Snap screenshot of the screen you are working on (clipboard, and `%LOCALAPPDATA%\system-updater\snaps`) | `snap_key` | `p` |
| **Alt+O** | **Temporary Windows 11 experiment:** WGC-only screenshot; Windows may display a capture border. Clipboard and `%LOCALAPPDATA%\system-updater\snaps-wgc` | *fixed, temporary* | `o` |
| **Alt+Shift+O** | **Temporary Windows 11 experiment:** direct foreground-window WGC capture; clipboard and `%LOCALAPPDATA%\system-updater\snaps-wgc-window` | *fixed, temporary* | `Alt+Shift+o` |
| **Alt+M** | Toggle typing target: normal app ⇄ overlay (exclusive or shared) | `mode_key` | `m` |
| **Ctrl+Alt+C** | God-copy: independently read selected text, retain it, and attempt clipboard publication | *fixed, experimental* | `Ctrl+Alt+c` |
| **Ctrl+Alt+V** | God-paste: send retained text without Ctrl+V; target acceptance must be checked | *fixed, experimental* | `Ctrl+Alt+v` |
| **Alt+C** | Toggle minimal camouflage; press again to restore the previous Light/Dark mode | *fixed* | `c` |
| **Alt+T** | Switch Light/Dark (black/white text), preserving camouflage on/off | *fixed* | `t` |
| **Alt+Left Arrow** | Instantly dock bottom-left and save the corner for future launches | *fixed* | Left Arrow |
| **Alt+Right Arrow** | Instantly dock bottom-right and save the corner for future launches | *fixed* | Right Arrow |
| **Alt+K** | **Lock**: hide the overlay and disable every other System Updater shortcut. No confirmation. | *fixed* | `k` |
| **Alt+K+X** | **Unlock** (hold Alt and K, then X, or X then K): shortcuts work again and the overlay reappears | *fixed* | `k`+`x` |
| **Alt+Shift+K** | **Kill switch**: on-screen prompt; **Enter** confirms; **Esc**, any other key, or 15 s of no answer cancels. While hidden the prompt is invisible and expires after 5 s | *fixed* | `k` |

Screenshots use GPU desktop duplication with a GDI compatibility fallback. Entirely black captures,
protected content and inaccessible desktops produce an error instead of publishing a black image.
Clipboard and disk failures are reported separately. See [screenshot reliability and native tests](SCREENSHOTS.md).

Alt+O runs **Windows Graphics Capture only**, without falling back to DXGI/GDI. It works while System Updater
is hidden and is disabled by Alt+K. Normal Alt+P and the camera button keep their existing behavior.
The O key is reserved for this experiment even if a configured shortcut also uses O. CLI equivalent:
`system-updater-cli snap-wgc`. The latest experimental file is `%LOCALAPPDATA%\system-updater\latest_snap_wgc.png`.
Alt+Shift+O selects the external foreground window when pressed and uses its actual WGC dimensions.
Its CLI equivalent is `system-updater-cli snap-wgc-window`, with latest image `latest_snap_wgc_window.png`.
WGC chooses the target display's GPU where available and rebuilds the capture session once after device loss.
Both experimental modes still contain the foreground-affinity early exit. Their
failure alone does not show that WGC returned black pixels. The proposed raw-frame
diagnostic mode and researched in-process protection reset are not in this release.

### Kill switch (Alt+Shift+K)
On **Enter**, System Updater quits and a detached native cleanup (a copy of `system-updater.exe` run from `%TEMP%` with `--purge`;
no PowerShell, so it also works where scripts are blocked) removes:
all System Updater processes (including the supervisor and WebView2 helpers), the autostart Run entries, Startup-folder,
Start Menu and Desktop shortcuts, the user PATH entry, the installer's uninstall registry entry, the install folder,
`%LOCALAPPDATA%\system-updater` (logins, logs, snaps), `%APPDATA%\system-updater` (settings), `Pictures\system-updater` (snaps from older
versions) and leftover `system-updater*` files in `%TEMP%`. Windows' own records of programs that ran are not affected. It cannot be undone; reinstall by downloading the setup again.
For portable/developer builds outside `%LOCALAPPDATA%\Programs\System Updater` only System Updater's own files are deleted, never the whole folder.
Lock state is not saved: restarting System Updater starts unlocked.

---

## Typing target

If shortcuts stop responding while mouse controls still work, use the System Updater
notification-area icon: **left-click** shows/hides; **right-click** releases typing,
retries keyboard hooks and shows the controls. It respects Alt+K lock. This Shell
icon may be visible in recordings. System Updater also reserves show/hide with Windows and
checks for missed keyboard delivery. `system-updater-cli status` reports `KEYBOARD`,
`RAW_MONITOR` and `TOGGLE_FALLBACK`; missed hook input retains the selected field and switches to shared typing.
The first missed key is forwarded through raw input; the amber dot means both apps
may receive typing. Use `system-updater-cli --mode shared` to select this directly. See [the implementation and limits](KEYBOARD_RESILIENCE.md).

Typing always starts in your normal app. Press **Alt+M** to route keystrokes to the visible overlay; its status ball glows green for exclusive input and amber
for shared fallback. If the hook misses a key, raw input keeps typing available
in the selected field while the normal app may receive the same keys. Press **Alt+M** again to return to normal typing (gray ball). Clicking the ball performs the same toggle. `system-updater-cli --mode shared` explicitly enables typing in both apps.

Windows foreground focus stays in the original app. ChatGPT's selected editor, or its composer if no editor is selected, receives DOM focus inside the existing non-activating view. Top-document sign-in fields are supported as well; active iframe or shadow-root editors pause binding. The indicator is visible in all appearances, including Camouflage, and the window dimensions do not change. Alt+X preserves the typing session while hidden, with no session idle timeout. Individual queued events still expire after two seconds. Outside clicks (including through the hidden overlay), Alt+M, lock, reset and sleep release routing. Hidden or locked overlays cannot start a new capture. Enabling ghost mode sets opacity to 50%; opacity shortcuts remain available. `system-updater-cli --mode normal` / `system-updater-cli --mode overlay` set the target; `system-updater-cli --mode` toggles it. Old `default_key_mode` settings are ignored.

Each keyboard collector has its own 4096-event queue, so a paused hook collector
does not stop raw collection, and vice versa. Correlated browser input has a separate
4096-event queue and a two-second age limit. Typing release/reselection, navigation,
controller changes and detected editor changes discard old work. Browser delivery
checks its editor binding and completes one event before rebinding. No focus-taking
fallback is used. `system-updater-cli status` reports `RAW_WORKER`, `INPUT_PENDING` and
`INPUT_DROPPED`; counters describe routing, not proof that a page inserted text.

The UI owns a separate registered Alt+X fallback and monitors both workers.
Confirmed exited workers restart independently; a live stalled thread is never
replaced concurrently. Windows can still restrict registered chords and desktop
access. Lock/UAC support would require a separate supported accessibility design;
administrator privileges alone do not make the current browser window universal.
See [the interference audit](OVERLAY_INTERFERENCE_AUDIT.md) and [UIAccess](UIACCESS.md).

## Mouse Controls

### Capture exclusion (enabled by default)

System Updater requests exclusion of its own window from compatible Windows screen-capture
tools with `WDA_EXCLUDEFROMCAPTURE`. This is enabled by default, with no hotkey.
It is not a guarantee against every recorder, direct rendering capture or external
capture path. To turn it off, set `hide_from_capture = false` under `[Privacy]` in `config.ini`.
Needs Windows 10 2004+. It does not hide your other windows or a physical camera.

Windows can only exclude windows that System Updater itself owns. Menus, tooltips, prompts and dialogs that the
embedded ChatGPT runtime (WebView2) would draw belong to a separate Microsoft process and would be visible to
recorders, so System Updater turns them off: no right-click menu, DevTools, browser shortcut keys (find, print),
autofill or password-save bubbles, site permission prompts (they are denied; ChatGPT may read the
clipboard), alert/confirm dialogs (dismissed), download bubble (files still go to Downloads) or `title`
tooltips. Still visible to recorders: native `<select>` dropdown lists on websites, and the Windows file
picker (ChatGPT "Attach file"). Paste an image or Snap (Alt+P) instead of attaching.

### Appearance: Dark, Light and Camouflage

Click the **Dark / Light / Camo** button at the top left to cycle appearances. The choice is saved
in `%APPDATA%\system-updater\config.ini` under `[Appearance]`: `mode = 0` (Dark), `1` (Light),
`2` (transparent with black text, the default), or `3` (transparent with white text).
This applies to the home screen, controls, and ChatGPT inside System Updater. It does not change
the theme of standalone applications outside System Updater.

Light uses white surfaces and dark text. Camouflage removes the background, showing the window
underneath with text and icons on top. **Alt+T** changes black text to white text and back while keeping
the background transparent. Windows color-key transparency removes the Light or Dark canvas.
White pixels in images (black-text mode), or black pixels (white-text mode), also become transparent.
Background pixels pass mouse clicks through; click the visible message placeholder to type, or use
Alt+C to restore normal controls. It does not sample, capture, save, or upload the screen.

In Camouflage, System Updater hides its border, header, footer, labels and window controls. Home
keeps only clickable app icons. ChatGPT uses a transparent background with black or white conversation text and
a message field; its sidebar, header, footer, avatars and message action buttons are hidden.
The message field and send action remain usable. **Alt+C** switches Camouflage on and off, restoring
the selected Light or Dark appearance with all controls. The normal lock (Alt+K) disables both Alt+C and Alt+T.

ChatGPT receives local appearance overrides, including on navigation.
These overrides do not change your account's saved appearance preference. Changes to ChatGPT's page
structure may require updating the style integration. ChatGPT receives the runtime's light/dark preference. The transparent appearance is applied to System Updater and its ChatGPT view.

Validation: `theme_logic_test` checks text contrast over 4,096 sampled RGB colors;
`theme_runtime_test` uses an isolated WebView2 profile and a local ChatGPT-style fixture to check palette
application, the appearance button, persistence, page theme changes, reloads, and desktop pixels against
two changing underlay colors. It also verifies that Light mode restores an opaque background. Run native acceptance
tests on an interactive Windows desktop with separate `APPDATA` and `LOCALAPPDATA` test folders.

- **Top Drag Handle:** Click and drag to move the overlay anywhere on screen.
- **Double-Click Drag Handle:** Maximise height (expands overlay from screen top to bottom margin); double-click again to restore previous dimensions.
- **Edges & Corners:** Click and drag any outer edge or corner to resize (minimum size: 260x180 px).
- **Top Buttons:**
  - `▢`: Fullscreen toggle.
  - `✕`: Hide overlay (does not quit the application).
- **Status Pills:** Click the mode or ghost dot at the bottom-right of the card to cycle key mode or toggle click-through.

---

## Configuration

Configuration is stored in INI format at:
`%APPDATA%\system-updater\config.ini`

If no file exists, System Updater automatically generates one with defaults:
```ini
[General]
width = 360
height = 640
margin = 12
corner = bottom-left        # bottom-left, bottom-right, top-left, top-right
monitor = primary          # primary or monitor index (0, 1, ...)
opacity = 1.0              # 0.1 to 1.0
start_visible = false

[Hotkeys]
toggle_key = x
mode_key = m
ghost_key = g
snap_key = p
shield_clipboard_keys = true

[Snap]
snap_scope = monitor       # monitor (active) or all (virtual desktop)
snap_delay_ms = 80
snap_save = true
snap_keep_count = 20
```

To reload configuration changes without restarting:
```powershell
system-updater-cli --reload-config
```

---

## Uninstallation & Purge

### Via Windows Settings
Go to **Settings → Apps → Installed apps**, select **System Updater**, and click **Uninstall**.
- Standard uninstall removes the application and autostart entries while preserving your settings, logins, and screenshot history in `%APPDATA%\system-updater`.
- Check the **"Also delete my settings, logins and saved screenshots index (purge)"** checkbox to completely delete all local configuration and session state.

### Via Developer Script
```powershell
# Standard uninstall
powershell -NoProfile -ExecutionPolicy Bypass -File windows/installer/uninstall.ps1

# Full purge
powershell -NoProfile -ExecutionPolicy Bypass -File windows/installer/uninstall.ps1 -Purge
```

---

## Capabilities & Limitations on Windows

### What System Updater CAN do on Windows:
- **Stay on top:** Uses a guarded topmost watcher for borderless-fullscreen apps and other topmost windows. Test your games on Windows; exclusive fullscreen is unsupported.
- **Focus preservation:** Uses non-activating windows and restores external focus if a child view activates. Native WebView2 interactions still need Windows verification.
- **Clean screenshot captures:** Uses Windows Display Affinity (`WDA_EXCLUDEFROMCAPTURE`) so screenshots captured via Alt+P or `--snap` do not contain the overlay window.
- **Crash supervision:** `system-updater.exe --supervise` (used by autostart, the Start Menu shortcut and setup) restarts the overlay after an unexpected fault: after 2 s, then backing off 4, 8 ... up to 60 s if it keeps failing, and it stops when a restart cannot help. Restarts come back hidden. History goes to `crash.log`; a fault also writes `crash-<timestamp>-<pid>.log` (exception, module offset, x64 registers) and a small `.dmp` minidump (newest 3 kept). WebView2 failures recover the same way, and a WebView2 runtime that fails to start is retried automatically.
- **Lightweight while hidden:** the system-wide mouse hook is removed, web views are throttled (ChatGPT can finish an answer) and the stay-on-top watcher stops.
- **Private logs:** `system-updater.log` records hosts, not full URLs, never other apps' window titles or typed text, and rotates at 2 MB while running.
- **DPI scaling:** Default phone dimensions scale with monitor DPI and fit within 75% of the usable screen height, preserving their aspect ratio. Home stays compact; expanded views honor the configured height. Corner positioning stays within the work area, above the taskbar. Fullscreen and manual resizing use the current monitor.
- **ChatGPT reliability:** UI, ChatGPT, and sign-in popups have separate native host windows so the UI cannot cover content after resizing or switching apps. Renderer failures recreate the affected view; WebView2 process failures recreate the environment with the same saved profile. ChatGPT and sign-in use the current WebView2 identity.

### What System Updater CANNOT bypass (Architectural & Security Limits):
- **Exclusive-Fullscreen DirectX/Vulkan Games:** Traditional exclusive-fullscreen applications seize direct hardware presentation buffers. Run games in **Borderless Windowed** mode to use overlays.
- **Elevated (Administrator) Windows without UIAccess:** Standard Windows User Interface Privilege Isolation (UIPI) forbids standard-user processes from injecting input into or staying above windows running as Administrator. (See [windows/UIACCESS.md](UIACCESS.md) for how to build and sign an optional UIAccess binary).
- **Secure System Desktops:** The Windows UAC consent prompt, the lock screen (`Ctrl+Alt+Del`), and credential manager screens run on isolated system desktops and cannot be overlaid.
- **Kernel-Level Anti-Cheat Systems:** Software utilizing kernel drivers (Vanguard, BattlEye, Easy Anti-Cheat) may monitor or block synthetic input used by retained paste.

---

## Troubleshooting

| Issue | Cause | Solution |
| --- | --- | --- |
| Overlay does not appear | Background mode or port conflict | Run `system-updater-cli show` or inspect live output with `system-updater-cli.exe --daemon` |
| `WebView2 unavailable` error in log | Microsoft Edge WebView2 runtime missing | Run the installer setup or download runtime from Microsoft: `https://go.microsoft.com/fwlink/p/?LinkId=2124703` |
| Text not typed into target app | Target app is running as Administrator | Run target as normal user or follow `windows/UIACCESS.md` to enable UIAccess build |
| Ghost mode clicks hitting overlay | Click-through disabled | Press **Alt+G** to enable transparent click-through mode |
| Deepak's focus app cannot be captured | Exact mechanism unknown; our foreground-affinity precheck may also stop capture before an API runs | Issue open. Preserve the exact error and matching `system-updater.log` entry; follow [the investigation record](SCREENSHOT_INVESTIGATION.md). No implemented bypass is available. |
| Latest screenshot appears unchanged after an error | Failed capture preserves the last successful file and clipboard | Check timestamp and logs; `latest_snap.png`, `latest_snap_wgc.png` and `latest_snap_wgc_window.png` are separate success indexes |
| Antivirus false positive warning | Unsigned executable heuristic | Releases are not code-signed. Check the download against `SHA256SUMS.txt` on the release page (`system-updater-cli update` does this automatically) |

---

## Automated verification

The v1.6.0 local x64 WebView2-enabled cross-build passed, along with 24 CTests and
89 runtime assertions on an isolated Wine/Xephyr desktop. Real Chromium tests cover
editor changes, rebinding, detached nodes, contenteditable/beforeinput and unbound
frames. Some host-connected Wine runs had intermittent external-editor failures;
one diagnostic run showed a held Alt state in the receiver. The full suite passed
on Xvfb-backed Xephyr. The observations remain documented in
[the audit](OVERLAY_INTERFERENCE_AUDIT.md). These checks do not certify
native WebView2 text insertion, physical layouts/IME, elevated apps or the unnamed
conflicting application.

Native WebView2 regression (run separately from CTest; opens a window and deliberately crashes only its own WebView2 processes):

```powershell
# Use an isolated profile so the test does not touch your normal sessions.
$env:LOCALAPPDATA = "$PWD\windows\build\acceptance-profile"
$env:APPDATA = $env:LOCALAPPDATA
New-Item -ItemType Directory -Force $env:LOCALAPPDATA | Out-Null
windows/build/Release/chat_runtime_test.exe
# Also load live ChatGPT and pause for visual inspection:
windows/build/Release/chat_runtime_test.exe --live
```

Run those commands in a dedicated PowerShell session. The test covers repeated app switching and hide/show, content bounds and native stacking, two renderer crashes, whole-runtime recovery, a rendered preview, and overlay-only typing into a local ChatGPT-style composer while an external editor retains OS focus. The live mode requires internet access; it does not sign in or submit prompts.

From Linux, with llvm-mingw, Wine, Xephyr, Python 3 and X11 tools installed:

```bash
windows/scripts/build-mingw.sh
xvfb-run -a windows/scripts/wine-smoke.sh  # isolated parent display; requires Xvfb
windows/scripts/wine-soak.sh             # full 30-minute run
```

`CRONQ_BIN_DIR=/absolute/build/path` selects a different build for the Wine scripts.
The soak uses actual process memory; Wine's zero handle count is reported as unavailable.
It never substitutes a fake baseline. Native Windows handle stability still needs checking.
CTest also runs a read-only Python audit of Windows configuration defaults when Python is available.
The cross-build fixture path uses Wine's Z: drive; a native Windows build uses native paths.

The installer was compiled with Inno Setup 6.7.3 and exercised in a disposable Wine prefix.
Runtime detection was seeded for that test; actual Evergreen installation is a Windows acceptance step.
See [the integration report](../antigravity/REPORT_INTEGRATION.md) for exact results.

## Windows acceptance checklist

Use an interactive Windows desktop as a standard user. The current screenshot
investigation requires Windows 11 x64; historical Windows 10 coverage of the
broader port is separate. These steps cover paths Wine cannot establish.

1. **Install and upgrade.** Run setup without elevation; verify the Start Menu shortcut and all four payloads
   (`system-updater-cli.exe`, `system-updater.exe`, `WebView2Loader.dll`, `ui/`). Upgrade while System Updater is running. Select/deselect
   autostart on an upgrade and verify the Run entry follows the selection. With WebView2 absent, verify
   Evergreen installation and useful fallback instructions if the download fails.
2. **Autostart and recovery.** Sign out/in: System Updater starts hidden; Alt+X shows it. Under `--supervise`, terminate
   the daemon and verify restart plus `crash.log`. `system-updater-cli kill` must stop it without a restart loop.
3. **Focus.** Keep Notepad focused while clicking all overlay controls, links, inputs, drag/resize borders,
   and an OAuth popup. Notepad retains OS focus. Repeat over a browser, IDE and borderless game.
4. **Hotkeys.** Exercise Alt+X/G/A/S/F/D/P/M, configurable letters, held-key repeats, and Alt+Shift / Ctrl+Left Alt chords.
   Verify fullscreen restores the previous rectangle and each chord runs once per physical press.
5. **Geometry and DPI.** Test all corners, taskbars on each edge, 100/150/200% scaling, mixed-DPI dragging,
   negative monitor coordinates, unplug/reconnect and an out-of-range monitor index (falls back to primary).
6. **ChatGPT navigation.** Switch between Home and ChatGPT, use Back and CLI reload, and verify the unavailable-runtime fallback.
7. **ChatGPT and OAuth.** Sign in using Google/Microsoft; complete internal popups, type in them, close them,
   navigate between providers, restart System Updater and verify the login persists. Check redirects against the allowlist.
8. **Typing target.** Keep Notepad and its editor focused. Press Alt+M: the top indicator glows green and letters, modifiers, editing keys and clipboard shortcuts go only to ChatGPT. Notepad keeps Windows foreground/input focus and receives no routed typing. Press Alt+M again: the indicator is gray and typing resumes in Notepad. Holding the shortcut must toggle once per press.
9. **Return to normal.** Clicking overlay controls alone must not enable routing. Hiding preserves the selected field and overlay-only typing without an idle timeout. Clicking outside, Alt+M, resetting, locking or sleeping returns to normal. Verify no stuck keys when toggling while a key is held. The indicator remains visible in Camouflage; other window controls stay hidden there.
10. **Clipboard shield.** Ctrl+A/C/X/V act on the overlay while routed. After a Snap, copy ordinary text:
    Ctrl+V must paste that text rather than an old screenshot. Test clipboard images from Paint and Snipping Tool.
11. **Screenshot.** Capture visible/hidden and solid/click-through overlays, primary/all screens, and rapid
    consecutive captures. The overlay is excluded and OS focus stays external. Paste into Paint and inspect
    both saved PNG and `latest_snap.png`. With default retention, 25 captures leave the newest 20 files.
    On Windows 11 also test Alt+O and Alt+Shift+O and their separate output indexes.
    Follow [SCREENSHOTS.md](SCREENSHOTS.md) for native GPU fixtures. For Deepak's app,
    follow the [open investigation](SCREENSHOT_INVESTIGATION.md#next-work-in-order);
    neither an explanatory restriction error nor an old PNG counts as a successful capture.
12. **God-copy/paste.** Run `god_copy_runtime_test.exe`; follow [GOD_COPY.md](GOD_COPY.md) for native selection and retained-paste acceptance.
13. **Available tools.** Home exposes ChatGPT with two inert reserved slots; no standalone browsing or automated typing controls are present. Alt+W reaches the underlying application.
14. **Configuration.** Verify appearance, corner, input and screenshot settings persist. Use `[ChatGPT] allowlist` for authentication/navigation hosts. Existing `[Browser] chatgpt_allowlist` is read only as a migration fallback; other obsolete feature settings are ignored.
15. **Privileges.** Normal build rejects an elevated target with a useful toast. If needed, build, sign and
    install the optional UIAccess variant following [UIACCESS.md](UIACCESS.md), then test elevated targets.
    Secure desktops and protected exclusive-fullscreen applications remain unsupported.
16. **Desktop recovery.** Sleep/resume, lock/unlock and restart Explorer. Hooks and topmost behavior recover;
    external focus remains external. Recheck input and snaps afterward.
17. **Stability.** Run the native app with WebView2 for 30 minutes of browsing, popups, writing and snaps.
    Inspect working set and handle/GDI counts in Process Explorer; repeatedly opening/closing views must
    not produce sustained growth. Inspect `%LOCALAPPDATA%\system-updater` logs and test log rotation.
18. **Uninstall.** Normal uninstall retains settings/logins, removes program files, shortcut, Run entry and
    PATH entry added by setup. Purge is unchecked initially; selecting it removes roaming/local System Updater data.
    Snaps in `%LOCALAPPDATA%\system-updater\snaps` are removed only by a purge. Reinstall and verify the retained profile.

### Error-screen shell

Home displays a 404-style error without ChatGPT branding. Double-click **page** in the title to open Python Lab: a bundled offline library containing all 20 solved notebooks, highlighted solution additions and native Copy cell / Copy solution controls. Original cell counts are retained, including the nine-cell game-theory problem. Double-click **recovery** in the message to open ChatGPT; a single click leaves the error screen in place. The header row and divider are removed. Keyboard and ghost dots share the footer at the bottom-right; the empty upper part of the footer moves the window. Use shortcuts for appearance, fullscreen and hiding. The footer shows four tiny low-contrast dots with large click areas, 2px markers near the bottom edge and no hover effects, preserving Back / Home / Reset / Snap in that order. Accessible names remain Previous / Overview / Reload / Report. Status messages are logged without notification bubbles. Reset retains the saved login.
