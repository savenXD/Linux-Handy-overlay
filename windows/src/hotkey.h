// Global Alt+<key> hotkeys and low-level keyboard/mouse hooks on a dedicated thread.
#pragma once

#include "common.h"

namespace cronq {
namespace hotkey {

enum class Id : int {
    None = 0,
    Toggle,       // Alt+X
    Ghost,        // Alt+G
    OpacityDec,   // Alt+A
    OpacityInc,   // Alt+S
    Fullscreen,   // Alt+F
    DefaultSize,  // Alt+D
    Snap,         // Alt+P
    SnapWgc,      // Alt+O: temporary Windows Graphics Capture experiment
    SnapWgcWindow, // Alt+Shift+O: foreground window via WGC
    Mode,         // Alt+M: normal app / overlay typing target
    Camouflage,   // Alt+C toggles minimal camouflage
    Tone,         // Alt+T switches Light/Dark without changing transparency
    DockLeft,     // Alt+Left Arrow: save bottom-left corner
    DockRight,    // Alt+Right Arrow: save bottom-right corner
    GodCopy,      // Ctrl+Alt+C reads selected text independently of Ctrl+C
    GodPaste,     // Ctrl+Alt+V sends the retained text
    LmStart,      // Alt+A+S starts the selected local model
    LmStop,       // Alt+A+K stops only the app-owned model process
    Lock,         // Alt+K (hide + disable every other hotkey)
    Unlock,       // Alt+K+X chord while locked
    KillPrompt,   // Alt+Shift+K
    KillConfirm,  // Enter while the kill prompt is up
    KillCancel,   // Esc while the kill prompt is up
    Count
};

bool Init(HWND target);
void Cleanup();
void ReloadKeys();  // re-read the configurable letters from config.ini

void Dispatch(Id id, HWND source = nullptr);        // UI thread: dedupe window + action
bool TakeAction(UINT_PTR token, Id* action, HWND* source); // consumes only an owned action

// Thread-safe state synchronisation for the hook worker thread
void UpdateOverlayRect(int left, int top, int right, int bottom);
void SetTypingTarget(int target);  // 0 = None, 1 = prefer exclusive, 2 = shared, 3 = mirror (black LED)
bool IsSharedTyping();
bool IsMirrorTyping();
LONG ForwardedKeyDowns();
LONG RawForwardedKeyDowns();
LONG EnqueueFailures();
void SetClipboardShield(bool enabled);
bool IsHookInstalled();
bool IsRawMonitorAvailable();
bool IsToggleFallbackAvailable();
bool IsWorkerResponsive();
bool IsRawWorkerResponsive();
void DrainInput();
void OnFallbackHotkey(WPARAM id, LPARAM chord); // UI-owned OS fallback
bool CapsLockOn();
void Reinstall();
void Retry();  // explicit mouse recovery, preserving held-key ownership
bool IsLocked();
void SetKillPending(bool pending);  // hook thread owns Enter/Esc while true
void SetOverlayVisible(bool visible);  // layout shortcuts pass through to apps while hidden
void RechainHooksOnForegroundChange();  // re-chains WH_KEYBOARD_LL to head of chain on app switch

}  // namespace hotkey
}  // namespace cronq
