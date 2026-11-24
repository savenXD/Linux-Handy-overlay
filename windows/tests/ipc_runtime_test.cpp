// Isolated pipe/owned-message integration: never uses a running daemon.
#include "ipc.h"
#include "action_mailbox.h"
#include <cstdio>
using namespace cronq;
namespace {
int commands = 0;
UINT_PTR lastToken = 0;
LRESULT CALLBACK WindowProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_CRONQ_IPC) {
        lastToken = wp;
        if (auto* request = ipc::TakeRequest(wp)) {
            ++commands;
            request->response = "OK\n";
            SetEvent(request->done);
            ipc::Release(request);
        }
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}
struct Client { bool sent = false; std::string reply; };
DWORD WINAPI SendCommand(void* param) {
    auto& client = *static_cast<Client*>(param);
    client.sent = ipc::Send("TEST", &client.reply);
    return 0;
}
void Pump() {
    MSG msg;
    while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&msg); DispatchMessageW(&msg); }
}
}
int main() {
    if (FindWindowW(L"SystemUpdaterOverlayWindow", nullptr) || !ipc::StartServer()) return 2;
    WNDCLASSW wc{};
    wc.lpfnWndProc = WindowProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"System UpdaterOwnedIpcFixture";
    RegisterClassW(&wc);
    HWND window = CreateWindowExW(0, wc.lpszClassName, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, wc.hInstance, nullptr);
    if (!window) { ipc::StopServer(); return 2; }
    ipc::SetTarget(window);
    int failures = 0;
    auto check = [&](const char* name, bool ok) { std::printf("%s %s\n", ok ? "PASS" : "FAIL", name); if (!ok) ++failures; };
    // Deliberately do not dispatch the UI wakeup until the client timed out.
    Client late;
    HANDLE thread = CreateThread(nullptr, 0, SendCommand, &late, 0, nullptr);
    bool finished = thread && WaitForSingleObject(thread, 9500) == WAIT_OBJECT_0;
    check("client receives BUSY while UI is stalled", finished && late.sent && late.reply == "BUSY\n");
    Pump();
    check("timed-out queued command never executes later", commands == 0);
    if (thread) { WaitForSingleObject(thread, 2500); CloseHandle(thread); }
    Client normal;
    thread = CreateThread(nullptr, 0, SendCommand, &normal, 0, nullptr);
    const auto until = GetTickCount64() + 3000;
    while (thread && WaitForSingleObject(thread, 0) == WAIT_TIMEOUT && GetTickCount64() < until) { Pump(); Sleep(2); }
    finished = thread && WaitForSingleObject(thread, 0) == WAIT_OBJECT_0;
    check("normal command and reply survive timeout cancellation", finished && normal.sent && normal.reply == "OK\n" && commands == 1);
    // Replayed and forged wakeups cannot borrow memory or execute a command.
    for (WPARAM token : {WPARAM(0), WPARAM(-1), WPARAM(0xdeadbeef), WPARAM(lastToken)})
        SendMessageW(window, WM_CRONQ_IPC, token, 0);
    check("unknown and replayed tokens are ignored", commands == 1);
    action_mailbox::Mailbox actions;
    MSG actionMessage{};
    const bool posted = actions.Post(window, 123, 456) &&
        PeekMessageW(&actionMessage, window, WM_CRONQ_HOTKEY, WM_CRONQ_HOTKEY, PM_REMOVE);
    WPARAM action = 0;
    LPARAM source = 0;
    check("action token is bound to its recipient", posted && !actions.Take(nullptr, actionMessage.wParam, &action, &source));
    check("owned action preserves payload and rejects replay", posted &&
          actions.Take(window, actionMessage.wParam, &action, &source) && action == 123 && source == 456 &&
          !actions.Take(window, actionMessage.wParam, &action, &source));
    unsigned accepted = 0;
    for (unsigned i = 0; i < 1000; ++i) if (actions.Post(window, 123, 456)) ++accepted;
    actions.Clear();
    check("action handoff is bounded and recovers after clearing", accepted > 0 && accepted < 512 && actions.Post(window, 123, 456));
    actions.Clear();
    Pump();
    if (thread) { WaitForSingleObject(thread, 9500); CloseHandle(thread); }
    ipc::StopServer();
    DestroyWindow(window);
    UnregisterClassW(wc.lpszClassName, wc.hInstance);
    std::printf("ipc_runtime_test: %d failure(s)\n", failures);
    return failures ? 1 : 0;
}
