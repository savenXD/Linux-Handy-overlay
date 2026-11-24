// Integration regression probes: changes only the disposable child launched here.
// Never attaches to an already-running daemon. Exit nonzero for a regression.
#include "common.h"
#include "ipc.h"
#include "hotkey.h"
#include "jsonlite.h"
#include <cstdio>
#include <vector>

using namespace cronq;
namespace {
int failures = 0;
struct Child {
    HANDLE process = nullptr;
    DWORD pid = 0;
    HWND window = nullptr;
    ~Child() {
        if (!process) return;
        if (WaitForSingleObject(process, 0) != WAIT_OBJECT_0) {
            // The retained process handle identifies only this fixture's child.
            TerminateProcess(process, 0);
            WaitForSingleObject(process, 3000);
        }
        CloseHandle(process);
    }
    static BOOL CALLBACK Find(HWND w, LPARAM param) {
        auto& child = *reinterpret_cast<Child*>(param);
        DWORD owner = 0;
        GetWindowThreadProcessId(w, &owner);
        wchar_t cls[128]{};
        GetClassNameW(w, cls, 128);
        if (owner == child.pid && std::wstring(cls) == L"SystemUpdaterOverlayWindow") child.window = w;
        return TRUE;
    }
    bool Start(const std::wstring& executable) {
        std::wstring command = L"\"" + executable + L"\" --daemon --show";
        STARTUPINFOW startup{};
        startup.cb = sizeof(startup);
        PROCESS_INFORMATION info{};
        if (!CreateProcessW(executable.c_str(), command.data(), nullptr, nullptr, FALSE, 0,
                            nullptr, nullptr, &startup, &info)) return false;
        process = info.hProcess;
        pid = info.dwProcessId;
        CloseHandle(info.hThread);
        for (int i = 0; i < 200; ++i) {
            if (WaitForSingleObject(process, 0) == WAIT_OBJECT_0) return false;
            EnumWindows(Find, reinterpret_cast<LPARAM>(this));
            if (window) {
                std::string status;
                if (ipc::Send("STATUS", &status) && status.find("KEYBOARD=") != std::string::npos) return true;
            }
            Sleep(50);
        }
        return false;
    }
    bool Ours() const {
        DWORD owner = 0;
        return window && GetWindowThreadProcessId(window, &owner) && owner == pid &&
               WaitForSingleObject(process, 0) == WAIT_TIMEOUT;
    }
};
std::string Status() {
    std::string status;
    return ipc::Send("STATUS", &status) ? Trim(status) : "IPC_UNAVAILABLE";
}
void Emit(const char* name, bool reproduced, const std::string& detail) {
    std::printf("{\"case\":\"%s\",\"reproduced\":%s,\"detail\":\"%s\"}\n",
                name, reproduced ? "true" : "false", json::Escape(detail).c_str());
    std::fflush(stdout);
    if (reproduced) ++failures;
}
std::wstring PipeName() {
    wchar_t user[256]{};
    DWORD length = 256, session = 0;
    GetUserNameW(user, &length);
    ProcessIdToSessionId(GetCurrentProcessId(), &session);
    std::wstring result = L"\\\\.\\pipe\\system-updater-";
    for (wchar_t c : std::wstring(user)) result += (c == L'/' || c == L'\\') ? L'_' : c;
    return result + L"-" + std::to_wstring(session);
}
bool PrepareProfile() {
    wchar_t temp[MAX_PATH]{};
    if (!GetTempPathW(MAX_PATH, temp)) return false;
    std::wstring root = std::wstring(temp) + L"System UpdaterAudit-" + std::to_wstring(GetCurrentProcessId()) +
                        L"-" + std::to_wstring(GetTickCount64());
    const std::wstring roaming = root + L"\\Roaming", local = root + L"\\Local";
    if (!CreateDirectoryW(root.c_str(), nullptr) || !CreateDirectoryW(roaming.c_str(), nullptr) ||
        !CreateDirectoryW(local.c_str(), nullptr) || !CreateDirectoryW((roaming + L"\\system-updater").c_str(), nullptr)) return false;
    FILE* config = _wfopen((roaming + L"\\system-updater\\config.ini").c_str(), L"wb");
    if (!config) return false;
    // Test the ordinary UI on Wine too. No real capture is performed.
    std::fputs("[Privacy]\nhide_from_capture = false\n[Appearance]\nmode = 0\n", config);
    std::fclose(config);
    std::printf("{\"profile\":\"%s\"}\n", json::Escape(Narrow(root)).c_str());
    return SetEnvironmentVariableW(L"APPDATA", roaming.c_str()) &&
           SetEnvironmentVariableW(L"LOCALAPPDATA", local.c_str());
}
}

int main(int argc, char** argv) {
    if (argc != 2 || FindWindowW(L"SystemUpdaterOverlayWindow", nullptr)) {
        std::puts("Refusing: specify the daemon EXE and close any pre-existing test daemon first.");
        return 2;
    }
    if (!PrepareProfile()) return 2;
    Child child;
    if (!child.Start(Widen(argv[1])) || !child.Ours()) return 2;
    ShowWindow(child.window, SW_HIDE);
    Sleep(600);
    const auto hiddenStatus = Status();
    Emit("external_hide_not_recovered", !IsWindowVisible(child.window) || hiddenStatus.find(" VISIBLE=TRUE ") == std::string::npos,
         hiddenStatus);
    ShowWindow(child.window, SW_SHOWNOACTIVATE);
    ShowWindow(child.window, SW_MINIMIZE);
    Sleep(600);
    const auto minimizedStatus = Status();
    Emit("external_minimize_not_recovered", IsIconic(child.window) || !IsWindowVisible(child.window) ||
         minimizedStatus.find(" VISIBLE=TRUE ") == std::string::npos,
         minimizedStatus);
    ShowWindow(child.window, SW_RESTORE);
    EnableWindow(child.window, FALSE);
    Sleep(300);
    Emit("external_disable", !IsWindowEnabled(child.window), Status());
    EnableWindow(child.window, TRUE);
    std::string reply;
    const bool hideSent = ipc::Send("HIDE", &reply);
    Sleep(600);
    Emit("intentional_hide_overridden", !hideSent || IsWindowVisible(child.window), Status());
    ipc::Send("SHOW", &reply);
    Sleep(300);
    // Connect, request a reply, and deliberately do not read it. The product's
    // unbounded FlushFileBuffers can monopolize its single pipe-server thread.
    HANDLE slow = CreateFileW(PipeName().c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    if (slow != INVALID_HANDLE_VALUE) {
        DWORD written = 0;
        const char request[] = "STATUS\n";
        const bool sent = WriteFile(slow, request, sizeof(request) - 1, &written, nullptr) && written == sizeof(request) - 1;
        Sleep(2500);
        const auto blocked = Status();
        Emit("nonreading_ipc_client_denies_other_clients", !sent || blocked == "IPC_UNAVAILABLE", blocked);
        // Closing this test-owned client frees the server without touching it.
        CloseHandle(slow);
        Sleep(300);
        Emit("ipc_unavailable_after_client_closes", Status() == "IPC_UNAVAILABLE", Status());
    } else Emit("nonreading_ipc_probe_failed", true, "probe could not open pipe");
    HANDLE partial = CreateFileW(PipeName().c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    if (partial != INVALID_HANDLE_VALUE) {
        DWORD written = 0;
        const bool first = WriteFile(partial, "S", 1, &written, nullptr) && written == 1;
        Sleep(1200);
        const bool second = WriteFile(partial, "T", 1, &written, nullptr) && written == 1;
        Sleep(1200);
        const bool stillConnected = WriteFile(partial, "A", 1, &written, nullptr) != FALSE;
        CloseHandle(partial);
        Emit("partial_request_extends_absolute_deadline", !first || !second || stillConnected, Status());
    } else Emit("partial_request_probe_failed", true, "probe could not open pipe");
    if (!child.Ours()) return 2;
    for (WPARAM token : {WPARAM(0), WPARAM(1), WPARAM(-1), WPARAM(0xdeadbeef)})
        PostMessageW(child.window, WM_CRONQ_IPC, token, 0);
    PostMessageW(child.window, WM_CRONQ_SNAP_DONE, 0, LPARAM(-1));
    // Exercise only the harmless prompt request, never the destructive confirm.
    PostMessageW(child.window, WM_CRONQ_HOTKEY, static_cast<WPARAM>(hotkey::Id::KillPrompt), 0);
    PostMessageW(child.window, WM_CRONQ_QUIT, 0, 0);
    Sleep(300);
    Emit("foreign_private_messages_disrupt_daemon", !child.Ours() || Status() == "IPC_UNAVAILABLE", "invalid tokens and unrequested quit");
    Emit("forged_hotkey_opens_uninstall_prompt", FindWindowW(L"SystemUpdaterKillPrompt", nullptr) != nullptr, "foreign prompt request");
    reply.clear();
    const bool killed = ipc::Send("KILL", &reply);
    const bool exited = WaitForSingleObject(child.process, 5000) == WAIT_OBJECT_0;
    DWORD code = STILL_ACTIVE;
    GetExitCodeProcess(child.process, &code);
    Emit("normal_kill_reply_or_shutdown_broken", !killed || reply != "OK\n" || !exited || code != 0,
         "reply=" + reply + "exit_code=" + std::to_string(code));
    std::printf("overlay_audit_probe: %d regression(s)\n", failures);
    return failures ? 1 : 0;
}
