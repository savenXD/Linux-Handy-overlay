# Windows overlay interference audit

Cronq now repairs the concrete IPC, native-window and keyboard-worker failures
identified in this audit. Shift shortcuts and shared typing fallback remain
available without activating the overlay. A Windows application with native helpers can exercise the same
Win32 capabilities as other desktop software; Electron alone does not define a
security boundary. A sandboxed renderer has fewer capabilities than an Electron
main process with native modules. [Electron native modules](https://www.electronjs.org/docs/latest/tutorial/using-native-node-modules)

This covers interference mechanisms and supported mitigations. It does not
identify the unnamed application that caused the original failure. An ordinary
overlay cannot guarantee keyboard access or visibility against every Windows
program, driver, protected desktop or process suspension.

## Implemented repairs

| Failure | Repair | Practical limit |
| --- | --- | --- |
| Foreign `WM_CRONQ_IPC` values were dereferenced as pointers | Messages carry tokens into a bounded, locked registry of owned requests. Unknown, expired and replayed tokens are ignored. Pending commands are cancelled after the UI timeout. | Same-account clients can still use the documented command pipe. Tokens protect memory ownership, not caller identity. |
| A client could stop reading and hold `FlushFileBuffers` forever | A separate drain watchdog disconnects the client after two seconds and cancels synchronous I/O. Read and write phases have absolute two-second deadlines, so dribbling bytes cannot extend them indefinitely. | Requests are served serially. Repeated clients can still consume capacity; there is no same-account hostile-process isolation. |
| Intended visibility stayed true after external hide, minimize or disable | The restack watchdog reconciles native visibility, minimization and enabled state, at most once per 250 ms, without activation. Intentional HIDE stops recovery. Minimized sizes are excluded from WebView resizing. | Another process can repeatedly change the window. Recovery is bounded; it cannot enforce permanent ownership against an unrestricted competitor. |
| Raw-input availability was only checked at startup | The input worker audits the keyboard registration once per second, including target and flags, and reclaims its sink when replaced. | Ownership is **per process**. A separate app registering raw input does not steal Cronq's registration. Reclaiming is for conflicting components inside Cronq. |
| The worker's timer could not detect its own stall | A UI timer checks the worker heartbeat independently. The registered show/hide hotkey now belongs to the UI. Stalled input is reported unavailable; cancellable I/O gets a recovery request. An exited worker is restarted with a budget of three attempts per ten seconds. | A live suspended or deadlocked worker is never replaced concurrently. Raw input now has a separate collector. A hook-worker stall leaves raw collection running; both paths ultimately need the UI/browser to process text. Show/hide needs an available OS chord and responsive UI. |
| A failed collector handoff still swallowed the physical key | An ingress failure selects shared routing and passes that physical press to Windows, preserving its repeat/release ownership. A failed wakeup retains owned observations for the UI timer to drain. `KEY_QUEUE_ERRORS` counts handoff failures. | A later browser-queue failure switches subsequent input to shared routing but cannot restore an already intercepted press. An exclusive release whose press was suppressed stays suppressed externally; previously suppressed modifiers are not retroactively injected. |
| Queued input could replay toggles after worker recovery | Recovery advances an event-time boundary, clears remembered input state and discards older hook/raw/fallback transitions. The selected typing request resumes shared after a worker restart. | Keys withheld during a stall cannot be reconstructed. |
| Forged private hotkey, quit and capture-completion wakeups could disrupt control | Compatibility hotkey messages use a bounded owned-token mailbox, including uninstall prompt/confirmation. Normal shortcut actions run through correlated UI-owned routing. Unknown/replayed action tokens are ignored. Quit wakeups require an internal shutdown request. Capture completion only publishes after a zero-time worker-exit check. | Standard Windows close/session shutdown and authorized IPC exit remain supported. |

Sources for the API contracts: [pipe drain blocking](https://learn.microsoft.com/en-us/windows/win32/api/fileapi/nf-fileapi-flushfilebuffers),
[synchronous cancellation](https://learn.microsoft.com/en-us/windows/win32/api/ioapiset/nf-ioapiset-cancelsynchronousio),
[raw-input ownership](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-registerrawinputdevices),
[window messages and pointer marshalling](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-postmessagew).

STATUS now distinguishes intended `VISIBLE` from `NATIVE_VISIBLE`, `MINIMIZED`
and `ENABLED`, and reports `INPUT_WORKER=RESPONSIVE/STALLED`. `KEYBOARD` and
`RAW_MONITOR` include the heartbeat check. An active typing request with neither
transport available reports `GRAB=FAILED TYPING=UNAVAILABLE`. Key counters measure
correlated downs accepted by the delivery queue, not rendered browser text. `KEY_QUEUE_ERRORS`
counts failed keyboard/clipboard handoffs without logging typed content.

## Electron capabilities

The mitigation column describes Cronq's engineering response, not a guarantee
provided by Electron.

| Mechanism | Effect and scope | Mitigation and status |
| --- | --- | --- |
| `setAlwaysOnTop`, `moveTop`, covering transparent windows | Cover controls or compete for z-order | Existing restack watcher repairs topmost and overlapping order with rate/fight limits. There is no permanent winner between competing unrestricted topmost windows. |
| Fullscreen or kiosk windows | Fill the display and change navigation | Ordinary borderless windows remain subject to desktop z-order. Keep recovery controls and offer a different monitor or windowed mode for persistent conflicts. |
| `focus`, modal windows and repeated activation | Keep keyboard focus in the other app | Existing non-activating hook/raw routes preserve external focus. Shared typing is available when exclusive interception fails. |
| `globalShortcut.register` | Occupy the same registered chord | Hook/raw recognition remains available; UI registration retries once per second after a conflict. Changing the configured letter is an additional remedy. One app cannot unregister another app's shortcut through Electron's API. |
| `before-input-event`, menus and page event cancellation | Consume input in that app's own content | These are local handlers, not a documented desktop-wide veto over Cronq. A separate native hook can impose broader restrictions. |
| DOM keyboard lock and pointer lock | Capture browser-permitted keys or pointer movement while the app has control | Use the browser's escape gesture or leave fullscreen. Native hook/raw routes are separate transports; do not assume all platforms deliver every captured key to them. |
| `setContentProtection` | Exclude/protect that app's captured pixels | This is distinct from overlay input and visibility. No supported public API lets Cronq clear another process's display affinity. |
| Native Node module or helper executable | Reach the Win32 mechanisms below, subject to OS permissions | Audit privileges and the underlying primitive rather than treating all Electron apps as renderer-only software. |

Electron sources: [BrowserWindow](https://www.electronjs.org/docs/latest/api/browser-window),
[globalShortcut](https://www.electronjs.org/docs/latest/api/global-shortcut),
[webContents input events](https://www.electronjs.org/docs/latest/api/web-contents).
Browser contracts: [Keyboard Lock](https://wicg.github.io/keyboard-lock/),
[Fullscreen](https://fullscreen.spec.whatwg.org/),
[Pointer Lock](https://www.w3.org/TR/pointerlock/).
`setVisibleOnAllWorkspaces` is not a Windows solution; Electron documents it for
macOS/Linux. Windows capture protection is discussed separately in
[the screenshot investigation](SCREENSHOT_INVESTIGATION.md).

## Native helpers and Windows boundaries

| Mechanism | Supported response | Remaining restriction |
| --- | --- | --- |
| Low-level hooks consume keys, skip the hook chain or cause timeout removal | Implemented raw/shared fallback, event correlation, foreground repair, bounded hook refresh, independent OS toggle and mouse controls | Raw input is a separate path, not a promise against every input stack withholding both paths. [Hook behavior](https://learn.microsoft.com/en-us/windows/win32/winmsg/lowlevelkeyboardproc) |
| Foreign window hide, minimize, disable or removal of topmost | Implemented bounded native-state and z-order recovery with truthful diagnostics | A permitted process can keep changing the state. Standard close, same-account IPC commands and process termination remain separate capabilities. [SetWindowPos](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-setwindowpos) |
| Cursor clipping or capture | Keyboard/tray recovery where accessible; exit the competing app's capture mode | An explicit cursor-release control could call `ClipCursor(NULL)` where permitted, but the other app can reapply clipping. It would change system input behavior and is not automatic. Ordinary `SetCapture` is not a global keyboard block. [ClipCursor](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-clipcursor), [SetCapture](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-setcapture) |
| Successful `BlockInput(TRUE)` | OS recovery: Ctrl+Alt+Del or termination of the blocking thread | Only the blocking thread can call the matching unblock. Cronq cannot universally undo another thread's block. [BlockInput](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-blockinput) |
| Exclusive DirectInput or native game input | Prefer cooperative/windowed input and test the actual input stack | Effects depend on cooperative flags and device/API behavior; do not infer that all DirectInput clients block raw input. [Cooperative level](https://learn.microsoft.com/en-us/previous-versions/windows/desktop/ee417921(v=vs.85)) |
| Exclusive DirectX fullscreen | Use borderless/windowed mode or another display | Ordinary desktop topmost APIs do not provide a universal exclusive-fullscreen overlay. [DXGI fullscreen](https://learn.microsoft.com/en-us/windows/win32/api/dxgi/nf-dxgi-idxgiswapchain-setfullscreenstate) |
| Elevated windows and UIPI | Optional signed UIAccess deployment for eligible interaction; match privileges where appropriate | UIAccess needs a trusted signature and secure installation. It is not a general capture, driver or secure-desktop bypass. No automatic elevation is added. [UIAccess requirements](https://learn.microsoft.com/en-us/windows/win32/winauto/uiauto-securityoverview), [SendInput integrity limits](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-sendinput) |
| UAC/Winlogon secure desktop, another session or alternate desktop | Run in the user's supported interactive session; release typing at lock/suspend and resync on return | Normal desktop hooks/windows are not a supported bridge across desktop isolation. [Desktops](https://learn.microsoft.com/en-us/windows/win32/winstation/desktops) |
| Process suspension, termination or injection where access rights permit it | Existing supervisor can restart a crashed/exited child; UI fallback survives an isolated input-worker stall | A suspended whole process cannot run its own recovery. Ordinary same-user software cannot make itself universally unkillable. [Process access rights](https://learn.microsoft.com/en-us/windows/win32/procthread/process-security-and-access-rights) |
| Queue flooding, CPU/RAM pressure, GPU/device loss, clipboard contention | Bounded work, existing WebView recovery and clipboard retries; expose degraded state | A saturated UI cannot process its own controls. Browser readiness and input acceptance are separate from hook delivery. Driver/kernel policy and administrator-enforced application restrictions require OS/vendor cooperation. |

## Nonactivating input delivery

The hook and raw-input collectors run on different threads, each with its own
4096-event single-producer queue. Producers allocate no memory and share no
routing lock. A paused producer cannot reserve the other queue's head. The UI
merges observations in timestamp order, pairs hook/raw duplicates and owns routing.
A 16 ms raw grace accounts for collector scheduling differences. The hook keeps
only the immediate suppression/press-ownership decision; browser work and normal
routing run outside its callback.

A second bounded 4096-event queue holds correlated browser input. Session
generations change on typing release/reselection, navigation, popup transitions,
controller replacement and detected editor changes. Old generations are discarded.
Events older than two seconds expire. Saturation at collector ingress passes that
physical press externally; a later browser-queue failure selects shared routing
for subsequent input and cannot restore an already intercepted press. The 4096-record correlation history lasts
2.5 seconds to cover late source observations inside the buffering window.
These bounds deliberately favor discarding uncertain input over replaying it into
a different field.

Browser delivery validates a DOM editor lease and controller/session generation,
then dispatches one event at a time with completion acknowledgement. A DOM capture
guard blocks keys, beforeinput and clipboard events when focus changes or the
bound node is detached. Rebinding waits for in-flight dispatch completion. Failed
CDP dispatch drops ambiguous work and selects shared routing; it is not blindly
retried. Script paste checks its target in the same JavaScript operation.
Binding currently supports editable fields in the top document. An active iframe
or shadow-root editor pauses binding; unbound frame guards reject injected keys.
No HWND activation or WebView MoveFocus is added. Remote content still has no
native message bridge. Application-specific page handlers can still reject input;
a completed protocol call is not proof that text was inserted.

STATUS additionally reports RAW_WORKER, INPUT_PENDING and INPUT_DROPPED. KEY_EVENTS
and RAW_KEY_EVENTS now count correlated downs accepted by the owned delivery queue,
not rendered text. Drops include expiry, recipient boundaries and absent browser
controllers; no typed content is persisted by diagnostics.

## Deeper Windows integration

A signed UIAccess build installed in a secure directory is the supported next
option for eligible elevated-UI interaction. It is not a universal override.
[UIAccess requirements](https://learn.microsoft.com/en-us/windows/win32/winauto/uiauto-securityoverview)

The lock/logon/UAC desktop is isolated from ordinary application windows and hooks.
For assistive-technology products, Windows documents a separate Ease of Access
registration and secure-desktop accommodation mechanism, including separate
instances or a reduced secure-desktop implementation. This is a distinct design,
not a flag that moves Cronq's current browser session over every system screen.
[Desktop isolation](https://learn.microsoft.com/en-us/windows/win32/winstation/desktops),
[assistive-technology registration](https://learn.microsoft.com/en-us/windows/win32/winauto/ease-of-access---assistive-technology-registration)

A service could supervise session processes and recover crashes, but services
cannot directly supply the interactive overlay. A kernel driver requires its own
signing, testing and maintenance and does not establish universal desktop-window
visibility. No service, driver, security-policy change or privileged installation
is included in this change.
[Services](https://learn.microsoft.com/en-us/windows/win32/services/interactive-services),
[driver signing](https://learn.microsoft.com/en-us/windows-hardware/drivers/install/kernel-mode-code-signing-policy--windows-vista-and-later-)

The user declined focus-taking typing on 2026-11-22. Input remains non-activating.
Any future UIAccess deployment or secure-desktop product changes require a separate
concrete decision; no claim of working above every program or protected screen is
made by this build.

## Verification

The x64 WebView2-enabled llvm-mingw build succeeds. On an isolated Wine/Xephyr
desktop, the 24 CTest checks, 22 keyboard-conflict assertions and 33 general runtime
assertions pass. The integration fixtures additionally cover owned request
cancellation/replay, native-state repair, a non-reading client, normal KILL replies,
raw registration replacement, independent worker suspension/restart, a 400 ms UI
stall retaining all 40 collected letters, stale-session input rejection, and
outside-click typing release during keyboard-worker suspension.
Action ownership tests cover recipient binding, replay rejection and bounded
capacity; the disposable-child probe rejects a forged uninstall-prompt request.
The worker fixture also destroys its own UI recipient and verifies that a failed
PostMessage leaves the physical press/release available in an external EDIT control.
No regression fixture sends the destructive confirmation chord.

Run on an isolated desktop with no existing Cronq instance:

```powershell
.\ipc_runtime_test.exe
.\keyboard_worker_runtime_test.exe
.\overlay_audit_probe.exe C:\path\to\cronq.exe
```

The worker fixture injects faults only into its own process. The audit probe
changes only a disposable child it launches, checks its retained process/PID,
and uses a separate temporary app profile. Both refuse an existing overlay.
`overlay_audit_probe` exits nonzero if a regression reproduces.

Some Wine runs on host-connected Xephyr missed normal external EDIT text. A
later diagnostic run recorded three external keyboard events and a held Alt state
(`GetKeyState(VK_MENU) = 0xff81`) while STATUS reported normal routing. This suggests
modifier contamination in that test desktop; it does not establish a native Windows
root cause. The full 24-CTest/55-keyboard-and-runtime suite passed on Xvfb-backed
Xephyr, which avoids host desktop input. Native Windows acceptance must still
include repeated release/reselection after competing hooks and lock toggles.

Actual WebView2 text entry, physical layouts/IME, OS shortcut conflict behavior,
elevated apps, secure desktops, exclusive fullscreen and the unidentified
conflicting program still require native Windows acceptance. The stalled-worker
test supplies a synthetic registered-hotkey notification; it verifies independent
routing, not delivery of physical keys while Windows is timing out a hook.

`typing_guard_browser_test.py` drives real Chromium input to test field changes,
editor replacement, contenteditable and beforeinput blocking. The native WebView2
fixture additionally compiles burst and editor-boundary assertions; it still
requires native execution. `keyboard_queue_test` exercises concurrent ordering,
independent queues, capacity, expiry and generation cancellation in Release builds.
