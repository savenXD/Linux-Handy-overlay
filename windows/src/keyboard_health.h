#pragma once

#include <array>
#include <cstdint>

namespace cronq::keyboard_health {

// Diagnostic evidence of missed hook delivery. The raw typing transport is
// handled independently and need not wait for this scheduling grace period.
class Monitor {
public:
    static constexpr uint64_t kGraceMs = 200;
    void Hook(unsigned vk, bool down, uint64_t now) {
        if (vk >= 256) return;
        auto& e = events_[vk * 2 + (down ? 1 : 0)];
        e.hook = now;
        e.pending = 0;
    }
    void Raw(unsigned vk, bool down, uint64_t now) {
        if (vk >= 256) return;
        auto& e = events_[vk * 2 + (down ? 1 : 0)];
        if (e.hook && now >= e.hook && now - e.hook <= kGraceMs) return;
        if (!e.pending) e.pending = now; // repeats must not keep extending the deadline
    }
    bool Missing(uint64_t now) const {
        for (const auto& e : events_)
            if (e.pending && now >= e.pending && now - e.pending >= kGraceMs) return true;
        return false;
    }
    void Reset() { events_ = {}; }
private:
    struct Event { uint64_t hook = 0, pending = 0; };
    std::array<Event, 512> events_{};
};

// Avoid a hook-order arms race with software that repeatedly installs hooks.
class RepairBudget {
public:
    bool Take(uint64_t now) {
        if (used_ && now - last_ < 1000) return false;
        if (!used_ || now - start_ >= 10000) { start_ = now; used_ = 0; }
        if (used_ >= 3) return false;
        ++used_;
        last_ = now;
        return true;
    }
    void Reset() { used_ = 0; }
private:
    uint64_t start_ = 0, last_ = 0;
    unsigned used_ = 0;
};

} // namespace cronq::keyboard_health
