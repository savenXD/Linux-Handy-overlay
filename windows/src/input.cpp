#include "input.h"
#include "input_delivery.h"

#include "hotkey.h"
#include "chat_view.h"
#include "overlay.h"

namespace cronq {
namespace input {

namespace {

bool g_labSearchTyping = false;
bool g_mirrorMode = false;
TypingTarget g_target = TypingTarget::None;
GhostMode g_ghost = GhostMode::Off;
GrabStatus g_grabStatus = GrabStatus::None;
}  // namespace

bool Init(HWND) {
    g_labSearchTyping=false;
    g_mirrorMode = false;
    g_target = TypingTarget::None;
    g_ghost = GhostMode::Off;
    g_grabStatus = GrabStatus::None;
    hotkey::SetTypingTarget(0);
    hotkey::SetClipboardShield(false);
    return true;
}

void Cleanup() {
    SetTypingTarget(TypingTarget::None);
}

void ToggleTypingTarget() {
    if (g_target == TypingTarget::None) {
        SetTypingTarget(TypingTarget::Overlay);
    } else if (!g_mirrorMode) {
        SetMirrorTypingTarget();
    } else {
        SetTypingTarget(TypingTarget::None);
    }
}

TypingTarget GetTypingTarget() { return g_target; }

void SetTypingTarget(TypingTarget target) {
    // Capture only while the local search editor explicitly holds DOM focus.
    if(target==TypingTarget::Overlay && std::string(overlay::CurrentApp())=="lab" && !g_labSearchTyping)return;
    // A hidden overlay may retain routing, but cannot start a new capture.
    if (target == TypingTarget::Overlay &&
        ((!overlay::IsVisible() && g_target != TypingTarget::Overlay) || hotkey::IsLocked() ||
         (!hotkey::IsHookInstalled() && !hotkey::IsRawMonitorAvailable()))) {
        g_grabStatus = (hotkey::IsHookInstalled() || hotkey::IsRawMonitorAvailable()) ? GrabStatus::None : GrabStatus::Failed;
        target = TypingTarget::None;
    }
    if (g_target == target) {
        overlay::QueueDraw();
        return;
    }
    input_delivery::Boundary();
    g_target = target;
    if (target == TypingTarget::Overlay) {
        g_mirrorMode = false;
        hotkey::SetClipboardShield(config::Get().shieldClipboardKeys);
        chat_view::PrepareTypingTarget();
        hotkey::SetTypingTarget(1);
        g_grabStatus = hotkey::IsSharedTyping() ? GrabStatus::Shared : GrabStatus::Active;
    } else {
        g_mirrorMode = false;
        hotkey::SetTypingTarget(0);
        hotkey::SetClipboardShield(false);
        g_grabStatus = GrabStatus::None;
    }
    Log("INPUT", "Typing target: %s", g_target == TypingTarget::Overlay ? "OVERLAY" : "NORMAL");
    overlay::QueueDraw();
}

GrabStatus GetGrabStatus() {
    if (g_target == TypingTarget::Overlay) {
        if (!hotkey::IsHookInstalled() && !hotkey::IsRawMonitorAvailable()) return GrabStatus::Failed;
        if (hotkey::IsSharedTyping()) return GrabStatus::Shared;
        return hotkey::IsHookInstalled() ? GrabStatus::Active : GrabStatus::Failed;
    }
    return g_grabStatus;
}

void ReleaseGrab() { g_labSearchTyping=false;SetTypingTarget(TypingTarget::None); }
void SetLabSearchTyping(bool active) {
    if(std::string(overlay::CurrentApp())!="lab")return;
    g_labSearchTyping=active;
    SetTypingTarget(active?TypingTarget::Overlay:TypingTarget::None);
}

void OnKeyboardUnavailable() {
    if (hotkey::IsRawMonitorAvailable()) {
        // The worker switches transport before forwarding the first missed key.
        // Preserve the selected editor and the user's request to type there.
        overlay::QueueDraw();
        return;
    }
    ReleaseGrab();
    g_grabStatus = GrabStatus::Failed;
    overlay::QueueDraw();
}

void SetSharedTypingTarget() {
    SetTypingTarget(TypingTarget::Overlay);
    if (g_target == TypingTarget::Overlay) {
        hotkey::SetClipboardShield(false);
        hotkey::SetTypingTarget(g_mirrorMode ? 3 : 2);
        g_grabStatus = GrabStatus::Shared;
        overlay::QueueDraw();
    }
}

void SetMirrorTypingTarget() {
    SetTypingTarget(TypingTarget::Overlay);
    if (g_target == TypingTarget::Overlay) {
        g_mirrorMode = true;
        hotkey::SetClipboardShield(false);
        hotkey::SetTypingTarget(3);
        g_grabStatus = GrabStatus::Shared;
        Log("INPUT", "Typing target: MIRROR (main window + overlay)");
        overlay::QueueDraw();
    }
}

bool IsMirrorMode() { return g_mirrorMode; }

GhostMode GetGhostMode() { return g_ghost; }

void SetGhostMode(GhostMode ghost) {
    if (g_ghost == ghost) return;
    g_ghost = ghost;
    if (ghost == GhostMode::On) {
        Log("INPUT", "Ghost mode ENABLED (transparent click-through).");
        if (g_target == TypingTarget::Overlay) {
            SetTypingTarget(TypingTarget::None);
        }
        overlay::SetOpacity(0.50);
        overlay::SetGhost(true);
    } else {
        Log("INPUT", "Ghost mode DISABLED (solid overlay restored).");
        overlay::SetOpacity(1.0);
        overlay::SetGhost(false);
    }
    overlay::QueueDraw();
}

void ToggleGhostMode() { SetGhostMode(g_ghost == GhostMode::Off ? GhostMode::On : GhostMode::Off); }

void OnMouseClick(bool inside) {
    if (!inside && !g_mirrorMode) ReleaseGrab();
}

}  // namespace input
}  // namespace cronq
