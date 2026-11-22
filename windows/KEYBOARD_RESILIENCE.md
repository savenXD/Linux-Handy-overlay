# Windows keyboard resilience and shared typing

## Current bindings

Windows shortcuts use **Shift** instead of Alt. Former Alt+Shift shortcuts use
**Ctrl+Shift**. The configured letters remain unchanged, so existing configs
migrate automatically:

| Chord | Action |
| --- | --- |
| Shift+X | Show/hide |
| Shift+M | Normal app / overlay typing |
| Shift+G | Ghost mode |
| Shift+A / Shift+S | Opacity |
| Shift+F / Shift+D | Fullscreen / default size |
| Shift+P / Shift+O | Snap / experimental monitor capture |
| Ctrl+Shift+O | Experimental foreground-window capture |
| Shift+C / Shift+T | Camouflage / tone |
| Shift+Left / Shift+Right | Dock |
| Ctrl+Shift+C / Ctrl+Shift+V | God-copy / God-paste |
| Shift+K / Shift+K+X | Lock / unlock |
| Ctrl+Shift+K | Destructive uninstall confirmation |

These letter combinations are reserved shortcuts when eligible. In particular,
Shift+X toggles visibility instead of typing a capital X. No Cronq shortcut now
requires Alt; real Alt input, AltGr and Windows' own Alt combinations retain their
normal meanings. Linux keeps its existing bindings.

## Failure analysis

The reported overlay remained clickable but stopped receiving shortcuts and
keyboard text when another app opened. The app was unidentified, so its exact
mechanism remains unverified. The source established a shared dependency: all
shortcuts and non-activating typing used one low-level keyboard hook.

Windows can silently remove a timed-out hook. Another hook can consume keys or
omit CallNextHookEx, preventing later hooks from seeing them. Our adversarial
fixture reproduced a further bug: a downstream hook could consume Shift after
Cronq observed it, leaving Windows' asynchronous state at “up”. Stale-state
cleanup then discarded the observed modifier. Observed modifier presses now
remain valid until release or a continuity boundary such as foreground change,
resume/unlock. A missed hook event does not invalidate modifier observations
while raw delivery remains continuous. The UI merges keyboard-hook and raw observations, including when only one path receives a modifier.

Sources: [hook ordering](https://learn.microsoft.com/en-us/windows/win32/winmsg/about-hooks),
[low-level callback and timeout](https://learn.microsoft.com/en-us/windows/win32/winmsg/lowlevelkeyboardproc).

## Input routing

Cronq prefers exclusive overlay typing: the hook suppresses keys from the normal
app and forwards them to the selected WebView field without activating Cronq.

The user explicitly authorized shared typing on 2026-11-22. A keyboard raw-input
sink now also supplies text and shortcuts. When it receives a transition that
has no corresponding hook observation, Cronq immediately retains the selected
field and switches to shared typing. It forwards the **first missed key**; there
is no wait for the health monitor's 200 ms diagnostic grace period. The normal
app may also receive those keys. Recovery remains shared until typing is released
and enabled again; hook recovery does not silently switch back to exclusive.

`cronq --mode shared` explicitly selects shared typing. `--mode overlay` selects
exclusive when the hook is available and shared when only raw input is available.
Shift+M/the typing control turns either overlay route off. Hiding retains typing;
outside clicks, lock, ghost mode, reset and sleep release it. Hidden/locked overlays
cannot begin a new typing session. Ctrl+A/C/X/V pass through to both apps in shared
mode while the overlay receives the chord; exclusive mode retains clipboard shielding.
The selected WebView field and external OS focus are preserved.

Hook and raw observations are correlated by virtual key, transition and system
event timestamp (with 8 ms tolerance). Each source observation is paired once;
repeats and rapid identical presses retain separate receipts. The 4096-entry
history expires after 2.5 seconds. Shortcut actions are also correlated with the
OS fallback so one Shift+X cannot toggle twice. This is bounded event correlation,
not a guarantee against arbitrary event loss, timestamp corruption, queue stalls
or extremely large synthetic input bursts. No typed content is logged.

The typing dot is green for exclusive routing and amber for shared routing. Its
accessible label names both destinations in shared mode. `GRAB=SHARED` and
`TYPING=SHARED` distinguish sharing from failure; `KEYBOARD=UNRESPONSIVE` may coexist
with working raw/shared typing. Actual browser text entry still depends on a live
WebView controller and editor.

Sources: [raw input](https://learn.microsoft.com/en-us/windows/win32/inputdev/about-raw-input),
[raw keyboard data](https://learn.microsoft.com/en-us/windows/win32/api/winuser/ns-winuser-rawkeyboard),
[registration ownership](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-registerrawinputdevices).

## Show/hide and recovery

Shift+X has three keyboard paths: the low-level hook, a UI-owned Windows-registered
MOD_SHIFT | MOD_NOREPEAT hotkey, and raw-input chord recognition.
Raw shortcut recognition works while hidden and does not depend on Windows'
asynchronous Shift state. Registration conflicts do not disable the raw path.
The temporary lock is enforced on every path, including raw unlock recognition.

A notification-area icon adds mouse recovery: left-click shows/hides, right-click
releases typing, retries hooks, disables ghost mode and shows controls. It respects
the lock and never activates the overlay. Explorer restart recreates it. The icon
and tooltip are Shell UI and may appear in recordings.

A 100 ms watchdog detects app changes and missed hook delivery; the 15 s refresh
remains a backstop. Automatic repairs share three attempts per ten seconds,
at least one second apart, to avoid a continuous hook-order fight. Shared input
continues during cooldown. Repairs preserve held-key ownership. Initial hook
installation failure keeps the UI and available fallback routes running; failure
to start the initial worker itself still aborts startup. The UI checks heartbeat
age every 200 ms and reports a stall after 1.5 seconds without progress. It
requests recovery, discards pre-recovery queued transitions, and preserves the
selected typing request using shared routing after a confirmed worker restart.
The independent raw collector audits registration ownership and flags once per second;
registration by another process does not steal this per-process sink.

Source: [RegisterHotKey](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-registerhotkey).

## Diagnostics and limits

`cronq status` includes KEYBOARD, RAW_MONITOR, TOGGLE_FALLBACK, TYPING, KEY_EVENTS
and RAW_KEY_EVENTS. It also reports INPUT_WORKER and actual native window flags
NATIVE_VISIBLE, MINIMIZED and ENABLED separately from intended VISIBLE. An active
typing request with neither transport available reports TYPING=UNAVAILABLE.
KEY_QUEUE_ERRORS counts failed keyboard/clipboard handoffs. Failure at collector
ingress passes that physical press externally. A later browser-queue failure
switches subsequent typing to shared routing; it cannot restore a press the hook
already intercepted. Repeat/release ownership remains consistent. The two key
counters count correlated non-modifier downs accepted by the owned delivery queue,
without storing their content. Acceptance does not prove rendered WebView text.
READY means no currently detected hook failure, not universal compatibility.

Raw input improves resilience to ordinary hook conflicts. It cannot guarantee
input from secure/UAC desktops, keyboard-driver filters or an input stack that
withholds both hook and raw events. A standard user-mode overlay cannot promise
that no software can restrict it. Signing/UIAccess is a separate deployment
choice for supported elevated-app interaction, not a universal override. The UI
independently monitors the input worker heartbeat. Its registered show/hide
fallback remains usable during an isolated worker stall, subject to OS hotkey
availability. A confirmed exited worker is restarted with a bounded budget; a
live stalled worker is never replaced while callbacks may still be in flight.
Raw input now runs on its own collector thread and remains available when only
the hook thread stalls. Browser text ultimately needs a responsive UI/controller.

## Validation

Validation on 2026-11-22: the WebView2-enabled x64 cross-build passed. Under Wine
on an isolated Xephyr desktop, all 24 CTest checks, all 22 adversarial keyboard
assertions and all 33 general runtime assertions passed. The latter includes
Shift+M releasing hidden typing. Three additional integration fixtures pass: seven
IPC/action ownership checks, seventeen worker/input failure checks and ten disposable-child
regression checks for window state, private messages and stalled clients. Actual WebView2 text entry was not executed in
Wine because that runtime was unavailable; the native browser fixture compiles.

The x64 llvm-mingw build enables WebView2. CTest includes the event correlation,
shared routing, repair budget, modifier and lock tests. The interactive
keyboard_runtime_test.exe requires an isolated unlocked daemon with default
Shift+X and raw input support. It installs temporary skipping/consuming hooks and
checks first-key fallback, shared input in the external editor, repeats, burst
correlation, hidden show/hide, recovery and lock-aware mouse notifications.
It never sends the destructive confirmation chord.

runtime_test.exe covers normal/exclusive routing, shortcuts and foreground focus.
chat_runtime_test.exe additionally checks actual WebView field text, first-key
shared fallback and no duplicate text after recovery. Native Windows execution
is required for those browser assertions; Wine without WebView2 cannot certify them.

Remaining native acceptance: physical keyboards and layouts, IME, multiple devices,
actual tray clicks and Explorer restart, shortcut registration conflict/reload,
both app launch orders, elevated apps, sleep/resume, lock/unlock and live OAuth.
The unidentified software remains unverified.

## Native window and command recovery

The restack watchdog now restores externally hidden, minimized or disabled
windows while the user's intended state is visible, at most once per 250 ms.
Intentional HIDE stops this repair. Repairs use no activation. IPC requests use
owned tokens, cancel queued commands after the UI timeout, and bound read/write
and reply-drain waits. Invalid IPC and hotkey-action tokens, replayed actions and unrequested private
quit wakeups are ignored. The hotkey mailbox is bounded and recipient-bound;
uninstall prompt/confirmation actions cannot be manufactured from a foreign
private hotkey message. Capture completion never waits for a running worker
on the UI thread.

See [the interference audit](OVERLAY_INTERFERENCE_AUDIT.md) for the capability
matrix, remaining engineering options, API references and regression fixtures.

## Buffered input without activation

Independent hook/raw queues retain up to 4096 observations per source. Correlated
input uses a 4096-event delivery queue with a two-second age limit and recipient
generations. Mode/editor/navigation/controller boundaries discard old work. A DOM
editor lease blocks stale input after focus or node changes; dispatch completion
serializes delivery before rebind. No Windows focus-taking fallback is present.
Binding currently supports editable fields in the top document. An active iframe or shadow-root editor pauses binding;
unbound frame guards reject injected keys rather than replaying them elsewhere.
RAW_WORKER, INPUT_PENDING and INPUT_DROPPED expose collector and queue status.
See the interference audit for architecture, API boundaries and native acceptance.
