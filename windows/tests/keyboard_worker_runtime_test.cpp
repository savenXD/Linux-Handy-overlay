// Own-process integration faults only; run on an isolated interactive desktop.
#include "config.h"
#include "hotkey.h"
#include "input.h"
#include "overlay.h"
#include "raise.h"
#include <cstdio>
#include <vector>

using namespace cronq;
namespace {
void Pump(DWORD ms) {
    const auto until = GetTickCount64() + ms;
    do {
        MSG msg;
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&msg); DispatchMessageW(&msg); }
        Sleep(2);
    } while (GetTickCount64() < until);
}
HWND KeyboardSink() {
    UINT count = 0;
    if (GetRegisteredRawInputDevices(nullptr, &count, sizeof(RAWINPUTDEVICE)) == UINT(-1) || count > 64) return nullptr;
    std::vector<RAWINPUTDEVICE> devices(count);
    if (!count || GetRegisteredRawInputDevices(devices.data(), &count, sizeof(RAWINPUTDEVICE)) == UINT(-1)) return nullptr;
    for (const auto& device : devices)
        if (device.usUsagePage == 1 && device.usUsage == 6 && device.dwFlags == RIDEV_INPUTSINK) return device.hwndTarget;
    return nullptr;
}
DWORD WINAPI InjectLetters(void* arg){
    const auto count=static_cast<unsigned>(reinterpret_cast<uintptr_t>(arg));
    std::vector<INPUT> keys(count*2);
    for(unsigned i=0;i<count*2;++i){keys[i].type=INPUT_KEYBOARD;keys[i].ki.wVk='Q';keys[i].ki.dwFlags=(i&1)?KEYEVENTF_KEYUP:0;}
    return SendInput(static_cast<UINT>(keys.size()),keys.data(),sizeof(INPUT));
}
DWORD WINAPI InjectOutsideClick(void* arg) {
    const auto point = *static_cast<POINT*>(arg);
    SetCursorPos(point.x, point.y);
    INPUT clicks[2]{};
    clicks[0].type = clicks[1].type = INPUT_MOUSE;
    clicks[0].mi.dwFlags = MOUSEEVENTF_LEFTDOWN;
    clicks[1].mi.dwFlags = MOUSEEVENTF_LEFTUP;
    return SendInput(2, clicks, sizeof(INPUT));
}
bool Profile() {
    wchar_t temp[MAX_PATH]{};
    if (!GetTempPathW(MAX_PATH, temp)) return false;
    const auto root = std::wstring(temp) + L"System UpdaterWorkerTest-" + std::to_wstring(GetCurrentProcessId()) +
                      L"-" + std::to_wstring(GetTickCount64());
    CreateDirectoryW(root.c_str(), nullptr);
    CreateDirectoryW((root + L"\\system-updater").c_str(), nullptr);
    FILE* config = _wfopen((root + L"\\system-updater\\config.ini").c_str(), L"wb");
    if (!config) return false;
    std::fputs("[Privacy]\nhide_from_capture = false\n", config); std::fclose(config);
    return SetEnvironmentVariableW(L"APPDATA", root.c_str()) && SetEnvironmentVariableW(L"LOCALAPPDATA", root.c_str());
}
}
int main() {
    if (FindWindowW(L"SystemUpdaterOverlayWindow", nullptr) || !Profile() || !config::Init()) return 2;
    raise::Init();
    if (!overlay::Init(true)) return 2;
    input::Init(overlay::Hwnd());
    if (!hotkey::Init(overlay::Hwnd())) return 2;
    Pump(250);
    int failures = 0;
    auto check = [&](const char* name, bool ok) { std::printf("%s %s\n", ok ? "PASS" : "FAIL", name); if (!ok) ++failures; };
    const HWND sink = KeyboardSink();
    DWORD owner = 0;
    const DWORD rawWorkerId = GetWindowThreadProcessId(sink, &owner);
    const HWND hookWindow=FindWindowExW(HWND_MESSAGE,nullptr,L"SystemUpdaterKeyboardHook",nullptr);
    DWORD hookOwner=0;const DWORD workerId=GetWindowThreadProcessId(hookWindow,&hookOwner);
    check("raw sink belongs to this fixture's input worker", sink && owner == GetCurrentProcessId() && hookOwner==owner && workerId != rawWorkerId && workerId != GetCurrentThreadId());
    // A second in-process component replaces our registration. Other processes'
    // registrations cannot do this: raw ownership is per process.
    RAWINPUTDEVICE replacement{1, 6, RIDEV_INPUTSINK, overlay::Hwnd()};
    const bool replaced = RegisterRawInputDevices(&replacement, 1, sizeof(replacement));
    Pump(1250);
    check("raw ownership is recovered after in-process replacement", replaced && KeyboardSink() == sink && hotkey::IsRawMonitorAvailable());
    HANDLE worker = owner == GetCurrentProcessId() && workerId != GetCurrentThreadId() ?
        OpenThread(THREAD_SUSPEND_RESUME, FALSE, workerId) : nullptr;
    const bool suspended = worker && SuspendThread(worker) != DWORD(-1);
    input::SetTypingTarget(input::TypingTarget::Overlay);
    const DWORD staleTime = GetTickCount();
    Pump(1800);
    check("UI independently detects a stalled input worker", suspended && !hotkey::IsWorkerResponsive() &&
          !hotkey::IsHookInstalled() && hotkey::IsRawMonitorAvailable());
    check("registered show/hide survives the stalled worker", hotkey::IsToggleFallbackAvailable());
    const auto rawBefore=hotkey::RawForwardedKeyDowns();
    HANDLE injection=CreateThread(nullptr,0,InjectLetters,reinterpret_cast<void*>(uintptr_t(1)),0,nullptr);
    const auto until=GetTickCount64()+10000;
    while(injection&&WaitForSingleObject(injection,0)==WAIT_TIMEOUT&&GetTickCount64()<until)Pump(20);
    Pump(100);
    check("independent raw collector forwards keys while hook worker is suspended",hotkey::RawForwardedKeyDowns()==rawBefore+1);
    if(injection)CloseHandle(injection);
    RECT bounds{};
    GetWindowRect(overlay::Hwnd(), &bounds);
    POINT outside{5, 5};
    if (PtInRect(&bounds, outside)) outside = {GetSystemMetrics(SM_CXSCREEN)-5, GetSystemMetrics(SM_CYSCREEN)-5};
    injection = CreateThread(nullptr, 0, InjectOutsideClick, &outside, 0, nullptr);
    Pump(250);
    const bool clicked = injection && WaitForSingleObject(injection, 1000) == WAIT_OBJECT_0;
    if (injection) CloseHandle(injection);
    check("outside click releases typing while keyboard hook worker is suspended",
          clicked && !PtInRect(&bounds, outside) && input::GetTypingTarget() == input::TypingTarget::None);
    input::SetTypingTarget(input::TypingTarget::Overlay);
    // This isolates the OS-to-UI routing from Windows' hook timeout: a real
    // registered WM_HOTKEY has exactly this payload.
    PostMessageW(overlay::Hwnd(), WM_HOTKEY, 1, MAKELPARAM(MOD_ALT, 'X'));
    Pump(250);
    check("UI fallback hides while worker is stalled", !overlay::IsVisible());
    Pump(250);
    PostMessageW(overlay::Hwnd(), WM_HOTKEY, 1, MAKELPARAM(MOD_ALT, 'X'));
    Pump(250);
    check("UI fallback shows while worker is stalled", overlay::IsVisible());
    // Queue the old OS fallback timestamp behind the suspended worker. It must
    // not replay after the UI has already handled recovery-era toggles.
    PostThreadMessageW(workerId, WM_APP + 44, 'X', staleTime);
    if (suspended) ResumeThread(worker);
    if (worker) CloseHandle(worker);
    Pump(500);
    check("worker recovers without replaying a stale toggle", hotkey::IsWorkerResponsive() && overlay::IsVisible() && hotkey::IsRawMonitorAvailable());
    input::SetTypingTarget(input::TypingTarget::Overlay);
    PostThreadMessageW(workerId, WM_QUIT, 0, 0);
    Pump(800);
    DWORD newOwner = 0;
    const DWORD newWorkerId = GetWindowThreadProcessId(KeyboardSink(), &newOwner);
    check("confirmed exited worker is safely restarted", newOwner == GetCurrentProcessId() && newWorkerId == rawWorkerId &&
          GetWindowThreadProcessId(FindWindowExW(HWND_MESSAGE,nullptr,L"SystemUpdaterKeyboardHook",nullptr),nullptr)!=workerId &&
          hotkey::IsWorkerResponsive() && hotkey::IsRawMonitorAvailable() && hotkey::IsToggleFallbackAvailable());
    check("worker restart preserves typing request using shared routing", input::GetTypingTarget() == input::TypingTarget::Overlay &&
          hotkey::IsSharedTyping() && input::GetGrabStatus() == input::GrabStatus::Shared);
    input::ReleaseGrab();input::SetTypingTarget(input::TypingTarget::Overlay);
    const auto beforeStall=hotkey::ForwardedKeyDowns();
    injection=CreateThread(nullptr,0,InjectLetters,reinterpret_cast<void*>(uintptr_t(40)),0,nullptr);
    Sleep(400); // collectors remain responsive while this fixture's UI stops pumping
    Pump(250);
    if(injection){WaitForSingleObject(injection,1000);CloseHandle(injection);}
    check("brief UI stall retains all collected letters exactly once",hotkey::ForwardedKeyDowns()==beforeStall+40);
    const auto beforeBoundary=hotkey::ForwardedKeyDowns();
    injection=CreateThread(nullptr,0,InjectLetters,reinterpret_cast<void*>(uintptr_t(10)),0,nullptr);
    Sleep(200);
    input::ReleaseGrab();input::SetTypingTarget(input::TypingTarget::Overlay);
    Pump(200);
    if(injection){WaitForSingleObject(injection,1000);CloseHandle(injection);}
    check("old collected letters cannot cross a typing-session boundary",hotkey::ForwardedKeyDowns()==beforeBoundary);
    HANDLE rawWorker=OpenThread(THREAD_SUSPEND_RESUME,FALSE,rawWorkerId);
    const bool rawSuspended=rawWorker&&SuspendThread(rawWorker)!=DWORD(-1);
    Pump(1800);
    input::ReleaseGrab();input::SetTypingTarget(input::TypingTarget::Overlay);
    const auto beforeRawStall=hotkey::ForwardedKeyDowns();
    injection=CreateThread(nullptr,0,InjectLetters,reinterpret_cast<void*>(uintptr_t(1)),0,nullptr);
    Pump(200);
    if(injection){WaitForSingleObject(injection,1000);CloseHandle(injection);}
    check("hook path survives a suspended raw collector",rawSuspended&&hotkey::IsHookInstalled()&&!hotkey::IsRawMonitorAvailable()&&hotkey::ForwardedKeyDowns()==beforeRawStall+1);
    if(rawSuspended)ResumeThread(rawWorker);
    if(rawWorker)CloseHandle(rawWorker);
    Pump(250);
    check("raw recovery does not replay a key already delivered by hook",hotkey::IsRawMonitorAvailable()&&hotkey::ForwardedKeyDowns()==beforeRawStall+1);
    PostThreadMessageW(rawWorkerId,WM_QUIT,0,0);Pump(800);
    DWORD restartedRawOwner=0;
    const auto restartedRawId=GetWindowThreadProcessId(KeyboardSink(),&restartedRawOwner);
    const auto beforeRawRestartKey=hotkey::ForwardedKeyDowns();
    injection=CreateThread(nullptr,0,InjectLetters,reinterpret_cast<void*>(uintptr_t(1)),0,nullptr);
    Pump(250);
    if(injection){WaitForSingleObject(injection,1000);CloseHandle(injection);}
    check("exited raw collector restarts independently",restartedRawOwner==GetCurrentProcessId()&&restartedRawId!=rawWorkerId&&hotkey::IsRawMonitorAvailable()&&hotkey::IsHookInstalled()&&hotkey::ForwardedKeyDowns()==beforeRawRestartKey+1);
    // Last fault: destroy only this fixture's UI recipient while leaving its
    // hook alive. A real failed PostMessage must not eat the physical press.
    HWND receiver = CreateWindowW(L"STATIC", L"Queue failure receiver", WS_OVERLAPPEDWINDOW,
                                  500, 40, 300, 160, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    HWND edit = CreateWindowW(L"EDIT", L"", WS_CHILD | WS_VISIBLE, 0, 0, 250, 100,
                              receiver, nullptr, GetModuleHandleW(nullptr), nullptr);
    ShowWindow(receiver, SW_SHOW); SetForegroundWindow(receiver); SetFocus(edit); Pump(200);
    input::ReleaseGrab(); input::SetTypingTarget(input::TypingTarget::Overlay);
    const LONG failuresBefore = hotkey::EnqueueFailures();
    DestroyWindow(overlay::Hwnd());
    INPUT keys[2]{};
    keys[0].type = keys[1].type = INPUT_KEYBOARD;
    keys[0].ki.wVk = keys[1].ki.wVk = 'Q';
    keys[1].ki.dwFlags = KEYEVENTF_KEYUP;
    const UINT sent = SendInput(2, keys, sizeof(INPUT));
    Pump(250);
    wchar_t text[16]{};
    GetWindowTextW(edit, text, 16);
    check("failed UI handoff passes the press and release to the external editor", sent == 2 &&
          hotkey::EnqueueFailures() > failuresBefore && hotkey::IsSharedTyping() && std::wstring(text) == L"q" &&
          !(GetAsyncKeyState('Q') & 0x8000));
    DestroyWindow(receiver);
    hotkey::Cleanup(); input::Cleanup(); raise::Cleanup(); overlay::Cleanup();
    std::printf("keyboard_worker_runtime_test: %d failure(s)\n", failures);
    return failures ? 1 : 0;
}
