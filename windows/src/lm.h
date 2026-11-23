#pragma once
#include <map>
#include <string>

namespace cronq::lm {
// UI-thread entry points. Network, hashing and inference run on an owned worker.
void OnMessage(const std::map<std::string, std::string>& message);
void Drain();
void ScanHardware();
void Cleanup();
bool ChatActive();
void StartSelected();
void Stop();
}
