// Alt+Shift+K kill switch: an on-screen confirmation, then a detached native cleanup (purge.cpp) that
// removes System Updater and all of its data from this PC.
#pragma once

#include "common.h"

namespace cronq {
namespace killswitch {

void ShowPrompt();  // UI thread: arms kill switch for 15 s; Enter or timeout confirms, Esc cancels
void Dismiss();     // UI thread: close the box without doing anything
void Confirm();     // UI thread: close the box, start the cleanup script and quit
bool IsPending();

}  // namespace killswitch
}  // namespace cronq
