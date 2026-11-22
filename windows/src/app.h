// Application-level glue: IPC command dispatch and hotkey actions (UI thread only).
#pragma once

#include "common.h"

namespace cronq {
namespace app {

// Executes one IPC command line and returns the reply text (always newline terminated).
std::string HandleCommand(const std::string& line);
void RequestQuit(); // authorize an internal shutdown wakeup, safe from any thread

// Handles WM_CRONQ_* messages forwarded by the overlay window procedure.
LRESULT OnAppMessage(UINT msg, WPARAM wParam, LPARAM lParam);

}  // namespace app
}  // namespace cronq
