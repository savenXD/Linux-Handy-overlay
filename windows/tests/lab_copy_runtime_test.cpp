// Run on an isolated interactive desktop. Uses its own temporary profile and clipboard.
#include "common.h"
#include "config.h"
#include "overlay.h"
#include "ui_bridge.h"
#include "jsonlite.h"
#include "raise.h"
#include <cstdio>
#include <cstring>
using namespace cronq;
static std::wstring ReadClipboard() {
    std::wstring text;
    if(OpenClipboard(overlay::Hwnd())) {
        HANDLE block=GetClipboardData(CF_UNICODETEXT);
        if(block){const auto* p=static_cast<const wchar_t*>(GlobalLock(block));if(p){text=p;GlobalUnlock(block);}}
        CloseClipboard();
    }
    return text;
}
int main() {
    wchar_t temp[MAX_PATH]{};if(!GetTempPathW(MAX_PATH,temp))return 2;
    const auto profile=std::wstring(temp)+L"System UpdaterLabCopy-"+std::to_wstring(GetCurrentProcessId());
    CreateDirectoryW(profile.c_str(),nullptr);CreateDirectoryW((profile+L"\\system-updater").c_str(),nullptr);
    SetEnvironmentVariableW(L"APPDATA",profile.c_str());SetEnvironmentVariableW(L"LOCALAPPDATA",profile.c_str());
    FILE* file=_wfopen((profile+L"\\system-updater\\config.ini").c_str(),L"wb");if(!file)return 2;
    std::fputs("[Privacy]\nhide_from_capture=false\n",file);std::fclose(file);
    if(!config::Init())return 2;raise::Init();if(!overlay::Init(true))return 2;
    HWND external=CreateWindowW(L"EDIT",L"External app",WS_OVERLAPPEDWINDOW|WS_VISIBLE,700,50,300,200,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
    SetForegroundWindow(external);SetFocus(external);
    int failed=0;
    auto check=[&](const char* label,bool ok){std::printf("%s %s\n",ok?"PASS":"FAIL",label);if(!ok)++failed;};
    const std::string source="    if done:\n        target = reward\n# \xCE\xB5 \xC3\x97 \xE2\x9C\x93\n";
    const std::string copy="{\"type\":\"copy\",\"requestId\":7,\"text\":\""+json::Escape(source)+"\"}";
    ui::OnMessage("{\"type\":\"ready\"}");overlay::SwitchApp("lab");ui::OnMessage(copy);
    check("native lab Copy preserves Unicode, newlines and indentation",ReadClipboard()==Widen(source));
    check("native lab Copy keeps the external foreground and input focus",GetForegroundWindow()==external&&GetFocus()==external);
    overlay::SwitchApp("home");ui::OnMessage("{\"type\":\"copy\",\"requestId\":8,\"text\":\"rejected\"}");
    check("hidden lab cannot overwrite the clipboard",ReadClipboard()==Widen(source));
    DestroyWindow(external);overlay::Cleanup();raise::Cleanup();
    std::printf("lab_copy_runtime_test: %d failure(s)\n",failed);return failed?1:0;
}
