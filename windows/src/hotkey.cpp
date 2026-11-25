#include "hotkey.h"
#include "action_mailbox.h"
#include "input_delivery.h"
#include "keyboard_queue.h"
#include <atomic>

#include <cctype>
#include <vector>
#include "config.h"
#include "god_copy.h"
#include "input.h"
#include "input_logic.h"
#include "killswitch.h"
#include "keyboard_health.h"
#include "keyboard_stream.h"
#include "lock_logic.h"
#include "lm_hotkey_logic.h"
#include "lm.h"
#include "overlay.h"
#include "snap.h"
#include "theme.h"

namespace cronq {
namespace hotkey {

namespace {

constexpr UINT kReinstallMessage = WM_APP + 41;
constexpr UINT kResyncMessage = WM_APP + 42;    // also forget all remembered key state
constexpr UINT kMouseHookMessage = WM_APP + 43; // Refresh mouse ownership; wParam 2 also reinstalls it.
constexpr int kFallbackToggleId = 1;
constexpr UINT_PTR kWorkerMonitorTimer = 0x4351;
constexpr UINT_PTR kInputPumpTimer = 0x4352;
constexpr int kCount = (int)Id::Count;

HWND g_target = nullptr;
action_mailbox::Mailbox g_actions;
HANDLE g_hookThread = nullptr;
DWORD g_hookThreadId = 0;
HANDLE g_hookReadyEvent = nullptr;

HHOOK g_kbdHook = nullptr;
HHOOK g_mouseHook = nullptr;
UINT_PTR g_reinstallTimer = 0;
HWND g_inputWindow = nullptr; // raw collector owns this
HANDLE g_rawThread = nullptr, g_rawReadyEvent = nullptr;
DWORD g_rawThreadId = 0;
volatile LONG g_rawHeartbeat = 0;
keyboard_health::RepairBudget g_rawRestartBudget;
struct NativeEvent {
    KBDLLHOOKSTRUCT key{};
    bool down = false;
    uint64_t generation = 0, captured = 0;
    HWND source = nullptr;
};
keyboard_queue::Spsc<NativeEvent, 4096> g_hookQueue, g_rawQueue;
volatile LONG g_wakePending = 0;
std::array<std::atomic<uint64_t>, 256> g_rawSamples{};
input_logic::Router g_filterRouter; // hook thread only
bool g_filterDown[256]{}, g_filterObserved[256]{}, g_filterSwallowed[256]{};
DWORD g_filterTime[256]{};
bool g_filterKnown[256]{};
HWND g_foreground = nullptr;
volatile LONG g_repairPending = 0;
bool g_fallbackRegistered = false;
volatile LONG g_fallbackVk = 0;
struct OsHotkeySlot {
    int id;
    Id action;
    UINT mods;
    DWORD vk;
    bool registered;
};
constexpr int kOsHotkeyCount = 22;
OsHotkeySlot g_osHotkeys[kOsHotkeyCount] = {
    {kFallbackToggleId, Id::Toggle, MOD_ALT, 0, false},
    {2, Id::Lock, MOD_ALT, 'K', false},
    {3, Id::KillPrompt, MOD_ALT | MOD_SHIFT, 'K', false},
    {4, Id::KillPrompt, MOD_ALT | MOD_SHIFT, 'S', false},
    {5, Id::GodCopy, MOD_CONTROL | MOD_SHIFT, 'C', false},
    {6, Id::GodCopy, MOD_CONTROL | MOD_ALT, 'C', false},
    {7, Id::GodPaste, MOD_CONTROL | MOD_ALT, 'V', false},
    {8, Id::Snap, MOD_ALT, 0, false},
    {9, Id::SnapWgc, MOD_ALT, 'O', false},
    {10, Id::SnapWgcWindow, MOD_ALT | MOD_SHIFT, 'O', false},
    {11, Id::Mode, MOD_ALT, 0, false},
    {12, Id::Ghost, MOD_ALT, 0, false},
    {13, Id::OpacityDec, MOD_ALT, 'A', false},
    {14, Id::OpacityInc, MOD_ALT, 'S', false},
    {15, Id::Fullscreen, MOD_ALT, 'F', false},
    {16, Id::DefaultSize, MOD_ALT, 'D', false},
    {17, Id::Camouflage, MOD_ALT, 'C', false},
    {18, Id::Tone, MOD_ALT, 'T', false},
    {19, Id::DockLeft, MOD_ALT, VK_LEFT, false},
    {20, Id::DockRight, MOD_ALT, VK_RIGHT, false},
    {21, Id::KillConfirm, 0, VK_RETURN, false},
    {22, Id::KillCancel, 0, VK_ESCAPE, false},
};
volatile LONG g_heartbeat = 0;
struct PendingFallback {
    Id action;
    DWORD vk, time;
    uint64_t captured;
};
std::array<PendingFallback, 32> g_pendingFallback{};
unsigned g_pendingFallbackCount = 0;
DWORD g_appliedEpoch = 0;
bool g_workerWasResponsive = true;
bool g_restartPending = false;
keyboard_health::RepairBudget g_workerRestartBudget; // UI thread only
uint64_t g_lastInstallMs = 0;
keyboard_health::Monitor g_health;
keyboard_stream::Stream g_stream{2500};
bool g_rawDown[256] = {};
volatile LONG g_sharedTyping = 0;
volatile LONG g_mirrorTyping = 0;
keyboard_health::RepairBudget g_repairBudget;
volatile LONG g_rawAvailable = 0, g_fallbackAvailable = 0;
volatile LONG g_forwardedDowns = 0, g_rawForwardedDowns = 0;
volatile LONG g_enqueueFailures = 0;

volatile LONG g_vk[kCount] = {};

input_logic::Router g_router;
lm_hotkey_logic::State g_lmPrefix;
volatile LONG g_installed = 0;
volatile LONG g_stopping = 0;
bool g_physicalDown[256] = {};
bool g_observedDown[256] = {};  // authoritative presses seen on this foreground/desktop
bool g_swallowedDown[256] = {}; // the hook swallowed this key's press, so Windows never saw it
volatile LONG g_capsLock = 0, g_numLock = 0;
int64_t g_lastTriggerUs[kCount] = {};

volatile LONG g_rectLeft = 0;
volatile LONG g_rectTop = 0;
volatile LONG g_rectRight = 0;
volatile LONG g_rectBottom = 0;

volatile LONG g_typingTarget = 0;   // 0 = None, 1 = Overlay
volatile LONG g_shieldEnabled = 0;  // 1 = on
volatile LONG g_locked = 0;         // 1 = Alt+K lock: every hotkey except the unlock chord is off
volatile LONG g_killPending = 0;    // 1 = kill confirmation is armed
volatile LONG g_overlayVisible = 0; // 1 = overlay on screen; layout shortcuts only work then

int64_t DedupeUs(Id id) {
    switch (id) {
        case Id::Toggle:
            return 200000;
        case Id::Ghost:
            return 200000;
        case Id::OpacityDec:
            return 120000;
        case Id::OpacityInc:
            return 120000;
        case Id::Fullscreen:
            return 200000;
        case Id::DefaultSize:
            return 200000;
        case Id::GodCopy:
        case Id::GodPaste:
        case Id::Snap:
        case Id::SnapWgc:
        case Id::SnapWgcWindow:
            return 200000;
        case Id::Mode:
            return 0;  // physical key-down filtering already rejects held-key repeats
        case Id::Camouflage:
        case Id::Tone:
        case Id::DockLeft:
        case Id::DockRight:
            return 200000;
        default:
            return 0;
    }
}

const char* Describe(Id id) {
    switch (id) {
        case Id::LmStart: return "Alt+A+S -> Start local model";
        case Id::LmStop: return "Alt+A+K -> Stop local model";
        case Id::Toggle:
            return "Alt+Toggle -> Toggling overlay";
        case Id::Ghost:
            return "Alt+Ghost -> Toggling ghost mode";
        case Id::OpacityDec:
            return "Alt+A -> Decreasing opacity";
        case Id::OpacityInc:
            return "Alt+S -> Increasing opacity";
        case Id::Fullscreen:
            return "Alt+F -> Fullscreen mode";
        case Id::DefaultSize:
            return "Alt+D -> Default size";
        case Id::Snap:
            return "Alt+Snap -> Taking snap";
        case Id::SnapWgc:
            return "Alt+O -> Taking experimental WGC snap";
        case Id::SnapWgcWindow:
            return "Alt+Shift+O -> Taking experimental WGC window snap";
        case Id::Mode:
            return "Alt+Mode -> Toggle typing target";
        case Id::GodCopy:
            return "Ctrl+Alt+C -> Read selected text";
        case Id::GodPaste:
            return "Ctrl+Alt+V -> Send retained text";
        case Id::Camouflage:
            return "Alt+C -> Toggle camouflage";
        case Id::Tone:
            return "Alt+T -> Toggle Light/Dark";
        case Id::DockLeft:
            return "Alt+Left -> Bottom-left corner";
        case Id::DockRight:
            return "Alt+Right -> Bottom-right corner";
        case Id::Lock:
            return "Alt+K -> Locked (hidden, hotkeys disabled)";
        case Id::Unlock:
            return "Alt+K+X -> Unlocked";
        case Id::KillPrompt:
            return "Alt+Shift+K / Alt+Shift+S -> Kill confirmation";
        case Id::KillConfirm:
            return "Enter -> Kill confirmed";
        case Id::KillCancel:
            return "Esc or S -> Kill cancelled";
        default:
            return "?";
    }
}

DWORD VkFromChar(char c) {
    if (c >= 'a' && c <= 'z') return (DWORD)(c - 'a' + 'A');
    if ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) return (DWORD)c;
    SHORT r = VkKeyScanW((wchar_t)(unsigned char)c);
    if (r == -1) return 0;
    return (DWORD)(r & 0xFF);
}

Id Match(DWORD vk) {
    if (vk == 0) return Id::None;
    Id matched = Id::None;
    for (int i = (int)Id::None + 1; i < kCount; i++) {
        if (static_cast<DWORD>(InterlockedCompareExchange(&g_vk[i],0,0)) == vk) {
            matched = (Id)i;
            break;
        }
    }
    return matched;
}

bool Down(int vk) { return (GetAsyncKeyState(vk) & 0x8000) != 0; }

unsigned HealthVk(unsigned vk) {
    if (vk == VK_LSHIFT || vk == VK_RSHIFT) return VK_SHIFT;
    if (vk == VK_LCONTROL || vk == VK_RCONTROL) return VK_CONTROL;
    if (vk == VK_LMENU || vk == VK_RMENU) return VK_MENU;
    return vk;
}

void SetAvailable(bool available, bool cancelTyping = false) {
    const LONG value = available ? 1 : 0;
    if (cancelTyping && InterlockedCompareExchange(&g_rawAvailable, 0, 0)) {
        if (InterlockedCompareExchange(&g_typingTarget, 0, 0)) {
            if (!InterlockedExchange(&g_sharedTyping, 1)) {
                Log("INPUT", "Raw keyboard fallback selected: shared typing continues in the selected field.");
                PostMessageW(g_target, WM_CRONQ_INPUT_STATE, 2, 0);
            }
        }
        cancelTyping = false;
    }
    if (cancelTyping) InterlockedExchange(&g_typingTarget, 0);
    if (InterlockedExchange(&g_installed, value) != value || cancelTyping)
        PostMessageW(g_target, WM_CRONQ_INPUT_STATE, cancelTyping ? 1 : 0, 0);
}

void CheckForeground() {
    HWND foreground = GetForegroundWindow();
    if (foreground == g_foreground) return;
    g_foreground = foreground;
    for (bool& observed : g_observedDown) observed = false;
    InterlockedExchange(&g_repairPending,1);
}

// Shortcuts that only change the overlay's window. While it is hidden they are not Eclipse Java's, so
// the key reaches the focused application (Alt+Left stays "Back" in browsers, and so on).
bool IsLayoutHotkey(Id id) {
    switch (id) {
        case Id::Ghost: case Id::OpacityDec: case Id::OpacityInc: case Id::Fullscreen:
        case Id::DefaultSize: case Id::Mode: case Id::Camouflage: case Id::Tone:
        case Id::DockLeft: case Id::DockRight:
            return true;
        default:
            return false;
    }
}

// Start over from Windows' view of the keyboard (after unlock / resume, when releases were missed).
void ResyncKeyState() {
    for (unsigned vk = 0; vk < 256; ++vk) {
        g_physicalDown[vk] = Down(vk);
        g_observedDown[vk] = false;
        g_rawDown[vk] = g_physicalDown[vk];
        g_swallowedDown[vk] = false;
    }
    g_physicalDown[VK_MENU] = g_physicalDown[VK_SHIFT] = g_physicalDown[VK_CONTROL] = false;
    g_router.Reset();
    g_lmPrefix.Reset();
}

bool IsStale(DWORD time) {
    if(!g_appliedEpoch||static_cast<DWORD>(GetTickCount()-g_appliedEpoch)>2500)return false;
    return static_cast<LONG>(time-g_appliedEpoch)<=0;
}

unsigned Modifiers(const bool* keys) {
    auto held = [keys](unsigned a, unsigned b, unsigned c) {
        return keys[a] || keys[b] || keys[c];
    };
    return (held(VK_MENU, VK_LMENU, VK_RMENU) ? 1u : 0u) |
           (held(VK_CONTROL, VK_LCONTROL, VK_RCONTROL) ? 2u : 0u) |
           ((keys[VK_LWIN] || keys[VK_RWIN]) ? 4u : 0u) |
           (held(VK_SHIFT, VK_LSHIFT, VK_RSHIFT) ? 8u : 0u);
}

LRESULT CALLBACK LowLevelMouseProc(int code, WPARAM wp, LPARAM lp) {
    if (code == HC_ACTION) {
        if (wp == WM_RBUTTONDOWN) {
            const MSLLHOOKSTRUCT *ms = reinterpret_cast<const MSLLHOOKSTRUCT *>(lp);
            HMONITOR hMon = MonitorFromPoint(ms->pt, MONITOR_DEFAULTTONEAREST);
            MONITORINFO mi = {};
            mi.cbSize = sizeof(mi);
            if (GetMonitorInfoW(hMon, &mi)) {
                // Top-right 25x25 px corner on the monitor
                if (ms->pt.x >= mi.rcMonitor.right - 25 && ms->pt.y <= mi.rcMonitor.top + 25) {
                    const auto now = GetTickCount64();
                    static uint64_t s_lastCornerRClickMs = 0;
                    UINT dt = GetDoubleClickTime();
                    if (!dt) dt = 500;
                    if (now - s_lastCornerRClickMs <= dt) {
                        s_lastCornerRClickMs = 0;
                        g_actions.Post(g_target, static_cast<WPARAM>(Id::Toggle), 0);
                        return 1;
                    }
                    s_lastCornerRClickMs = now;
                    return 1;
                }
            }
        }
        if (wp == WM_LBUTTONDOWN || wp == WM_RBUTTONDOWN || wp == WM_MBUTTONDOWN) {
            const MSLLHOOKSTRUCT *ms = reinterpret_cast<const MSLLHOOKSTRUCT *>(lp);
            LONG l = InterlockedCompareExchange(&g_rectLeft, 0, 0);
            LONG t = InterlockedCompareExchange(&g_rectTop, 0, 0);
            LONG r = InterlockedCompareExchange(&g_rectRight, 0, 0);
            LONG b = InterlockedCompareExchange(&g_rectBottom, 0, 0);
            bool inside = (ms->pt.x >= l && ms->pt.x < r && ms->pt.y >= t && ms->pt.y < b);
            // The UI thread confirms "inside" with a real hit test (see app.cpp): in
            // camouflage, transparent pixels pass the click to the window underneath.
            // Definitively outside clicks release interception immediately,
            // even while UI rendering is briefly stalled. UI ends the session.
            // Explicit mirror (black LED) mode stays active when clicking the main window.
            if (!inside && !InterlockedCompareExchange(&g_mirrorTyping, 0, 0))
                InterlockedExchange(&g_typingTarget, 0);
            PostMessageW(g_target, WM_CRONQ_CLICK, inside ? wp : 0, MAKELPARAM(ms->pt.x, ms->pt.y));
        }
    }
    return CallNextHookEx(nullptr, code, wp, lp);
}

bool ProcessKey(const KBDLLHOOKSTRUCT *kb, bool down, bool raw, keyboard_stream::Stream::Receipt receipt,
                uint64_t session, uint64_t captured, HWND source) {
    const bool up = !down;
    const DWORD vk = kb->vkCode;
    // Some input stacks (including Wine) publish raw events for injected input.
    // Correlate them too; otherwise ordinary automation falsely looks like loss.
    if (!raw)
        g_health.Hook(HealthVk(vk), down, GetTickCount64());
    // A real callback (including accessibility/remote injected input), rather
    // than a successful reinstall, confirms this transport is responding again.
    if (!raw)
        SetAvailable(true);
    CheckForeground();
    // Inside this hook Windows' async state still describes the moment *before*
    // this event.
    const bool osHeld = raw ? g_rawDown[vk] : Down(static_cast<int>(vk));
    bool *keys = raw ? g_rawDown : g_physicalDown;
    // A modifier release that went to a secure desktop (Ctrl+Alt+Del, UAC) or an
    // elevated window never reaches this hook. Drop such stale "held" flags so
    // plain letters are not hotkeys.
    if (down && !raw)
        input_logic::ClearStaleKeys(
            g_physicalDown, g_swallowedDown, vk, [](unsigned k) { return Down(static_cast<int>(k)); }, g_observedDown);
    const bool wasDown = keys[vk] && (raw || osHeld || g_swallowedDown[vk] || g_observedDown[vk]);
    const bool modifier = (vk >= VK_LSHIFT && vk <= VK_RMENU) || vk == VK_LWIN || vk == VK_RWIN;
    const bool chordKey = modifier || vk == 'K' || vk == 'X' || vk == 'A' || vk == 'S';
    // Even a duplicate release must update the raw source's repeat state. Only
    // the merged chord state skips duplicates; otherwise a prior raw-only X
    // whose release arrived through the hook would appear held indefinitely.
    if (raw || !chordKey || !receipt.duplicate)
        keys[vk] = down;
    if (chordKey && !receipt.duplicate) {
        // A modifier may reach only raw input while the following letter reaches
        // the hook. Both paths must use the same observed modifier sequence.
        g_physicalDown[vk] = down;
        g_observedDown[vk] = down;
    } else if (!raw && !chordKey)
        g_observedDown[vk] = down;
    if (!receipt.duplicate && down && !wasDown && vk == VK_CAPITAL)
        InterlockedXor(&g_capsLock, 1);
    if (!receipt.duplicate && down && !wasDown && vk == VK_NUMLOCK)
        InterlockedXor(&g_numLock, 1);
    const unsigned mods = Modifiers(g_physicalDown);
    const bool godChord = mods == 3 && !g_physicalDown[VK_RMENU]; // Ctrl+Left Alt, never AltGr.
    const bool superCopy = mods == 10 && vk == 'C';              // Ctrl+Shift+C: Super Copy without stealing focus
    Id id = (godChord && vk == 'C') || superCopy ? Id::GodCopy
            : godChord && vk == 'V' ? Id::GodPaste
            : vk == 'O'             ? (mods == 9 ? Id::SnapWgcWindow : Id::SnapWgc)
            : vk == 'C'             ? Id::Camouflage
            : vk == 'T'             ? Id::Tone
            : vk == VK_LEFT         ? Id::DockLeft
            : vk == VK_RIGHT        ? Id::DockRight
                                    : Match(vk);
    input_logic::Context context;
    if (IsLayoutHotkey(id) && !InterlockedCompareExchange(&g_overlayVisible, 0, 0) &&
        !(id == Id::Mode && InterlockedCompareExchange(&g_typingTarget, 0, 0)))
        id = Id::None;
    context.hotkey = id != Id::None && mods == 1;
    if (id == Id::SnapWgcWindow)
        context.hotkey = mods == 9; // Alt+Shift only; never Ctrl/Win
    if (id == Id::GodCopy || id == Id::GodPaste)
        context.hotkey = godChord || superCopy;
    const bool locked = InterlockedCompareExchange(&g_locked, 0, 0) != 0;
    const bool modelEnabled = !locked && !InterlockedCompareExchange(&g_killPending, 0, 0);
    const bool modelOwns = lm_hotkey_logic::Owns(vk, mods, g_physicalDown['A'], modelEnabled);
    const auto model = receipt.duplicate ? lm_hotkey_logic::Result{} :
        g_lmPrefix.Key(vk, down, wasDown, mods, g_physicalDown['A'], modelEnabled,
                      id == Id::OpacityDec && InterlockedCompareExchange(&g_overlayVisible, 0, 0));
    if (modelOwns || model.owns) {
        context.hotkey = true;
        id = model.action == lm_hotkey_logic::Action::Start ? Id::LmStart :
             model.action == lm_hotkey_logic::Action::Stop ? Id::LmStop : Id::None;
    }
    if (locked) {
        context.hotkey = false; // locked: every normal hotkey is off
        id = Id::None;          // Swallowed chord keys must never dispatch their normal
                                // action.
    }
    lock_logic::State lockState;
    lockState.locked = locked;
    lockState.killPending = InterlockedCompareExchange(&g_killPending, 0, 0) != 0;
    const lock_logic::Action lockAction =
        (g_stream.ActionHandled(receipt) || modelOwns || model.owns)
            ? lock_logic::Action::None
            : lock_logic::Evaluate(vk, down, wasDown, mods, g_physicalDown['K'], g_physicalDown['X'], lockState);
    if (lockAction != lock_logic::Action::None) {
        switch (lockAction) {
        case lock_logic::Action::Lock:
            id = Id::Lock;
            InterlockedExchange(&g_locked, 1);
            break;
        case lock_logic::Action::Unlock:
            id = Id::Unlock;
            InterlockedExchange(&g_locked, 0);
            break;
        case lock_logic::Action::KillPrompt:
            id = Id::KillPrompt;
            InterlockedExchange(&g_killPending, 1);
            break;
        case lock_logic::Action::KillConfirm:
            id = Id::KillConfirm;
            InterlockedExchange(&g_killPending, 0);
            break;
        case lock_logic::Action::KillAbort:
            id = Id::None; // the key goes on to the focused app; only the prompt is
                           // dismissed
            InterlockedExchange(&g_killPending, 0);
            g_actions.Post(g_target, static_cast<WPARAM>(Id::KillCancel), 0);
            break;
        default:
            id = Id::KillCancel;
            InterlockedExchange(&g_killPending, 0);
            break;
        }
        // swallow the key (and its release) so no other app sees it
        context.hotkey = lockAction != lock_logic::Action::KillAbort;
    } else if (locked && mods == 1 && (vk == 'K' || vk == 'X')) {
        // Locked: swallow the chord keys (no action, id stays None) so the focused
        // app never sees Alt+K / Alt+X.
        context.hotkey = true;
    }
    context.target = session == input_delivery::Generation() && !IsLocked() &&
                     InterlockedCompareExchange(&g_typingTarget, 0, 0) != 0;
    context.shared = IsSharedTyping();
    context.shield = !context.shared && InterlockedCompareExchange(&g_shieldEnabled, 0, 0) != 0;
    context.ctrlOnly = mods == 2;
    context.osHeld = osHeld;
    auto route = receipt.duplicate ? input_logic::Route{} : g_router.Key(vk, down, context);
    if (receipt.duplicate)
        route.hotkey = context.hotkey && down && !wasDown;
    if (g_stream.ActionHandled(receipt))
        route.hotkey = false;
    if (model.action == lm_hotkey_logic::Action::Opacity && !g_stream.ActionHandled(receipt)) {
        g_stream.HandleAction(receipt);
        Dispatch(Id::OpacityDec);
    }
    // Escape must dismiss even if its original press belonged to another
    // recipient (for example, held before the confirmation appeared). The router
    // intentionally preserves that press's ownership, so it may not classify a
    // repeat as a hotkey.
    const bool cancelPrompt = lockAction == lock_logic::Action::KillCancel;
    if (cancelPrompt && !route.hotkey && !g_stream.ActionHandled(receipt))
        g_actions.Post(g_target, static_cast<WPARAM>(Id::KillCancel), 0);
    // Snapshot modifiers before the asynchronous UI handoff. Never query
    // UI-thread keyboard state later.
    LPARAM packed = (down ? 1 : 0) | (static_cast<LPARAM>(mods) << 1) |
                    (InterlockedCompareExchange(&g_capsLock, 0, 0) ? (1 << 6) : 0) |
                    (InterlockedCompareExchange(&g_numLock, 0, 0) ? (1 << 7) : 0) |
                    (static_cast<LPARAM>(kb->scanCode & 255) << 16) | ((kb->flags & LLKHF_EXTENDED) ? (1 << 24) : 0) |
                    (route.repeat ? (1 << 25) : 0);
    if (route.hotkey && !wasDown) {
        g_stream.HandleAction(receipt);
        Dispatch(id, (id == Id::GodCopy || id == Id::GodPaste) ? source : nullptr);
    }
    if (session != input_delivery::Generation()) {
        route.forward = false;
        route.clipboard = false;
    }
    bool deliveryFailed = false;
    if (route.forward && !cancelPrompt) {
        if (!input_delivery::Enqueue(vk, packed, false, session, captured))
            deliveryFailed = true;
        else if (down && !modifier) {
            InterlockedIncrement(&g_forwardedDowns);
            if (raw)
                InterlockedIncrement(&g_rawForwardedDowns);
        }
    }
    if (route.clipboard && !input_delivery::Enqueue(vk, down ? 1 : 0, true, session, captured))
        deliveryFailed = true;
    if (deliveryFailed) {
        InterlockedIncrement(&g_enqueueFailures);
        InterlockedExchange(&g_sharedTyping, 1);
        if (down) {
            // Routing now runs after the hook callback. This cannot restore an
            // already intercepted press; share subsequent input and stop routing
            // this key to an unavailable browser recipient.
            g_router.ShareKey(vk);
            route.swallow = false;
        }
        // An exclusive key-up must stay swallowed if its press never reached
        // Windows. Do not manufacture an unmatched release in the other app.
    }
    if (!raw && !receipt.duplicate) {
        if (down)
            g_swallowedDown[vk] = route.swallow;
        if (up)
            g_swallowedDown[vk] = false;
    }
    return !raw && route.swallow;
}

unsigned ResolveVk(unsigned vk, unsigned scan, bool extended) {
    if (vk == VK_SHIFT)
        return scan == 0x36 ? VK_RSHIFT : VK_LSHIFT;
    if (vk == VK_CONTROL)
        return extended ? VK_RCONTROL : VK_LCONTROL;
    if (vk == VK_MENU)
        return extended ? VK_RMENU : VK_LMENU;
    return vk;
}

bool Collect(const KBDLLHOOKSTRUCT &key, bool down, bool raw, uint64_t generation = 0) {
    if (!IsWindow(g_target))
        return false;
    const auto now = GetTickCount64();
    const auto age = static_cast<LONG>(static_cast<DWORD>(now) - key.time);
    if (age > static_cast<LONG>(keyboard_queue::Delivery::kMaxAgeMs))
        return false;
    if (!generation)
        generation = input_delivery::Generation();
    if (generation != input_delivery::Generation())
        return false;
    NativeEvent event{key, down, generation, now - (age > 0 ? static_cast<uint64_t>(age) : 0),
                      age <= 50 ? GetForegroundWindow() : nullptr};
    if (!(raw ? g_rawQueue.Push(event) : g_hookQueue.Push(event)))
        return false;
    if (!InterlockedExchange(&g_wakePending, 1) && !PostMessageW(g_target, WM_CRONQ_INPUT_DRAIN, 0, 0))
        InterlockedExchange(&g_wakePending, 0); // UI timer is an independent drain
    return true;
}
void ResetFilter() {
    g_filterRouter.Reset();
    for (unsigned i = 0; i < 256; ++i) {
        g_filterDown[i] = Down(i);
        g_filterObserved[i] = g_filterSwallowed[i] = false;
        g_filterKnown[i] = false;
    }
}
LRESULT CALLBACK LowLevelKeyboardProc(int code, WPARAM wp, LPARAM lp) {
    if (code != HC_ACTION)
        return CallNextHookEx(nullptr, code, wp, lp);
    const auto generation = input_delivery::Generation();
    auto key = *reinterpret_cast<const KBDLLHOOKSTRUCT *>(lp);
    if (key.vkCode >= 255)
        return CallNextHookEx(nullptr, code, wp, lp);
    if (key.dwExtraInfo == kInjectTag) {
        if (wp == WM_KEYDOWN && key.vkCode == VK_CAPITAL)
            InterlockedXor(&g_capsLock, 1);
        if (wp == WM_KEYDOWN && key.vkCode == VK_NUMLOCK)
            InterlockedXor(&g_numLock, 1);
        return CallNextHookEx(nullptr, code, wp, lp);
    }
    const bool down = wp == WM_KEYDOWN || wp == WM_SYSKEYDOWN;
    if (!down && wp != WM_KEYUP && wp != WM_SYSKEYUP)
        return CallNextHookEx(nullptr, code, wp, lp);
    key.vkCode = ResolveVk(key.vkCode, key.scanCode, key.flags & LLKHF_EXTENDED);
    const unsigned vk = key.vkCode;
    const bool osHeld = Down(vk);
    const bool wasDown = g_filterDown[vk] && (osHeld || g_filterSwallowed[vk] || g_filterObserved[vk]);
    input_logic::ClearStaleKeys(
        g_filterDown, g_filterSwallowed, vk, [](unsigned k) { return Down(k); }, g_filterObserved);
    g_filterDown[vk] = g_filterObserved[vk] = down;
    g_filterTime[vk] = key.time;
    g_filterKnown[vk] = true;
    bool merged[256];
    std::copy(std::begin(g_filterDown), std::end(g_filterDown), merged);
    for (unsigned k : input_logic::kTrackedKeys) {
        const auto sample = g_rawSamples[k].load(std::memory_order_acquire);
        const DWORD time = static_cast<DWORD>(sample >> 2);
        if ((sample & 2) && (!g_filterKnown[k] || static_cast<LONG>(time - g_filterTime[k]) > 0))
            merged[k] = (sample & 1) != 0;
    }
    const auto mods = Modifiers(merged);
    const bool godChord = mods == 3 && !merged[VK_RMENU];
    const bool superCopy = mods == 10 && vk == 'C';
    Id id = (godChord && vk == 'C') || superCopy ? Id::GodCopy
            : godChord && vk == 'V' ? Id::GodPaste
            : vk == 'O'               ? (mods == 9 ? Id::SnapWgcWindow : Id::SnapWgc)
            : vk == 'C'               ? Id::Camouflage
            : vk == 'T'               ? Id::Tone
            : vk == VK_LEFT           ? Id::DockLeft
            : vk == VK_RIGHT          ? Id::DockRight
                                      : Match(vk);
    if (IsLayoutHotkey(id) && !InterlockedCompareExchange(&g_overlayVisible, 0, 0) &&
        !(id == Id::Mode && InterlockedCompareExchange(&g_typingTarget, 0, 0)))
        id = Id::None;
    input_logic::Context context;
    context.hotkey =
        id != Id::None && (id == Id::GodCopy || id == Id::GodPaste ? (godChord || superCopy) :
                          mods == (id == Id::SnapWgcWindow ? 9u : 1u));
    lock_logic::State lock;
    lock.locked = IsLocked();
    lock.killPending = InterlockedCompareExchange(&g_killPending, 0, 0) != 0;
    const bool modelOwns = lm_hotkey_logic::Owns(vk, mods, merged['A'], !lock.locked && !lock.killPending);
    const auto action = modelOwns ? lock_logic::Action::None : lock_logic::Evaluate(vk, down, wasDown, mods, merged['K'], merged['X'], lock);
    if(modelOwns)context.hotkey=true;
    if (lock.locked)
        context.hotkey = mods == 1 && (vk == 'K' || vk == 'X');
    if (action != lock_logic::Action::None)
        context.hotkey = action != lock_logic::Action::KillAbort;
    context.target = !lock.locked && InterlockedCompareExchange(&g_typingTarget, 0, 0) != 0;
    context.shared = IsSharedTyping();
    context.shield = !context.shared && InterlockedCompareExchange(&g_shieldEnabled, 0, 0);
    context.ctrlOnly = mods == 2;
    context.osHeld = osHeld;
    auto route = g_filterRouter.Key(vk, down, context);
    if (!Collect(key, down, false, generation)) {
        InterlockedIncrement(&g_enqueueFailures);
        InterlockedExchange(&g_sharedTyping, 1);
        if (down) {
            g_filterRouter.ShareKey(vk);
            route.swallow = false;
        }
    }
    g_filterSwallowed[vk] = down && route.swallow;
    return route.swallow ? 1 : CallNextHookEx(nullptr, code, wp, lp);
}

// The low-level mouse hook runs for every mouse movement on the whole system (1000+ times a second
// with gaming mice) and adds latency to the cursor when Eclipse Java is busy. It is only needed to notice
// clicks on or away from the overlay, including while hidden typing is active.
void SetMouseHook(bool wanted) {
    if (wanted && !g_mouseHook && !InterlockedCompareExchange(&g_stopping, 0, 0)) {
        g_mouseHook = SetWindowsHookExW(WH_MOUSE_LL, LowLevelMouseProc, GetModuleHandleW(nullptr), 0);
        if (!g_mouseHook)
            LogErr("HOTKEY", "SetWindowsHookEx(WH_MOUSE_LL) failed (%lu).", GetLastError());
    } else if (!wanted && g_mouseHook) {
        UnhookWindowsHookEx(g_mouseHook);
        g_mouseHook = nullptr;
    }
}

void InstallHooksInternal() {
  if (InterlockedCompareExchange(&g_stopping, 0, 0))
    return;
  HINSTANCE inst = GetModuleHandleW(nullptr);
  g_kbdHook = SetWindowsHookExW(WH_KEYBOARD_LL, LowLevelKeyboardProc, inst, 0);
  if (!g_kbdHook) {
    LogErr("HOTKEY", "SetWindowsHookEx(WH_KEYBOARD_LL) failed (%lu).",
           GetLastError());
  }
  if (!g_kbdHook)
    InterlockedExchange(&g_installed, 0);
  g_lastInstallMs = GetTickCount64();
}

void RepairHooks() {
    if (g_kbdHook) UnhookWindowsHookEx(g_kbdHook);
    g_kbdHook = nullptr;
    InstallHooksInternal();
    // Mouse callbacks belong to the independent collector. Refresh there too:
    // Windows can silently remove a timed-out low-level mouse hook.
    if (g_rawThreadId)
        PostThreadMessageW(g_rawThreadId, kMouseHookMessage, 2, 0);
}

void UnregisterAllOsHotkeys() {
    for (auto& slot : g_osHotkeys) {
        if (slot.registered) {
            UnregisterHotKey(g_target, slot.id);
            slot.registered = false;
        }
    }
    g_fallbackRegistered = false;
    InterlockedExchange(&g_fallbackAvailable, 0);
}

void SyncOsHotkeys() {
    if (!IsWindow(g_target) || InterlockedCompareExchange(&g_stopping, 0, 0)) return;
    const bool visible = InterlockedCompareExchange(&g_overlayVisible, 0, 0) != 0;
    const bool typing = InterlockedCompareExchange(&g_typingTarget, 0, 0) != 0;
    const bool killPending = InterlockedCompareExchange(&g_killPending, 0, 0) != 0;
    const bool locked = InterlockedCompareExchange(&g_locked, 0, 0) != 0;

    for (auto& slot : g_osHotkeys) {
        DWORD desiredVk = slot.vk;
        if (slot.action == Id::Toggle) desiredVk = static_cast<DWORD>(InterlockedCompareExchange(&g_vk[(int)Id::Toggle], 0, 0));
        else if (slot.action == Id::Snap) desiredVk = static_cast<DWORD>(InterlockedCompareExchange(&g_vk[(int)Id::Snap], 0, 0));
        else if (slot.action == Id::Mode) desiredVk = static_cast<DWORD>(InterlockedCompareExchange(&g_vk[(int)Id::Mode], 0, 0));
        else if (slot.action == Id::Ghost) desiredVk = static_cast<DWORD>(InterlockedCompareExchange(&g_vk[(int)Id::Ghost], 0, 0));

        bool want = false;
        if (desiredVk && !locked) {
            if (slot.id <= 10) want = true;
            else if (slot.id == 11) want = visible || typing;
            else if (slot.id >= 12 && slot.id <= 20) want = visible;
            else if (slot.id == 21 || slot.id == 22) want = killPending;
        } else if (slot.action == Id::Toggle && desiredVk) {
            want = true;
        }

        if (slot.registered && (!want || slot.vk != desiredVk)) {
            UnregisterHotKey(g_target, slot.id);
            slot.registered = false;
        }
        slot.vk = desiredVk;
        if (want && !slot.registered) {
            slot.registered = RegisterHotKey(g_target, slot.id, slot.mods | MOD_NOREPEAT, slot.vk) != FALSE;
        }
    }

    g_fallbackRegistered = g_osHotkeys[0].registered;
    InterlockedExchange(&g_fallbackVk, static_cast<LONG>(g_osHotkeys[0].vk));
    InterlockedExchange(&g_fallbackAvailable, g_fallbackRegistered ? 1 : 0);
}

void RegisterFallback() {
    SyncOsHotkeys();
    if (!g_fallbackRegistered)
        LogErr("HOTKEY", "OS show/hide fallback unavailable (key=%lu, error=%lu); hook and mouse recovery remain available.",
               g_osHotkeys[0].vk, GetLastError());
}

void AuditRawRegistration() {
    UINT count = 0;
    bool owned = false;
    if (GetRegisteredRawInputDevices(nullptr, &count, sizeof(RAWINPUTDEVICE)) != UINT(-1) && count <= 64) {
        std::vector<RAWINPUTDEVICE> devices(count);
        if (count && GetRegisteredRawInputDevices(devices.data(), &count, sizeof(RAWINPUTDEVICE)) != UINT(-1)) {
            for (const auto& device : devices)
                if (device.usUsagePage == 1 && device.usUsage == 6 && device.hwndTarget == g_inputWindow &&
                    device.dwFlags == RIDEV_INPUTSINK) owned = true;
        }
    }
    if (!owned) {
        InterlockedExchange(&g_rawAvailable, 0);
        RAWINPUTDEVICE device{1, 6, RIDEV_INPUTSINK, g_inputWindow};
        owned = g_inputWindow && RegisterRawInputDevices(&device, 1, sizeof(device));
        if (!owned) LogErr("HOTKEY", "Keyboard raw-input ownership repair failed (%lu).", GetLastError());
        else Log("HOTKEY", "Keyboard raw-input sink ownership restored.");
    }
    InterlockedExchange(&g_rawAvailable, owned ? 1 : 0);
}

LRESULT CALLBACK InputWindowProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_INPUT) {
        RAWINPUT raw{};
        UINT size = sizeof(raw);
        if (GetRawInputData(reinterpret_cast<HRAWINPUT>(lp), RID_INPUT, &raw, &size, sizeof(RAWINPUTHEADER)) !=
                UINT(-1) &&
            raw.header.dwType == RIM_TYPEKEYBOARD && raw.data.keyboard.VKey < 255 &&
            raw.data.keyboard.MakeCode != 0xff &&
            raw.data.keyboard.ExtraInformation != static_cast<ULONG>(kInjectTag)) {
            const auto &key = raw.data.keyboard;
            const bool down = !(key.Flags & RI_KEY_BREAK);
            KBDLLHOOKSTRUCT kb{};
            kb.scanCode = key.MakeCode ? key.MakeCode : MapVirtualKeyW(key.VKey, MAPVK_VK_TO_VSC);
            kb.flags = (key.Flags & RI_KEY_E0) ? LLKHF_EXTENDED : 0;
            kb.vkCode = ResolveVk(key.VKey, kb.scanCode, kb.flags & LLKHF_EXTENDED);
            kb.time = static_cast<DWORD>(GetMessageTime());
            g_rawSamples[kb.vkCode].store((uint64_t(kb.time) << 2) | 2 | (down ? 1 : 0), std::memory_order_release);
            if (!Collect(kb, down, true))
                InterlockedIncrement(&g_enqueueFailures);
        }
        // Required for RIM_INPUT cleanup, harmless for RIM_INPUTSINK.
        return DefWindowProcW(hwnd, msg, wp, lp);
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

void CALLBACK WatchdogProc(HWND, UINT, UINT_PTR, DWORD) {
    const auto now = GetTickCount64();
    InterlockedExchange(&g_heartbeat, static_cast<LONG>(now));
    if (!g_kbdHook || now - g_lastInstallMs >= 15000)
        InterlockedExchange(&g_repairPending, 1);
    if (InterlockedCompareExchange(&g_repairPending, 0, 0) && g_repairBudget.Take(now)) {
        InterlockedExchange(&g_repairPending, 0);
        RepairHooks();
    }
}
void CALLBACK RawWatchdog(HWND, UINT, UINT_PTR, DWORD) {
    const auto now = GetTickCount64();
    InterlockedExchange(&g_rawHeartbeat, static_cast<LONG>(now));
    static uint64_t last = 0;
    if (now - last >= 1000) {
        last = now;
        AuditRawRegistration();
    }
}
DWORD WINAPI RawThreadProc(LPVOID) {
    MSG msg;
    PeekMessageW(&msg, nullptr, WM_USER, WM_USER, PM_NOREMOVE);
    InterlockedExchange(&g_rawHeartbeat, static_cast<LONG>(GetTickCount()));
    WNDCLASSW wc{};
    wc.lpfnWndProc = InputWindowProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"EclipseJavaKeyboardHealth";
    RegisterClassW(&wc);
    g_inputWindow =
        CreateWindowExW(0, wc.lpszClassName, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, wc.hInstance, nullptr);
    AuditRawRegistration();
    SetMouseHook(true);
    const auto timer = SetTimer(nullptr, 0, 100, RawWatchdog);
    SetEvent(g_rawReadyEvent);
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        InterlockedExchange(&g_rawHeartbeat, static_cast<LONG>(GetTickCount()));
        if (msg.message == kMouseHookMessage) {
            if (msg.wParam == 2)
                SetMouseHook(false);
            SetMouseHook(true);
            continue;
        }
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    if (timer)
        KillTimer(nullptr, timer);
    if (g_mouseHook)
        UnhookWindowsHookEx(g_mouseHook);
    g_mouseHook = nullptr;
    RAWINPUTDEVICE remove{1, 6, RIDEV_REMOVE, nullptr};
    RegisterRawInputDevices(&remove, 1, sizeof(remove));
    if (g_inputWindow)
        DestroyWindow(g_inputWindow);
    g_inputWindow = nullptr;
    UnregisterClassW(wc.lpszClassName, wc.hInstance);
    InterlockedExchange(&g_rawAvailable, 0);
    return 0;
}
DWORD WINAPI HookThreadProc(LPVOID) {
    InterlockedExchange(&g_heartbeat, static_cast<LONG>(GetTickCount()));
    MSG msg;
    PeekMessageW(&msg, nullptr, WM_USER, WM_USER, PM_NOREMOVE);
    ResetFilter();
    g_repairBudget.Reset();
    InstallHooksInternal();
    InterlockedExchange(&g_installed, g_kbdHook ? 1 : 0);
    WNDCLASSW wc{};
    wc.lpfnWndProc = DefWindowProcW;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"EclipseJavaKeyboardHook";
    RegisterClassW(&wc);
    HWND diagnostic =
        CreateWindowExW(0, wc.lpszClassName, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, wc.hInstance, nullptr);
    g_reinstallTimer = SetTimer(nullptr, 0, 100, WatchdogProc);
    SetEvent(g_hookReadyEvent);
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        InterlockedExchange(&g_heartbeat, static_cast<LONG>(GetTickCount()));
        if (msg.message == kReinstallMessage || msg.message == kResyncMessage) {
            if (msg.message == kResyncMessage)
                ResetFilter();
            g_repairBudget.Reset();
            RepairHooks();
            continue;
        }
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    if (g_reinstallTimer)
        KillTimer(nullptr, g_reinstallTimer);
    g_reinstallTimer = 0;
    if (g_kbdHook)
        UnhookWindowsHookEx(g_kbdHook);
    g_kbdHook = nullptr;
    DestroyWindow(diagnostic);
    UnregisterClassW(wc.lpszClassName, wc.hInstance);
    InterlockedExchange(&g_installed, 0);
    return 0;
}
void CALLBACK InputPump(HWND, UINT, UINT_PTR, DWORD) { DrainInput(); }
void CALLBACK WorkerMonitorProc(HWND, UINT, UINT_PTR, DWORD) {
    static LONG seenEnqueueFailures = 0;
    const LONG failures = EnqueueFailures();
    if (failures != seenEnqueueFailures) {
        seenEnqueueFailures = failures;
        overlay::QueueDraw(); // publish shared/degraded routing after UI recovery
    }
    const bool responsive = IsWorkerResponsive();
    // This timer belongs to the UI, independently of the input worker's timers.
    if (responsive != g_workerWasResponsive) {
        g_workerWasResponsive = responsive;
        if (!responsive) {
            // Raw collection continues independently; preserve its held-key state.
            if (InterlockedCompareExchange(&g_typingTarget, 0, 0))
                InterlockedExchange(&g_sharedTyping, 1);
            if (g_hookThread)
                CancelSynchronousIo(g_hookThread); // never kill a thread
            Retry();
            LogErr("HOTKEY", "Input worker heartbeat lost; UI show/hide fallback remains independent.");
        } else
            Log("HOTKEY", "Input worker heartbeat recovered; stale queued transitions discarded.");
        overlay::QueueDraw();
    }
    if (!InterlockedCompareExchange(&g_stopping, 0, 0) &&
        (!g_hookThread || WaitForSingleObject(g_hookThread, 0) == WAIT_OBJECT_0) &&
        g_workerRestartBudget.Take(GetTickCount64())) {
        // Restart only after confirmed thread exit. A stalled live worker still
        // owns state and must never race a replacement using the same objects.
        if (g_hookThread)
            CloseHandle(g_hookThread);
        ResetEvent(g_hookReadyEvent);
        g_hookThread = CreateThread(nullptr, 0, HookThreadProc, nullptr, 0, &g_hookThreadId);
        g_restartPending = g_hookThread != nullptr;
        Log("HOTKEY", "Exited input worker restart %s.", g_hookThread ? "started" : "failed");
    }
    if (g_restartPending && WaitForSingleObject(g_hookReadyEvent, 0) == WAIT_OBJECT_0) {
        g_restartPending = false;
        // Preserve the UI's selected field, using shared routing after a break
        // in input continuity until the user explicitly reselects exclusive.
        if (input::GetTypingTarget() == input::TypingTarget::Overlay)
            SetTypingTarget(2);
        overlay::QueueDraw();
    }
    if (!InterlockedCompareExchange(&g_stopping, 0, 0) &&
        (!g_rawThread || WaitForSingleObject(g_rawThread, 0) == WAIT_OBJECT_0) &&
        g_rawRestartBudget.Take(GetTickCount64())) {
        if (g_rawThread)
            CloseHandle(g_rawThread);
        ResetEvent(g_rawReadyEvent);
        g_rawThread = CreateThread(nullptr, 0, RawThreadProc, nullptr, 0, &g_rawThreadId);
    }
    // Retry registration conflicts after the other app releases the chord.
    static DWORD lastRegistration = 0;
    const DWORD now = GetTickCount();
    if (!g_fallbackRegistered && now - lastRegistration >= 1000) {
        lastRegistration = now;
        RegisterFallback();
    }
}

} // namespace

void DrainInput() {
    static bool draining = false;
    if (draining)
        return;
    struct DrainScope {
        bool &active;
        DrainScope(bool &value) : active(value) { active = true; }
        ~DrainScope() { active = false; }
    } scope(draining);
    InterlockedExchange(&g_wakePending, 0);
    NativeEvent hook, raw, event;
    bool waitingForRaw = false;
    for (unsigned count = 0; count < 128; ++count) {
        const bool hasHook = g_hookQueue.Peek(&hook), hasRaw = g_rawQueue.Peek(&raw);
        if (!hasHook && !hasRaw)
            break;
        const bool fromRaw = hasRaw && (!hasHook || static_cast<LONG>(raw.key.time - hook.key.time) < 0);
        // Independent collectors can be scheduled in either order. Give the
        // hook observation a short bounded grace before declaring raw-only loss.
        if (fromRaw && GetTickCount64() - raw.captured < 16) {
            waitingForRaw = true;
            break;
        }
        if (fromRaw)
            g_rawQueue.Pop(&event);
        else
            g_hookQueue.Pop(&event);
        if (GetTickCount64() - event.captured > keyboard_queue::Delivery::kMaxAgeMs)
            continue;
        if (IsStale(event.key.time))
            continue;
        auto receipt = g_stream.Observe(fromRaw ? keyboard_stream::Source::Raw : keyboard_stream::Source::Hook,
                                        event.key.vkCode, event.down, event.key.time, GetTickCount64());
        if (fromRaw) {
            g_health.Raw(HealthVk(event.key.vkCode), event.down, GetTickCount64());
            if (!receipt.duplicate) {
                SetAvailable(false, true);
                InterlockedExchange(&g_repairPending, 1);
            }
        }
        ProcessKey(&event.key, event.down, fromRaw, receipt, event.generation, event.captured, event.source);
    }
    if (g_health.Missing(GetTickCount64())) {
        SetAvailable(false, true);
        g_health.Reset();
        InterlockedExchange(&g_repairPending, 1);
    }
    unsigned remaining = 0;
    for (unsigned i = 0; i < g_pendingFallbackCount; ++i) {
        const auto pending = g_pendingFallback[i];
        if (waitingForRaw || GetTickCount64() - pending.captured < 50) {
            g_pendingFallback[remaining++] = pending;
            continue;
        }
        auto receipt =
            g_stream.Observe(keyboard_stream::Source::Hotkey, pending.vk, true, pending.time, GetTickCount64());
        if (!IsLocked() && !g_stream.ActionHandled(receipt)) {
            g_stream.HandleAction(receipt);
            Dispatch(pending.action);
        }
    }
    g_pendingFallbackCount = remaining;
    input_delivery::Pump();
    if (!waitingForRaw && g_hookQueue.Size() && !InterlockedExchange(&g_wakePending, 1))
        if (!PostMessageW(g_target, WM_CRONQ_INPUT_DRAIN, 0, 0))
            InterlockedExchange(&g_wakePending, 0);
}

void UpdateOverlayRect(int left, int top, int right, int bottom) {
    InterlockedExchange(&g_rectLeft, left);
    InterlockedExchange(&g_rectTop, top);
    InterlockedExchange(&g_rectRight, right);
    InterlockedExchange(&g_rectBottom, bottom);
}

void SetTypingTarget(int target) {
    InterlockedExchange(&g_mirrorTyping, target == 3 ? 1 : 0);
    InterlockedExchange(&g_sharedTyping, target && (target >= 2 || !IsHookInstalled()) ? 1 : 0);
    InterlockedExchange(&g_typingTarget, target ? 1 : 0);
    if (g_rawThreadId)
        PostThreadMessageW(g_rawThreadId, kMouseHookMessage, 0, 0);
    SyncOsHotkeys();
}

void SetClipboardShield(bool enabled) { InterlockedExchange(&g_shieldEnabled, enabled ? 1 : 0); }

bool IsSharedTyping() { return InterlockedCompareExchange(&g_sharedTyping, 0, 0) != 0; }
bool IsMirrorTyping() { return InterlockedCompareExchange(&g_mirrorTyping, 0, 0) != 0; }
LONG ForwardedKeyDowns() { return InterlockedCompareExchange(&g_forwardedDowns, 0, 0); }
LONG RawForwardedKeyDowns() { return InterlockedCompareExchange(&g_rawForwardedDowns, 0, 0); }
LONG EnqueueFailures() { return InterlockedCompareExchange(&g_enqueueFailures, 0, 0); }

bool IsWorkerResponsive() {
    return g_hookThread && WaitForSingleObject(g_hookThread, 0) == WAIT_TIMEOUT &&
           static_cast<DWORD>(GetTickCount() - static_cast<DWORD>(InterlockedCompareExchange(&g_heartbeat, 0, 0))) <
               1500;
}
bool IsHookInstalled() { return IsWorkerResponsive() && InterlockedCompareExchange(&g_installed, 0, 0) != 0; }
bool IsRawWorkerResponsive() {
    return g_rawThread && WaitForSingleObject(g_rawThread, 0) == WAIT_TIMEOUT &&
           static_cast<DWORD>(GetTickCount() - static_cast<DWORD>(InterlockedCompareExchange(&g_rawHeartbeat, 0, 0))) <
               1500;
}
bool IsRawMonitorAvailable() {
    return IsRawWorkerResponsive() && InterlockedCompareExchange(&g_rawAvailable, 0, 0) != 0;
}
bool IsToggleFallbackAvailable() { return InterlockedCompareExchange(&g_fallbackAvailable, 0, 0) != 0; }

void OnFallbackHotkey(WPARAM id, LPARAM chord) {
    const DWORD vk = static_cast<DWORD>(HIWORD(chord));
    const UINT mods = LOWORD(chord);
    if (IsLocked()) return;
    Id matched = Id::None;
    for (const auto& slot : g_osHotkeys) {
        if (slot.id == static_cast<int>(id) && slot.vk == vk && slot.mods == mods) {
            matched = slot.action;
            break;
        }
    }
    if (matched == Id::None) return;
    if (g_pendingFallbackCount < g_pendingFallback.size())
        g_pendingFallback[g_pendingFallbackCount++] = {matched, vk, static_cast<DWORD>(GetMessageTime()), GetTickCount64()};
}

bool TakeAction(UINT_PTR token, Id *action, HWND *source) {
    WPARAM value = 0;
    LPARAM origin = 0;
    if (!g_actions.Take(g_target, token, &value, &origin))
        return false;
    *action = static_cast<Id>(value);
    *source = reinterpret_cast<HWND>(origin);
    return true;
}

bool IsLocked() { return InterlockedCompareExchange(&g_locked, 0, 0) != 0; }

void SetKillPending(bool pending) {
    InterlockedExchange(&g_killPending, pending ? 1 : 0);
    SyncOsHotkeys();
}

bool CapsLockOn() { return InterlockedCompareExchange(&g_capsLock, 0, 0) != 0; }

void Reinstall() {
    input_delivery::Boundary();
    ResyncKeyState();
    g_health.Reset();
    g_stream.Reset();
    g_appliedEpoch = static_cast<DWORD>(GetTickCount());
    for (auto &sample : g_rawSamples)
        sample.store(0, std::memory_order_release);
    // Called after unlock / resume: key releases during the lock screen were never seen.
    if (g_hookThreadId)
        PostThreadMessageW(g_hookThreadId, kResyncMessage, 0, 0);
}

void Retry() {
    if (g_hookThreadId)
        PostThreadMessageW(g_hookThreadId, kReinstallMessage, 0, 0);
}

void RechainHooksOnForegroundChange() {
    static uint64_t s_lastRechainMs = 0;
    const uint64_t now = GetTickCount64();
    if (now - s_lastRechainMs < 500)
        return;
    s_lastRechainMs = now;
    if (g_hookThreadId)
        PostThreadMessageW(g_hookThreadId, kReinstallMessage, 0, 0);
}

void SetOverlayVisible(bool visible) {
    if (InterlockedExchange(&g_overlayVisible, visible ? 1 : 0) == (visible ? 1 : 0))
        return;
    if (g_rawThreadId)
        PostThreadMessageW(g_rawThreadId, kMouseHookMessage, visible ? 1 : 0, 0);
    SyncOsHotkeys();
}

void ReloadKeys() {
    const AppConfig &cfg = config::Get();
    InterlockedExchange(&g_vk[(int)Id::Toggle], static_cast<LONG>(VkFromChar(cfg.toggleKey ? cfg.toggleKey : 'x')));
    InterlockedExchange(&g_vk[(int)Id::Ghost], static_cast<LONG>(VkFromChar(cfg.ghostKey ? cfg.ghostKey : 'g')));
    InterlockedExchange(&g_vk[(int)Id::OpacityDec], static_cast<LONG>('A'));
    InterlockedExchange(&g_vk[(int)Id::OpacityInc], static_cast<LONG>('S'));
    InterlockedExchange(&g_vk[(int)Id::Fullscreen], static_cast<LONG>('F'));
    InterlockedExchange(&g_vk[(int)Id::DefaultSize], static_cast<LONG>('D'));
    InterlockedExchange(&g_vk[(int)Id::Snap], static_cast<LONG>(VkFromChar(cfg.snapKey ? cfg.snapKey : 'p')));
    InterlockedExchange(&g_vk[(int)Id::SnapWgc], static_cast<LONG>('O'));
    InterlockedExchange(&g_vk[(int)Id::Mode], static_cast<LONG>(VkFromChar(cfg.modeKey ? cfg.modeKey : 'm')));

    if (g_hookThread)
        RegisterFallback(); // ReloadKeys is called on the UI thread

    Log("HOTKEY",
        "Hotkeys: Alt+%c toggle, Alt+%c ghost, Alt+A/S opacity, Alt+F fullscreen, Alt+D default size, "
        "Alt+%c snap, Alt+O WGC monitor, Alt+Shift+O WGC window, Alt+%c mode; Ctrl+Alt+C/V selected-text "
        "copy/paste.",
        (char)toupper(cfg.toggleKey), (char)toupper(cfg.ghostKey), (char)toupper(cfg.snapKey),
        (char)toupper(cfg.modeKey));
}

bool Init(HWND target) {
    g_target = target;
    InterlockedExchange(&g_stopping, 0);
    ReloadKeys();
    ResyncKeyState();
    g_stream.Reset();
    g_health.Reset();
    g_pendingFallbackCount=0;
    g_hookQueue.Reset();
    g_rawQueue.Reset();
    g_rawReadyEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    g_rawThread = g_rawReadyEvent ? CreateThread(nullptr, 0, RawThreadProc, nullptr, 0, &g_rawThreadId) : nullptr;
    if (!g_rawThread || WaitForSingleObject(g_rawReadyEvent, 2000) != WAIT_OBJECT_0) {
        Cleanup();
        return false;
    }

    g_hookReadyEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!g_hookReadyEvent) {
        Cleanup();
        return false;
    }
    g_hookThread = CreateThread(nullptr, 0, HookThreadProc, nullptr, 0, &g_hookThreadId);
    if (!g_hookThread) {
        LogErr("HOTKEY", "Failed to create hook worker thread (%lu).", GetLastError());
        CloseHandle(g_hookReadyEvent);
        g_hookReadyEvent = nullptr;
        Cleanup();
        return false;
    }

    DWORD wait = WaitForSingleObject(g_hookReadyEvent, 2000);
    if (wait != WAIT_OBJECT_0) {
        LogErr("HOTKEY", "Hook worker thread initialization timed out or failed.");
        Cleanup();
        return false;
    }

    // A transient keyboard installation failure must not remove the user's
    // working mouse controls and OS fallback. The watchdog will retry.
    RegisterFallback();
    SetTimer(g_target, kInputPumpTimer, 10, InputPump);
    g_workerWasResponsive = true;
    if (!SetTimer(g_target, kWorkerMonitorTimer, 200, WorkerMonitorProc))
        LogErr("HOTKEY", "Independent input-worker monitor unavailable (%lu).", GetLastError());
    Log("HOTKEY", "Keyboard worker ready (hook=%s, raw monitor=%s, OS toggle=%s).",
        IsHookInstalled() ? "ready" : "unavailable", IsRawMonitorAvailable() ? "on" : "off",
        IsToggleFallbackAvailable() ? "on" : "off");
    return true;
}

void Cleanup() {
    KillTimer(g_target, kWorkerMonitorTimer);
    KillTimer(g_target, kInputPumpTimer);
    UnregisterAllOsHotkeys();
    InterlockedExchange(&g_stopping, 1);
    InterlockedExchange(&g_typingTarget, 0);
    if (g_hookThread) {
        PostThreadMessageW(g_hookThreadId, WM_QUIT, 0, 0);
        if (WaitForSingleObject(g_hookThread, 2000) != WAIT_OBJECT_0) {
            LogErr("HOTKEY", "Hook thread did not stop within 2s; retaining its synchronization objects until process "
                             "exit");
            return;
        }
        CloseHandle(g_hookThread);
        g_hookThread = nullptr;
        g_hookThreadId = 0;
    }
    if (g_hookReadyEvent) {
        CloseHandle(g_hookReadyEvent);
        g_hookReadyEvent = nullptr;
    }
    if (g_rawThread) {
        if (WaitForSingleObject(g_rawThread, 0) == WAIT_TIMEOUT)
            PostThreadMessageW(g_rawThreadId, WM_QUIT, 0, 0);
        if (WaitForSingleObject(g_rawThread, 2000) != WAIT_OBJECT_0)
            return;
        CloseHandle(g_rawThread);
        g_rawThread = nullptr;
        g_rawThreadId = 0;
    }
    if (g_rawReadyEvent) {
        CloseHandle(g_rawReadyEvent);
        g_rawReadyEvent = nullptr;
    }
    g_actions.Clear();
    Log("HOTKEY", "Hooks cleaned up.");
}

void Dispatch(Id id, HWND source) {
    if ((id == Id::GodCopy || id == Id::GodPaste) && (!source || GetForegroundWindow() != source)) {
        overlay::ShowToast("God-copy: focus changed before shortcut was handled");
        return;
    }
    if (id <= Id::None || id >= Id::Count)
        return;
    // A normal shortcut may already be queued when the hook enters the locked state.
    if (IsLocked() && id >= Id::Toggle && id <= Id::LmStop)
        return;
    if (IsLayoutHotkey(id) && !overlay::IsVisible() &&
        !(id == Id::Mode && input::GetTypingTarget() == input::TypingTarget::Overlay))
        return;
    int64_t now = NowUs();
    if (now - g_lastTriggerUs[(int)id] < DedupeUs(id)) {
        Log("HOTKEY", "Deduped %s (<%lld ms since last trigger)", Describe(id),
            (long long)(DedupeUs(id) / 1000));
        return;
    }
    g_lastTriggerUs[(int)id] = now;
    Log("HOTKEY", "%s", Describe(id));

    switch (id) {
        case Id::LmStart:
            lm::StartSelected();
            break;
        case Id::LmStop:
            overlay::ConfirmLmAction("stop", lm::Stop);
            break;
        case Id::Toggle:
            overlay::Toggle();
            break;
        case Id::Ghost:
            input::ToggleGhostMode();
            break;
        case Id::OpacityDec:
            overlay::SetOpacity(overlay::GetOpacity() - 0.10);
            break;
        case Id::OpacityInc:
            overlay::SetOpacity(overlay::GetOpacity() + 0.10);
            break;
        case Id::Fullscreen:
            overlay::SetFullscreen();
            break;
        case Id::DefaultSize:
            overlay::SetDefaultSize();
            break;
        case Id::Mode:
            input::ToggleTypingTarget();
            break;
        case Id::Snap:
            snap::Run();
            break;
        case Id::SnapWgc:
            snap::RunExperimental();
            break;
        case Id::SnapWgcWindow:
            snap::RunExperimentalWindow();
            break;
        case Id::Camouflage:
            if (!theme::ToggleCamouflage()) overlay::ShowToast("Could not save appearance");
            break;
        case Id::Tone:
            if (!theme::ToggleTone()) overlay::ShowToast("Could not save appearance");
            break;
        case Id::DockLeft:
        case Id::DockRight:
            overlay::DockBottom(id==Id::DockRight);
            break;
        case Id::GodCopy:
            god_copy::Copy();
            break;
        case Id::GodPaste:
            god_copy::Paste();
            break;
        case Id::Lock:
            InterlockedExchange(&g_locked, 1);
            SyncOsHotkeys();
            god_copy::Cleanup();
            input::ReleaseGrab();
            overlay::HideImmediately();
            break;
        case Id::Unlock:
            overlay::Show();
            overlay::ShowToast("Unlocked");
            break;
        case Id::KillPrompt:
            killswitch::ShowPrompt();
            break;
        case Id::KillConfirm:
            killswitch::Confirm();
            break;
        case Id::KillCancel:
            killswitch::Dismiss();
            break;
        default:
            break;
    }
}

} // namespace hotkey
}  // namespace cronq
