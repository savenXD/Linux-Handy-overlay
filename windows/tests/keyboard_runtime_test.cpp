// Run against an isolated System Updater daemon on an interactive Windows desktop.
// Faults are confined to this fixture's hooks, which are always removed on exit.
#include "common.h"
#include "ipc.h"
#include <cstdio>
#include <cstdlib>

namespace {
HANDLE ready = nullptr, worker = nullptr;
DWORD workerId = 0;
volatile LONG consume = 0;
HHOOK blocker = nullptr;

LRESULT CALLBACK BrokenHook(int code, WPARAM wp, LPARAM lp) {
    if (code < 0) return CallNextHookEx(nullptr, code, wp, lp);
    const LONG mode = InterlockedCompareExchange(&consume, 0, 0);
    const auto* key = reinterpret_cast<const KBDLLHOOKSTRUCT*>(lp);
    if (mode == 2) {
        if (key->vkCode == VK_MENU || key->vkCode == VK_LMENU || key->vkCode == VK_RMENU) return 1;
        return CallNextHookEx(nullptr, code, wp, lp);
    }
    if (mode == 3 && key->vkCode != 'X') return CallNextHookEx(nullptr, code, wp, lp);
    // Model both kinds of bad neighbour: skip the rest of the chain but allow
    // Windows input, or consume input completely before System Updater sees it.
    return mode == 1 ? 1 : 0;
}
DWORD WINAPI BlockThread(void*) {
    MSG msg;
    PeekMessageW(&msg, nullptr, WM_USER, WM_USER, PM_NOREMOVE);
    blocker = SetWindowsHookExW(WH_KEYBOARD_LL, BrokenHook, GetModuleHandleW(nullptr), 0);
    SetEvent(ready);
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) DispatchMessageW(&msg);
    if (blocker) UnhookWindowsHookEx(blocker);
    blocker = nullptr;
    return 0;
}
bool StartBlocker(int mode) {
    InterlockedExchange(&consume, mode);
    ready = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    worker = CreateThread(nullptr, 0, BlockThread, nullptr, 0, &workerId);
    return ready && worker && WaitForSingleObject(ready, 2000) == WAIT_OBJECT_0 && blocker;
}
void StopBlocker() {
    if (worker) {
        PostThreadMessageW(workerId, WM_QUIT, 0, 0);
        WaitForSingleObject(worker, 2000);
        CloseHandle(worker);
        worker = nullptr;
    }
    if (ready) { CloseHandle(ready); ready = nullptr; }
}
void Pump(DWORD ms) {
    const auto until = GetTickCount64() + ms;
    do {
        MSG msg;
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        Sleep(2);
    } while (GetTickCount64() < until);
}
std::string Command(const char* command) {
    std::string reply;
    return cronq::ipc::Send(command, &reply) ? reply : "IPC_FAILED";
}
bool Has(const char* field) { return Command("STATUS").find(field) != std::string::npos; }
long Metric(const char* field) {
    const auto status = Command("STATUS");
    const auto offset = status.find(std::string(field) + "=");
    return offset == std::string::npos ? -1 : std::strtol(status.c_str() + offset + std::string(field).size() + 1, nullptr, 10);
}
void Key(WORD vk, bool down) {
    INPUT key{};
    key.type = INPUT_KEYBOARD;
    key.ki.wVk = vk;
    key.ki.dwFlags = down ? 0 : KEYEVENTF_KEYUP;
    SendInput(1, &key, sizeof(key));
    Pump(40);
}
void Alt(WORD vk) {
    Key(VK_MENU, true); Key(vk, true); Key(vk, false); Key(VK_MENU, false);
    Pump(300);
}
}
int main() {
    HWND overlay = FindWindowW(L"SystemUpdaterOverlayWindow", nullptr);
    if (!overlay || !Has("LOCKED=FALSE") || !Has("RAW_MONITOR=TRUE")) {
        std::puts("FAIL: requires unlocked isolated daemon with default Alt+X and raw keyboard support");
        return 1;
    }
    int failures = 0;
    auto check = [&](const char* name, bool ok) {
        std::printf("%s %s\n", ok ? "PASS" : "FAIL", name);
        if (!ok) ++failures;
    };
    WNDCLASSW wc{};
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpfnWndProc = DefWindowProcW;
    wc.lpszClassName = L"System UpdaterKeyboardConflictFixture";
    RegisterClassW(&wc);
    HWND first = CreateWindowW(wc.lpszClassName, L"Keyboard fixture A", WS_OVERLAPPEDWINDOW,
                               50, 50, 300, 200, nullptr, nullptr, wc.hInstance, nullptr);
    HWND second = CreateWindowW(wc.lpszClassName, L"Keyboard fixture B", WS_OVERLAPPEDWINDOW,
                                400, 50, 300, 200, nullptr, nullptr, wc.hInstance, nullptr);
    HWND editor = CreateWindowW(L"EDIT", L"", WS_CHILD | WS_VISIBLE, 0, 0, 260, 100,
                                first, nullptr, wc.hInstance, nullptr);
    ShowWindow(first, SW_SHOW); SetForegroundWindow(first); SetFocus(editor); Pump(1300);
    Command("SHOW"); Command("MODE overlay");
    check("routing starts active", Has("GRAB=ACTIVE"));
    if (!StartBlocker(false)) { StopBlocker(); return 1; }
    // A letter, not a shortcut, must trigger shared fallback and be retained.
    const long before = Metric("KEY_EVENTS"), rawBefore = Metric("RAW_KEY_EVENTS");
    SetWindowTextW(editor, L"");
    Key('Q', true); Key('Q', false); Pump(100);
    check("first missed letter switches to shared typing", Has("TARGET=OVERLAY") && Has("GRAB=SHARED"));
    check("first missed letter is forwarded once through raw input",
          Metric("KEY_EVENTS") == before + 1 && Metric("RAW_KEY_EVENTS") == rawBefore + 1);
    wchar_t text[64]{}; GetWindowTextW(editor, text, 64);
    check("shared fallback also leaves the key in the external app", std::wstring(text) == L"q");
    const long heldBefore = Metric("KEY_EVENTS");
    Key('B', true); Key('B', true); Key('B', true); Key('B', false); Pump(100);
    check("shared held-key repeats reach overlay exactly once each", Metric("KEY_EVENTS") == heldBefore + 3);
    GetWindowTextW(editor, text, 64);
    check("shared held-key repeats also reach external editor", std::wstring(text) == L"qbbb");
    // One SendInput batch can give many events the same timestamp. Repeated
    // letters and source delivery batching must not collapse or duplicate them.
    INPUT burst[600]{};
    for (int i = 0; i < 600; ++i) {
        burst[i].type = INPUT_KEYBOARD;
        burst[i].ki.wVk = 'J';
        burst[i].ki.dwFlags = (i & 1) ? KEYEVENTF_KEYUP : 0;
    }
    const long burstBefore = Metric("KEY_EVENTS");
    SendInput(600, burst, sizeof(INPUT)); Pump(800);
    check("batched repeated letters are neither duplicated nor dropped", Metric("KEY_EVENTS") == burstBefore + 300);
    Alt('X');
    check("show/hide survives an upstream hook that skips System Updater", Has("VISIBLE=FALSE"));
    check("hide retains shared typing", Has("TARGET=OVERLAY") && Has("GRAB=SHARED"));
    StopBlocker();
    const long recovered = Metric("KEY_EVENTS");
    Key('Z', true); Key('Z', false); Pump(100);
    check("keyboard callback confirms recovery", Has("KEYBOARD=READY"));
    check("hook plus raw deliver a recovered letter only once", Metric("KEY_EVENTS") == recovered + 1);
    check("recovery retains shared typing until explicitly released", Has("GRAB=SHARED"));
    Command("MODE normal");
    // Let the repair budget replenish; the next phase must test a foreground
    // transition, not accidentally depend on the 15-second periodic refresh.
    Pump(10000);
    Command("SHOW");
    if (!StartBlocker(true)) { StopBlocker(); return 1; }
    Alt('X');
    check("raw show/hide survives a consuming hook", Has("VISIBLE=FALSE"));
    Command("SHOW");
    ShowWindow(second, SW_SHOW); SetForegroundWindow(second); Pump(1300);
    check("external fixture B has foreground focus", GetForegroundWindow() == second);
    Alt('X');
    check("show/hide still works after competing foreground changes", Has("VISIBLE=FALSE"));
    check("repair preserves external foreground focus", GetForegroundWindow() == second);
    StopBlocker();
    Command("SHOW");
    if (!StartBlocker(2)) { StopBlocker(); return 1; }
    Alt('X');
    check("raw-only Alt combines with hook-delivered X", Has("VISIBLE=FALSE"));
    StopBlocker();
    Command("SHOW");
    if (!StartBlocker(3)) { StopBlocker(); return 1; }
    Alt('K');
    Key(VK_MENU, true); Key('K', true); Key('X', true);
    Key('X', false); Key('K', false); Key(VK_MENU, false); Pump(300);
    check("unlock combines hook-delivered K with raw-only X", Has("LOCKED=FALSE"));
    Alt('K');
    Key(VK_MENU, true); Key('X', true); Key('K', true);
    Key('K', false); Key('X', false); Key(VK_MENU, false); Pump(300);
    check("reverse unlock combines raw-only X with hook-delivered K", Has("LOCKED=FALSE"));
    StopBlocker();
    // Simulate Shell's notifications to verify the mouse recovery callback,
    // including that it never bypasses the temporary lock. Real tray clicks are
    // a separate native acceptance step.
    Command("HIDE");
    PostMessageW(overlay, WM_APP + 45, 1, WM_LBUTTONUP); Pump(100);
    check("tray notification shows a hidden overlay", Has("VISIBLE=TRUE"));
    Alt('K');
    PostMessageW(overlay, WM_APP + 45, 1, WM_RBUTTONUP); Pump(100);
    check("mouse repair respects lock", Has("LOCKED=TRUE") && Has("VISIBLE=FALSE"));
    Key(VK_MENU, true); Key('K', true); Key('X', true);
    Key('X', false); Key('K', false); Key(VK_MENU, false); Pump(300);
    check("unlock still works after mouse repair", Has("LOCKED=FALSE"));
    Command("MODE normal"); Command("SHOW");
    DestroyWindow(first); DestroyWindow(second);
    UnregisterClassW(wc.lpszClassName, wc.hInstance);
    std::printf("keyboard_runtime_test: %d failure(s)\n", failures);
    return failures ? 1 : 0;
}
