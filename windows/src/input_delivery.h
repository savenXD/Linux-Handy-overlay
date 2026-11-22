#pragma once
#include "common.h"
#include "keyboard_queue.h"
namespace cronq::input_delivery {
uint64_t Generation();
void Boundary(); // UI: mode/editor/navigation/session boundary
bool Enqueue(unsigned vk, LPARAM packed, bool clipboard, uint64_t generation, uint64_t captured);
void Pump(); // UI only: bounded asynchronous dispatch into a bound editor
bool Busy();
unsigned Pending();
uint64_t Dropped();
} // namespace cronq::input_delivery
