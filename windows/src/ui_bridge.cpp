#include "ui_bridge.h"

#include <windows.h>
#include <commdlg.h>
#include <deque>
#include <locale>
#include <sstream>
#include <utility>

#include "chat_view.h"
#include "input.h"
#include "input_delivery.h"
#include "hotkey.h"
#include "jsonlite.h"
#include "lm.h"
#include "overlay.h"
#include "snap.h"
#include "theme.h"
namespace cronq {
namespace ui {
namespace {
bool g_ready = false;
std::deque<std::string> g_queue;
bool Number(const std::map<std::string, std::string>& m, const char* key, int* value) {
    auto it = m.find(key);
    return it != m.end() && json::ParseInt(it->second, 0, 100000, value);
}
}  // namespace
bool IsReady() { return g_ready; }
void Reset() {
    g_ready = false;
    g_queue.clear();
    overlay::ClearLmConfirmation();
}
void PostToUi(const std::string& msg) {
    if (!chat_view::IsAvailable()) return;
    if (g_ready)
        chat_view::PostUiMessage(msg);
    else {
        // DECISION: bounded pre-ready queue; state itself is recomputed on ready.
        if (g_queue.size() == 32) g_queue.pop_front();
        g_queue.push_back(msg);
    }
}
void PushState() {
    if (!chat_view::IsAvailable()) return;
    int x, y, w, h;
    overlay::GetGeometry(&x, &y, &w, &h);
    std::ostringstream s;
    s.imbue(std::locale::classic());
    s << "{\"type\":\"state\",\"mode\":\""
      << (input::GetTypingTarget() == input::TypingTarget::Overlay &&
          input::GetGrabStatus() != input::GrabStatus::Failed ? "overlay" : "normal")
      << "\",\"shared\":" << (hotkey::IsSharedTyping() ? "true" : "false")
      << ",\"mirror\":" << (hotkey::IsMirrorTyping() ? "true" : "false")
      << ",\"ghost\":" << (input::GetGhostMode() == input::GhostMode::On ? "true" : "false")
      << ",\"grab\":\""
      << (input::GetGrabStatus() == input::GrabStatus::Failed   ? "failed"
          : input::GetGrabStatus() == input::GrabStatus::Shared ? "shared"
          : input::GetGrabStatus() == input::GrabStatus::Active ? "active"
                                                                : "none")
      << "\",\"app\":\"" << json::Escape(overlay::CurrentApp()) << "\",\"opacity\":" << overlay::GetOpacity()
      << ",\"width\":" << w << ",\"height\":" << h
      << ",\"appearance\":" << theme::Mode() << ",\"palette\":" << theme::PaletteJson()
      << ",\"canBack\":" << (chat_view::CanGoBack() ? "true" : "false")
      << ",\"popup\":" << (chat_view::HasPopup() ? "true" : "false") << ",\"scale\":" << overlay::Scale()
      << "}";
    const auto state = s.str();
    if (!g_ready) return;
    PostToUi(state);
}
void OnMessage(const std::string& text) {
    std::map<std::string, std::string> m;
    if (!json::ParseFlat(text, &m)) {
        LogErr("UI", "Rejected malformed message");
        return;
    }
    const auto& type = m["type"];
    if (type == "ready") {
        g_ready = true;
        auto queued = std::move(g_queue);
        g_queue.clear();
        for (const auto& msg : queued) PostToUi(msg);
        PushState();
        return;
    }
    if (!g_ready) return;
    if (type == "appearance") {
        int mode;
        if (Number(m,"mode",&mode) && mode <= 3) {
            if (!theme::SetMode(mode)) overlay::ShowToast("Could not save appearance");
            PushState();
        }
    } else if (type == "slot") {
        // Ignore a late rectangle from the page that was just switched away from.
        if (m["app"] != overlay::CurrentApp() || (m["popup"] == "true") != chat_view::HasPopup()) return;
        int x, y, w, h;
        if (!Number(m, "x", &x) || !Number(m, "y", &y) || !Number(m, "w", &w) || !Number(m, "h", &h)) return;
        RECT r = {x, y, x + w, y + h};
        chat_view::ResizeContent(r);
    } else if(type=="lab-paste" || type=="lm-paste") {
        const bool local = type=="lm-paste";
        int requestId;
        if(std::string(overlay::CurrentApp())!=(local?"lm":"lab")||!overlay::IsVisible()||!Number(m,"requestId",&requestId))return;
        bool ok=false;std::string text;
        if(OpenClipboard(overlay::Hwnd())) {
            HANDLE block=GetClipboardData(CF_UNICODETEXT);
            if(block) {
                const SIZE_T bytes=GlobalSize(block);
                const auto *value=static_cast<const wchar_t*>(GlobalLock(block));
                if(value&&bytes<=2*1048576) {
                    const SIZE_T count=bytes/sizeof(wchar_t);
                    SIZE_T length=0;while(length<count&&value[length])++length;
                    if(length<count){text=Narrow(std::wstring(value,length));ok=text.size()<=1048576;}
                }
                if(value)GlobalUnlock(block);
            }
            CloseClipboard();
        }
        PostToUi(std::string("{\"type\":\"")+(local?"lm":"lab")+"-paste-result\",\"requestId\":"+std::to_string(requestId)+",\"ok\":"+(ok?"true":"false")+",\"text\":\""+json::Escape(ok?text:"")+"\"}");
    } else if(type == "lab-search-typing") {
        if(std::string(overlay::CurrentApp())=="lab")input::SetLabSearchTyping(m["active"]=="true");
    } else if (type == "copy" || type == "lm-copy") {
        const bool local = type=="lm-copy";
        int requestId = 0;
        const std::string curApp = overlay::CurrentApp();
        if((curApp!=(local?"lm":"lab") && curApp!="notes") || m["text"].size()>1048576)return;
        if (curApp != "notes" && !Number(m,"requestId",&requestId)) return;
        const auto text=Widen(m["text"]);
        bool ok=false;
        if(OpenClipboard(overlay::Hwnd())) {
            const SIZE_T bytes=(text.size()+1)*sizeof(wchar_t);
            HGLOBAL block=GlobalAlloc(GMEM_MOVEABLE,bytes);
            if(block) {
                void *target=GlobalLock(block);
                if(target) {
                    memcpy(target,text.c_str(),bytes);GlobalUnlock(block);
                    if(EmptyClipboard() && SetClipboardData(CF_UNICODETEXT,block)){ok=true;block=nullptr;}
                }
                if(block)GlobalFree(block);
            }
            CloseClipboard();
        }
        PostToUi(std::string("{\"type\":\"")+(local?"lm":"lab")+"-copy-result\",\"requestId\":"+std::to_string(requestId)+",\"ok\":"+(ok?"true":"false")+"}");
    } else if (type == "lm-focus" || type == "coi-focus") {
        const bool coi = type == "coi-focus";
        if (std::string(overlay::CurrentApp()) == (coi ? "coi" : "lm") &&
            (!coi || !chat_view::HasPopup())) {
            const auto target = m["active"] == "true" ? input::TypingTarget::Overlay : input::TypingTarget::None;
            if (target == input::TypingTarget::Overlay && input::GetTypingTarget() == target) {
                input_delivery::Boundary();
                chat_view::PrepareTypingTarget();
            } else input::SetTypingTarget(target);
        }
    } else if (type == "lm-browse") {
        if (std::string(overlay::CurrentApp()) == "lm") {
            wchar_t fileBuf[32768] = {0};
            OPENFILENAMEW ofn{};
            ofn.lStructSize = sizeof(ofn);
            ofn.hwndOwner = overlay::Hwnd();
            ofn.lpstrFilter = L"GGUF Models (*.gguf)\0*.gguf\0All Files (*.*)\0*.*\0";
            ofn.lpstrFile = fileBuf;
            ofn.nMaxFile = ARRAYSIZE(fileBuf);
            ofn.lpstrTitle = L"Select GGUF Model";
            ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR | OFN_EXPLORER;
            if (GetOpenFileNameW(&ofn)) {
                const std::string chosen = Narrow(fileBuf);
                PostToUi("{\"type\":\"lm-browse-result\",\"path\":\"" + json::Escape(chosen) + "\"}");
            }
        }
    } else if (type == "hardware-scan") {
        if (std::string(overlay::CurrentApp()) == "hardware") lm::ScanHardware();
    } else if (type == "lm-confirm-response") {
        int requestId;
        if (Number(m, "requestId", &requestId))
            overlay::ResolveLmConfirmation(requestId, m["accepted"] == "true");
    } else if (type == "lm-unload") {
        if (std::string(overlay::CurrentApp()) == "lm") overlay::ConfirmLmAction("stop", lm::Stop);
    } else if (type.rfind("lm-",0)==0) {
        if(std::string(overlay::CurrentApp())=="lm")lm::OnMessage(m);
    } else if (type == "nav") {
        const auto& app = m["app"];
        if (app == "home" || app == "chatgpt" || app == "notes" || app == "coi") overlay::SwitchApp(app);
    } else if (type == "back")
        overlay::Back();
    else if (type == "reset")
        overlay::UniversalReset();
    else if (type == "snap")
        snap::Run();
    else if (type == "reload")
        chat_view::Reload();
    else if (type == "window") {
        if (m["action"] == "hide")
            overlay::Hide();
        else if (m["action"] == "fullscreen")
            overlay::SetFullscreen();
    } else if (type == "pill") {
        if (m["which"] == "mode")
            input::ToggleTypingTarget();
        else if (m["which"] == "ghost")
            input::ToggleGhostMode();
    } else if (type == "drag") {
        int edges = 0;
        if (m["kind"] == "move")
            overlay::BeginExternalDrag(true, 0);
        else if (m["kind"] == "resize" && Number(m, "edges", &edges) && edges > 0 && edges <= 15)
            overlay::BeginExternalDrag(false, edges);
    } else if (type == "dblclick-handle")
        overlay::ToggleHeight();
    else if (type == "popup-close")
        chat_view::ClosePopup();
    else
        Log("UI", "Unknown message type '%s'", type.c_str());
}
}  // namespace ui
}  // namespace cronq
