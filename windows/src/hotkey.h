// Global Shift+<key> hotkeys and low-level keyboard/mouse hooks on a dedicated thread.
#pragma once

#include "common.h"

namespace cronq {
namespace hotkey {

enum class Id : int {
    None = 0,
    Toggle,       // Shift+X
    Ghost,        // Shift+G
    OpacityDec,   // Shift+A
    OpacityInc,   // Shift+S
    Fullscreen,   // Shift+F
    DefaultSize,  // Shift+D
    Snap,         // Shift+P
    SnapWgc,      // Shift+O: temporary Windows Graphics Capture experiment
    SnapWgcWindow, // Ctrl+Shift+O: foreground window via WGC
    Mode,         // Shift+M: normal app / overlay typing target
    Camouflage,   // Shift+C toggles minimal camouflage
    Tone,         // Shift+T switches Light/Dark without changing transparency
    DockLeft,     // Shift+Left Arrow: save bottom-left corner
    DockRight,    // Shift+Right Arrow: save bottom-right corner
    GodCopy,      // Ctrl+Shift+C reads selected text independently of Ctrl+C
    GodPaste,     // Ctrl+Shift+V sends the retained text
    Lock,         // Shift+K (hide + disable every other hotkey)
    Unlock,       // Shift+K+X chord while locked
    KillPrompt,   // Ctrl+Shift+K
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
void SetTypingTarget(int target);  // 0 = None, 1 = prefer exclusive, 2 = shared
bool IsSharedTyping();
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

}  // namespace hotkey
}  // namespace cronq
