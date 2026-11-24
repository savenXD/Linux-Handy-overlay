// Isolated interactive-desktop fixture. Verifies real hook/raw chord precedence.
#include "config.h"
#include "hotkey.h"
#include "input.h"
#include "overlay.h"
#include "raise.h"
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
using namespace cronq;
namespace {
void Pump(unsigned ms) {
    const auto end=GetTickCount64()+ms;
    do {MSG m;while(PeekMessageW(&m,nullptr,0,0,PM_REMOVE)){TranslateMessage(&m);DispatchMessageW(&m);}Sleep(2);}while(GetTickCount64()<end);
}
void Key(WORD vk,bool down) {
    INPUT key{};key.type=INPUT_KEYBOARD;key.ki.wVk=vk;key.ki.dwFlags=down?0:KEYEVENTF_KEYUP;
    SendInput(1,&key,sizeof(key));Pump(50);
}
void Chord(WORD last) {
    Key(VK_MENU,true);Key('A',true);Key(last,true);Key(last,false);Key('A',false);Key(VK_MENU,false);Pump(350);
}
}
int main() {
    if(FindWindowW(L"SystemUpdaterOverlayWindow",nullptr))return 2;
    wchar_t temp[MAX_PATH]{};GetTempPathW(MAX_PATH,temp);
    const auto root=std::filesystem::path(temp)/(L"System UpdaterLmHotkey-"+std::to_wstring(GetCurrentProcessId()));
    std::filesystem::create_directories(root/L"system-updater");
    std::ofstream(root/L"system-updater"/L"config.ini")<<"[Privacy]\nhide_from_capture=false\n";
    SetEnvironmentVariableW(L"APPDATA",root.c_str());SetEnvironmentVariableW(L"LOCALAPPDATA",root.c_str());
    if(!config::Init())return 2;
    raise::Init();if(!overlay::Init(true))return 2;
    input::Init(overlay::Hwnd());if(!hotkey::Init(overlay::Hwnd()))return 2;
    Pump(500);
    overlay::SetOpacity(.8);
    const auto opacity=overlay::GetOpacity();
    Chord('K');
    bool ok=!hotkey::IsLocked() && overlay::IsVisible() && std::abs(overlay::GetOpacity()-opacity)<.001;
    Chord('S');
    ok=ok && !hotkey::IsLocked() && std::abs(overlay::GetOpacity()-opacity)<.001;
    Key(VK_MENU,true);Key('A',true);Key('A',false);Key(VK_MENU,false);Pump(350);
    ok=ok && std::abs(overlay::GetOpacity()-(opacity-.1))<.001;
    std::ifstream log(root/L"system-updater"/L"system-updater.log");std::stringstream text;text<<log.rdbuf();
    ok=ok && text.str().find("Alt+A+K -> Stop local model")!=std::string::npos && text.str().find("Alt+A+S -> Start local model")!=std::string::npos;
    hotkey::Cleanup();input::Cleanup();overlay::Cleanup();raise::Cleanup();
    std::puts(ok?"PASS: model chords preserve opacity and do not lock; standalone Alt+A still works":"FAIL: model chord routing");
    return ok?0:1;
}
