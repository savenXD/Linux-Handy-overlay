#include "god_copy.h"
#include "god_copy_protocol.h"
#include <objbase.h>
#include <oleauto.h>
#include <uiautomation.h>
#include <wrl/client.h>
#include <algorithm>
#include <cwchar>
#include <vector>

namespace cronq::god_copy {
namespace {
using Microsoft::WRL::ComPtr;
HWND Window(const Packet& p) { return reinterpret_cast<HWND>(static_cast<uintptr_t>(p.window)); }
bool SameTarget(const Packet& p) {
    DWORD pid = 0;
    HWND h = Window(p);
    if (!IsWindow(h) || GetForegroundWindow() != h) return false;
    DWORD thread = GetWindowThreadProcessId(h, &pid);
    GUITHREADINFO info{};
    info.cbSize = sizeof(info);
    return pid == p.process && GetGUIThreadInfo(thread, &info) &&
           reinterpret_cast<uintptr_t>(info.hwndFocus) == p.focus;
}
Result NativeSelection(Packet& p) {
    HWND focus = reinterpret_cast<HWND>(static_cast<uintptr_t>(p.focus));
    wchar_t name[64]{};
    GetClassNameW(focus, name, 64);
    // Standard EDIT and RichEdit controls support EM_GETSEL + WM_GETTEXT safely.
    if (_wcsicmp(name, L"Edit") != 0 && _wcsnicmp(name, L"RichEdit", 8) != 0) return Result::Unsupported;
    if (GetWindowLongPtrW(focus, GWL_STYLE) & ES_PASSWORD) return Result::Password;
    auto send = [&](UINT msg, WPARAM wp, LPARAM lp, DWORD_PTR& result) {
        return SendMessageTimeoutW(focus, msg, wp, lp, SMTO_ABORTIFHUNG | SMTO_BLOCK, 250, &result) != 0;
    };
    DWORD start = 0, end = 0;
    DWORD_PTR ignored = 0, length = 0;
    if (!send(EM_GETSEL, reinterpret_cast<WPARAM>(&start), reinterpret_cast<LPARAM>(&end), ignored))
        return Result::Failed;
    if (end <= start) return Result::NoSelection;
    if (end - start > kMaxText) return Result::TooLarge;
    if (!send(WM_GETTEXTLENGTH, 0, 0, length)) return Result::Failed;
    // Bound temporary document allocation; do not silently truncate a selection.
    if (length > kMaxText || end > length) return Result::TooLarge;
    std::vector<wchar_t> text(static_cast<size_t>(length) + 1);
    struct Eraser {
        std::vector<wchar_t>& text;
        ~Eraser() { SecureZeroMemory(text.data(), text.size() * sizeof(wchar_t)); }
    } eraser{text};
    DWORD_PTR copied = 0;
    if (!send(WM_GETTEXT, text.size(), reinterpret_cast<LPARAM>(text.data()), copied) || copied != length)
        return Result::Changed;
    DWORD startAfter = 0, endAfter = 0;
    if (!send(EM_GETSEL, reinterpret_cast<WPARAM>(&startAfter), reinterpret_cast<LPARAM>(&endAfter), ignored) ||
        startAfter != start || endAfter != end) {
        return Result::Changed;
    }
    p.length = end - start;
    std::copy_n(text.data() + start, p.length, p.text);
    p.text[p.length] = 0;
    return Result::Ok;
}
Result AccessibleSelection(Packet& p) {
    ComPtr<IUIAutomation> automation;
    HRESULT hr = CoCreateInstance(__uuidof(CUIAutomation), nullptr, CLSCTX_INPROC_SERVER,
                                  IID_PPV_ARGS(&automation));
    if (FAILED(hr)) return Result::Unsupported;
    ComPtr<IUIAutomationElement> root;
    if (FAILED(automation->ElementFromHandle(Window(p), &root)) || !root) return Result::Unsupported;

    ComPtr<IUIAutomationTreeWalker> walker;
    automation->get_RawViewWalker(&walker);

    ComPtr<IUIAutomationElement> focused;
    bool contained = false;
    if (SUCCEEDED(automation->GetFocusedElement(&focused)) && focused) {
        BOOL password = TRUE;
        if (SUCCEEDED(focused->get_CurrentIsPassword(&password)) && password) return Result::Password;
        if (walker) {
            ComPtr<IUIAutomationElement> ancestor = focused;
            for (int depth = 0; ancestor && depth < 64; ++depth) {
                BOOL same = FALSE;
                if (FAILED(automation->CompareElements(ancestor.Get(), root.Get(), &same))) break;
                if (same) { contained = true; break; }
                ComPtr<IUIAutomationElement> parent;
                if (FAILED(walker->GetParentElement(ancestor.Get(), &parent))) break;
                ancestor = parent;
            }
        }
    }
    auto extractFromPattern = [&](IUIAutomationTextPattern* pattern) -> Result {
        ComPtr<IUIAutomationTextRangeArray> ranges;
        if (FAILED(pattern->GetSelection(&ranges))) return Result::Failed;
        if (!ranges) return Result::NoSelection;
        int count = 0;
        if (FAILED(ranges->get_Length(&count)) || count < 0 || count > 256) return Result::Failed;
        p.length = 0;
        for (int i = 0; i < count; ++i) {
            ComPtr<IUIAutomationTextRange> range;
            if (FAILED(ranges->GetElement(i, &range)) || !range) return Result::Failed;
            BSTR text = nullptr;
            // Request one extra unit so oversized text is rejected, never treated as complete.
            HRESULT ghr = range->GetText(static_cast<int>(kMaxText + 1), &text);
            if (FAILED(ghr)) { SysFreeString(text); return Result::Failed; }
            UINT size = SysStringLen(text);
            bool separator = p.length && size;
            if (size > kMaxText - p.length || (separator && size == kMaxText - p.length)) {
                if (text) SecureZeroMemory(text, size * sizeof(wchar_t));
                SysFreeString(text);
                return Result::TooLarge;
            }
            if (separator) p.text[p.length++] = L'\n';
            if (size) std::copy_n(text, size, p.text + p.length);
            p.length += size;
            if (text) SecureZeroMemory(text, size * sizeof(wchar_t));
            SysFreeString(text);
        }
        p.text[p.length] = 0;
        return p.length ? Result::Ok : Result::NoSelection;
    };

    auto tryElementText = [&](IUIAutomationElement* el) -> Result {
        if (!el) return Result::Unsupported;
        BOOL isPwd = FALSE;
        if (SUCCEEDED(el->get_CurrentIsPassword(&isPwd)) && isPwd) return Result::Password;
        ComPtr<IUIAutomationTextPattern> pattern;
        if (SUCCEEDED(el->GetCurrentPatternAs(UIA_TextPatternId, IID_PPV_ARGS(&pattern))) && pattern) {
            Result res = extractFromPattern(pattern.Get());
            if (res == Result::Ok || res == Result::TooLarge) return res;
        }
        ComPtr<IUIAutomationTextPattern2> pattern2;
        if (SUCCEEDED(el->GetCurrentPatternAs(UIA_TextPattern2Id, IID_PPV_ARGS(&pattern2))) && pattern2) {
            Result res = extractFromPattern(pattern2.Get());
            if (res == Result::Ok || res == Result::TooLarge) return res;
        }
        return Result::Unsupported;
    };

    if (contained && focused && walker) {
        ComPtr<IUIAutomationElement> element = focused;
        for (int depth = 0; element && depth < 64; ++depth) {
            Result res = tryElementText(element.Get());
            if (res == Result::Password) return Result::Password;
            if (res == Result::Ok || res == Result::TooLarge) {
                ComPtr<IUIAutomationElement> after;
                BOOL same = FALSE;
                if (FAILED(automation->GetFocusedElement(&after)) || !after ||
                    FAILED(automation->CompareElements(focused.Get(), after.Get(), &same)) || !same)
                    return Result::Changed;
                return res;
            }
            BOOL atRoot = FALSE;
            if (FAILED(automation->CompareElements(element.Get(), root.Get(), &atRoot)) || atRoot) break;
            ComPtr<IUIAutomationElement> parent;
            if (FAILED(walker->GetParentElement(element.Get(), &parent))) break;
            element = parent;
        }
    }

    // Check the element under the mouse cursor (helps for read-only panels where selection is not keyboard-focused).
    POINT cursor{};
    if (GetCursorPos(&cursor)) {
        ComPtr<IUIAutomationElement> underCursor;
        if (SUCCEEDED(automation->ElementFromPoint(cursor, &underCursor)) && underCursor) {
            ComPtr<IUIAutomationElement> el = underCursor;
            for (int depth = 0; el && depth < 16 && walker; ++depth) {
                Result res = tryElementText(el.Get());
                if (res == Result::Ok || res == Result::TooLarge) return res;
                BOOL atRoot = FALSE;
                if (SUCCEEDED(automation->CompareElements(el.Get(), root.Get(), &atRoot)) && atRoot) break;
                ComPtr<IUIAutomationElement> parent;
                if (FAILED(walker->GetParentElement(el.Get(), &parent))) break;
                el = parent;
            }
        }
    }

    // Fallback for Electron/Chromium/custom apps where selection lives in a descendant TextPattern element.
    VARIANT vTrue{};
    vTrue.vt = VT_BOOL;
    vTrue.boolVal = VARIANT_TRUE;
    ComPtr<IUIAutomationCondition> cond;
    if (SUCCEEDED(automation->CreatePropertyCondition(UIA_IsTextPatternAvailablePropertyId, vTrue, &cond)) && cond) {
        ComPtr<IUIAutomationElementArray> matches;
        if (SUCCEEDED(root->FindAll(TreeScope_Descendants, cond.Get(), &matches)) && matches) {
            int len = 0;
            if (SUCCEEDED(matches->get_Length(&len))) {
                const int limit = std::min(len, 256);
                for (int i = 0; i < limit; ++i) {
                    ComPtr<IUIAutomationElement> candidate;
                    if (FAILED(matches->GetElement(i, &candidate)) || !candidate) continue;
                    Result res = tryElementText(candidate.Get());
                    if (res == Result::Ok || res == Result::TooLarge) return res;
                }
            }
        }
    }

    // Fallback for list/table/tree controls implementing SelectionPattern.
    if (contained && focused) {
        ComPtr<IUIAutomationSelectionPattern> selPattern;
        if (SUCCEEDED(focused->GetCurrentPatternAs(UIA_SelectionPatternId, IID_PPV_ARGS(&selPattern))) && selPattern) {
            ComPtr<IUIAutomationElementArray> selItems;
            if (SUCCEEDED(selPattern->GetCurrentSelection(&selItems)) && selItems) {
                int len = 0;
                if (SUCCEEDED(selItems->get_Length(&len)) && len > 0) {
                    p.length = 0;
                    const int limit = std::min(len, 128);
                    for (int i = 0; i < limit; ++i) {
                        ComPtr<IUIAutomationElement> item;
                        if (FAILED(selItems->GetElement(i, &item)) || !item) continue;
                        BSTR name = nullptr;
                        if (SUCCEEDED(item->get_CurrentName(&name)) && name) {
                            UINT size = SysStringLen(name);
                            bool sep = p.length && size;
                            if (size <= kMaxText - p.length && (!sep || size < kMaxText - p.length)) {
                                if (sep) p.text[p.length++] = L'\n';
                                if (size) std::copy_n(name, size, p.text + p.length);
                                p.length += size;
                            }
                            SecureZeroMemory(name, size * sizeof(wchar_t));
                            SysFreeString(name);
                        }
                    }
                    p.text[p.length] = 0;
                    if (p.length) return Result::Ok;
                }
            }
        }
    }
    return Result::Unsupported;
}
}

int Worker(uintptr_t mapping) {
    HANDLE handle = reinterpret_cast<HANDLE>(mapping);
    auto* p = static_cast<Packet*>(MapViewOfFile(handle, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(Packet)));
    if (!p) return 2;
    if (p->magic != kMagic || !SameTarget(*p)) {
        p->result = Result::Changed;
    } else {
        p->backend = 1;
        Result result = NativeSelection(*p);
        if (result == Result::Unsupported || result == Result::TooLarge) {
            p->backend = 2;
            HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
            if (SUCCEEDED(hr)) {
                result = AccessibleSelection(*p);
                // Chromium/Electron lazily builds its accessibility tree on the first UIA query.
                // Retry once after a short settle if the first query found no selection yet.
                if (result == Result::Unsupported || result == Result::NoSelection) {
                    Sleep(80);
                    if (SameTarget(*p)) result = AccessibleSelection(*p);
                }
                CoUninitialize();
            } else result = Result::Failed;
        }
        p->result = SameTarget(*p) ? result : Result::Changed;
        if (p->result != Result::Ok) SecureZeroMemory(p->text, sizeof(p->text));
    }
    UnmapViewOfFile(p);
    CloseHandle(handle);
    return 0;
}
}
