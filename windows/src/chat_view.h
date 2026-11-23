#pragma once
#include "common.h"
#include <functional>
namespace cronq {
namespace chat_view {
void Recover(unsigned index, unsigned generation);
void RefreshAppearance();
bool Init(HWND parent);
void Cleanup();
bool IsAvailable();
bool IsUiVisible();
const std::string& FailureReason();
void SetActiveApp(const std::string&);
void GoBack();
void Reload();
bool CanGoBack();
void Pause();
void Resume();
void UniversalReset();
void ResizeContent(const RECT&);
void ResizeHost();
bool HasPopup();
void ClosePopup();
bool PostUiMessage(const std::string&);

void PrepareTypingTarget();
void InvalidateTypingBinding();
bool TypingBindingReady();
void CheckTypingBinding(std::function<void(bool)> done);
void DispatchBufferedKey(WPARAM vk, LPARAM packed, bool clipboard, std::function<void(bool)> done);
void CheckTypingHover();
void CheckTypingClick(POINT point, bool leftClickInBounds);
void DispatchKeyEvent(WPARAM vk, LPARAM lParam);
void DispatchClipboardAction(WPARAM vk, LPARAM lParam);
void PasteImageOrText();
}  // namespace chat_view
}  // namespace cronq
