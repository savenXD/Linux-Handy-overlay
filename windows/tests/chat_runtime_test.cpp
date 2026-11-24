// White-box native WebView2 acceptance test. Including the implementation gives
// this executable access to controller state without shipping test IPC commands.
// The static archive supplies the other modules, not its chat_view.cpp object.
#include "../src/chat_view.cpp"
#include "hotkey.h"
#include "focus_guard.h"
#include <cstdio>
#include <shlwapi.h>

using namespace cronq;
using namespace cronq::chat_view;

template<class F> bool Wait(F condition, DWORD timeout = 20000) {
    const auto end = GetTickCount64() + timeout;
    do {
        MSG msg;
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        if (condition()) return true;
        Sleep(10);
    } while (GetTickCount64() < end);
    return false;
}

std::string EvalChat(const wchar_t* script) {
    struct Result { bool done=false; std::string value; };
    auto result=std::make_shared<Result>();
    auto callback=MakeHandler<ICoreWebView2ExecuteScriptCompletedHandler,HRESULT,LPCWSTR>(
        [result](HRESULT hr,LPCWSTR value)->HRESULT {
            result->value=SUCCEEDED(hr)&&value?Narrow(value):"ERROR"; result->done=true; return S_OK;
        });
    g.views[kChat].core->ExecuteScript(script,callback.Get());
    return Wait([&]{return result->done;}) ? result->value : "TIMEOUT";
}
void Key(WORD vk,bool down) {
    INPUT event{}; event.type=INPUT_KEYBOARD;event.ki.wVk=vk;
    event.ki.dwFlags=down?0:KEYEVENTF_KEYUP;
    SendInput(1,&event,sizeof(event));
    Wait([]{return false;},40);
}
void ToggleTyping() {
    Key(VK_LSHIFT,true);Key('M',true);Key('M',false);Key(VK_LSHIFT,false);
}

LRESULT CALLBACK SkipTypingHook(int code, WPARAM wp, LPARAM lp) {
    return code < 0 ? CallNextHookEx(nullptr, code, wp, lp) : 0;
}

int main(int argc, char**) {
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    config::Init();
    overlay::Init(true);
    // A normal taskbar window makes this isolated test host inspectable by UI tools.
    auto hwnd = overlay::Hwnd();
    SetWindowLongPtrW(hwnd, GWL_EXSTYLE,
        (GetWindowLongPtrW(hwnd, GWL_EXSTYLE) & ~WS_EX_TOOLWINDOW) | WS_EX_APPWINDOW);
    input::Init(hwnd);
    const bool hooksReady=hotkey::Init(hwnd);
    focus_guard::Init(hwnd);
    Init(hwnd);
    int failures = 0;
    auto check = [&](const char* label, bool passed) {
        std::printf("%s %s\n", passed ? "PASS" : "FAIL", label);
        std::fflush(stdout);
        if (!passed) ++failures;
    };
    check("typing hook ready",hooksReady);
    check("UI and preloaded ChatGPT ready", Wait([] {
        return ui::IsReady() && g.uiLoaded && g.views[kChat].core && g.views[kChat].scriptReady;
    }));
    if (!failures) {
        for (int n = 0; n < 6; ++n) {
            for (const char* app : {"chatgpt", "home"}) {
                overlay::SwitchApp(app);
                if (std::string(app) == "home") continue;
                check("switch gives visible nonempty content", Wait([] {
                    BOOL visible = FALSE;
                    Active().controller->get_IsVisible(&visible);
                    RECT bounds{};
                    Active().controller->get_Bounds(&bounds);
                    bool aboveUi = false;
                    for (HWND sibling = GetWindow(Active().host, GW_HWNDNEXT); sibling;
                         sibling = GetWindow(sibling, GW_HWNDNEXT))
                        if (sibling == g.views[kUi].host) aboveUi = true;
                    return g.slotValid && visible && aboveUi && IsWindowVisible(Active().host) &&
                           bounds.right > bounds.left && bounds.bottom > bounds.top;
                }));
                overlay::Hide();
                overlay::Show();
            }
        }
        overlay::SwitchApp("chatgpt");
        for (int n = 0; n < 2; ++n) {
            g.views[kChat].core->NavigateToString(
                L"<html><head><title>Crash fixture</title></head><body>Renderer ready</body></html>");
            check("renderer is ready before crash", Wait([] {
                return !g.views[kChat].loading && g.views[kChat].title == "Crash fixture";
            }));
            auto generation = g.views[kChat].generation;
            auto done = MakeHandler<ICoreWebView2CallDevToolsProtocolMethodCompletedHandler, HRESULT, PCWSTR>(
                [](HRESULT, PCWSTR) -> HRESULT { return S_OK; });
            g.views[kChat].core->CallDevToolsProtocolMethod(L"Page.crash", L"{}", done.Get());
            check("renderer crash recreates ChatGPT repeatedly", Wait([generation] {
                return g.views[kChat].generation > generation && g.views[kChat].core &&
                       g.views[kChat].scriptReady;
            }));
        }
        auto generation = g.views[kUi].generation;
        auto done = MakeHandler<ICoreWebView2CallDevToolsProtocolMethodCompletedHandler, HRESULT, PCWSTR>(
            [](HRESULT, PCWSTR) -> HRESULT { return S_OK; });
        g.views[kChat].core->CallDevToolsProtocolMethod(L"Browser.crash", L"{}", done.Get());
        check("WebView2 process crash recreates every controller", Wait([generation] {
            return g.views[kUi].generation > generation && ui::IsReady() && g.uiLoaded &&
                   g.views[kChat].core && g.views[kChat].scriptReady;
        }, 30000));

        // A local document separates rendering/layout failures from network/auth failures.
        Navigate(g.views[kChat], "https://chatgpt.com");
        if (argc == 1) g.views[kChat].core->NavigateToString(
            L"<html><head><title>Rendering verified</title></head><body style='background:#fff;color:#000'>"
            L"<h1>WebView2 rendering verified</h1><p>ChatGPT view survived repeated process failures.</p></body></html>");
        check("active document finishes navigation", Wait([argc] {
            return !g.views[kChat].loading && (argc == 1 ? g.views[kChat].title == "Rendering verified"
                                                         : !g.views[kChat].title.empty());
        }, 30000));
        std::printf("ChatGPT title: %s\n", g.views[kChat].title.c_str());
        bool captured = false;
        ComPtr<IStream> stream;
        auto path = DataDir() + L"\\chatgpt-preview.png";
        SHCreateStreamOnFileEx(path.c_str(), STGM_CREATE | STGM_WRITE, FILE_ATTRIBUTE_NORMAL,
                              TRUE, nullptr, stream.ReleaseAndGetAddressOf());
        auto capture = MakeHandler<ICoreWebView2CapturePreviewCompletedHandler, HRESULT>(
            [&captured](HRESULT hr) -> HRESULT { captured = SUCCEEDED(hr); return S_OK; });
        g.views[kChat].core->CapturePreview(COREWEBVIEW2_CAPTURE_PREVIEW_IMAGE_FORMAT_PNG,
                                          stream.Get(), capture.Get());
        check("rendered preview captured", Wait([&captured] { return captured; }));
        stream.Reset();
        // Exercise real CDP routing and composer DOM focus with a local page only.
        g.views[kChat].core->NavigateToString(
            L"<html><head><title>Typing fixture</title></head><body><textarea id='prompt-textarea'></textarea></body></html>");
        check("typing fixture ready",Wait([]{return !g.views[kChat].loading&&g.views[kChat].title=="Typing fixture";}));
        // Model React appending a streamed subtree in a single mutation batch.
        // Count DOM traversals rather than asserting timing on a particular CPU.
        EvalChat(LR"JS((()=>{
          window.__perfQuery=Element.prototype.querySelectorAll;
          window.__perfScans=0;
          Element.prototype.querySelectorAll=function(...args){
            ++window.__perfScans;return window.__perfQuery.apply(this,args);
          };
          const batch=document.createElement('section');document.body.append(batch);
          for(let i=0;i<500;i++){
            const row=document.createElement('p');row.title='tooltip';batch.append(row);
            const span=document.createElement('span');span.title='tooltip';row.append(span);
          }
        })())JS");
        check("streamed tooltip batch scans only outer subtree",
              EvalChat(L"window.__perfScans===2 && !document.querySelector('[title]')")=="true");
        EvalChat(L"window.__perfScans=0;document.body.title='updated tooltip'");
        check("title attribute updates avoid subtree scans",
              EvalChat(L"window.__perfScans===0 && !document.body.hasAttribute('title')")=="true");
        EvalChat(L"Element.prototype.querySelectorAll=window.__perfQuery;document.querySelector('section').remove()");
        HWND external=CreateWindowW(L"STATIC",L"System Updater focus receiver",WS_OVERLAPPEDWINDOW|WS_VISIBLE,
                                    600,100,400,300,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
        HWND editor=CreateWindowW(L"EDIT",L"",WS_CHILD|WS_VISIBLE,10,10,350,220,
                                  external,nullptr,GetModuleHandleW(nullptr),nullptr);
        input::ReleaseGrab(); SetForegroundWindow(external);SetFocus(editor);
        POINT originalCursor{};GetCursorPos(&originalCursor);
        SetCursorPos(1000,100);Wait([]{return false;},150);
        auto hoverPoint=EvalChat(L"(()=>{const r=document.getElementById('prompt-textarea').getBoundingClientRect();return [Math.round((r.x+r.width/2)*devicePixelRatio),Math.round((r.y+r.height/2)*devicePixelRatio)]})()");
        int hoverX=0,hoverY=0;sscanf(hoverPoint.c_str(),"[%d,%d]",&hoverX,&hoverY);
        POINT hoverScreen={hoverX,hoverY};ClientToScreen(g.views[kChat].host,&hoverScreen);
        SetCursorPos(hoverScreen.x,hoverScreen.y);
        check("hover enables overlay typing",Wait([]{return input::GetTypingTarget()==input::TypingTarget::Overlay;},3000));
        check("hover keeps normal app OS focus",GetForegroundWindow()==external&&GetFocus()==editor);
        check("hover selects composer",EvalChat(L"document.activeElement.id")=="\"prompt-textarea\"");
        input::ReleaseGrab();
        INPUT clicks[2]{};
        clicks[0].type=clicks[1].type=INPUT_MOUSE;
        clicks[0].mi.dwFlags=MOUSEEVENTF_LEFTDOWN;
        clicks[1].mi.dwFlags=MOUSEEVENTF_LEFTUP;
        const bool clicked=SendInput(2,clicks,sizeof(INPUT))==2;
        check("stationary click enables typing in the composer",
              clicked && Wait([]{return TypingBindingReady();},3000));
        Key('X',true);Key('X',false);Key(VK_BACK,true);Key(VK_BACK,false);Key('Y',true);Key('Y',false);
        wchar_t outsideText[32]{};
        GetWindowTextW(editor,outsideText,32);
        check("click enables editing while the desktop editor keeps focus",
              EvalChat(L"document.getElementById('prompt-textarea').value")=="\"y\"" &&
              outsideText[0]==0 && GetForegroundWindow()==external && GetFocus()==editor);
        EvalChat(L"document.getElementById('prompt-textarea').value=''");
        input::ReleaseGrab();SetCursorPos(originalCursor.x,originalCursor.y);Wait([]{return false;},150);
        ToggleTyping();
        check("Shift+M selects overlay without changing OS focus",
              input::GetTypingTarget()==input::TypingTarget::Overlay&&GetForegroundWindow()==external&&GetFocus()==editor);
        check("composer receives DOM focus",EvalChat(L"document.activeElement.id")=="\"prompt-textarea\"");
        Key('A',true);Key('A',false);Key('B',true);Key('B',false);
        check("real ChatGPT view receives overlay-only text",EvalChat(L"document.getElementById('prompt-textarea').value")=="\"ab\"");
        wchar_t value[32]{};GetWindowTextW(editor,value,32);
        check("normal editor receives no mirrored text",value[0]==0&&GetForegroundWindow()==external&&GetFocus()==editor);
        overlay::Hide();
        check("hidden overlay retains typing",input::GetTypingTarget()==input::TypingTarget::Overlay);
        Key('H',true);Key('H',false);
        check("hidden WebView receives real keys",EvalChat(L"document.getElementById('prompt-textarea').value")=="\"abh\"");
        GetWindowTextW(editor,value,32);
        check("hidden typing stays exclusive",value[0]==0&&GetForegroundWindow()==external&&GetFocus()==editor);
        overlay::Show();
        check("show preserves the focused field",EvalChat(L"document.activeElement.id")=="\"prompt-textarea\"");
        ToggleTyping();Key('C',true);Key('C',false);GetWindowTextW(editor,value,32);
        check("second Shift+M restores original editor typing",std::wstring(value)==L"c"&&input::GetTypingTarget()==input::TypingTarget::None);
        check("ChatGPT stops receiving normal typing",EvalChat(L"document.getElementById('prompt-textarea').value")=="\"abh\"");
        input::SetTypingTarget(input::TypingTarget::Overlay);
        HHOOK conflict = SetWindowsHookExW(WH_KEYBOARD_LL, SkipTypingHook, GetModuleHandleW(nullptr), 0);
        check("shared fallback conflict hook installed", conflict != nullptr);
        Key('Q',true);Key('Q',false);
        if (conflict) UnhookWindowsHookEx(conflict);
        check("missed first key reaches the selected WebView field once",
              EvalChat(L"document.getElementById('prompt-textarea').value")=="\"abhq\"");
        GetWindowTextW(editor,value,32);
        check("fallback preserves target and also types into external editor",
              input::GetTypingTarget()==input::TypingTarget::Overlay &&
              input::GetGrabStatus()==input::GrabStatus::Shared && std::wstring(value)==L"cq");
        Key('Z',true);Key('Z',false);
        check("recovered hook and raw input do not duplicate WebView text",
              EvalChat(L"document.getElementById('prompt-textarea').value")=="\"abhqz\"");
        GetWindowTextW(editor,value,32);
        check("shared recovery preserves external text and OS focus",
              std::wstring(value)==L"cqz" && GetForegroundWindow()==external && GetFocus()==editor);
        input::ReleaseGrab();
        EvalChat(L"document.getElementById('prompt-textarea').value='';const second=document.createElement('input');second.id='second-editor';document.body.append(second);document.getElementById('prompt-textarea').focus()");
        input::SetTypingTarget(input::TypingTarget::Overlay);
        check("buffer binds to the selected editor",Wait([]{return TypingBindingReady();}));
        const auto session=input_delivery::Generation();
        for(unsigned i=0;i<20;++i){input_delivery::Enqueue('J',1,false,session,GetTickCount64());input_delivery::Enqueue('J',0,false,session,GetTickCount64());}
        check("buffered burst reaches real WebView text without loss",Wait([]{
            return EvalChat(L"document.getElementById('prompt-textarea').value")=="\"jjjjjjjjjjjjjjjjjjjj\"";
        }));
        // Change focus inside the same controller before the queued key drains.
        input_delivery::Enqueue('Q',1,false,input_delivery::Generation(),GetTickCount64());
        input_delivery::Enqueue('Q',0,false,input_delivery::Generation(),GetTickCount64());
        EvalChat(L"document.getElementById('second-editor').focus()");
        Wait([]{return input_delivery::Pending()==0;});
        check("queued old-editor key never types into the new editor",EvalChat(L"document.getElementById('second-editor').value")=="\"\"");
        check("buffered delivery never takes OS focus",GetForegroundWindow()==external&&GetFocus()==editor);
        input::ReleaseGrab();
        DestroyWindow(external);
        if (argc > 1) {
            Navigate(g.views[kChat],"https://chatgpt.com");
            Wait([] { return false; }, 15000); // live visual inspection
        }
    }
    input::Cleanup();
    hotkey::Cleanup();
    focus_guard::Cleanup();
    Cleanup();
    overlay::Cleanup();
    CoUninitialize();
    return failures ? 1 : 0;
}
