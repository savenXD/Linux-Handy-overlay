#pragma once
#include <array>
#include <cstdint>

namespace cronq::keyboard_stream {
enum class Source : unsigned { Hook = 1, Raw = 2, Hotkey = 4 };
// Correlate observations of one transition, not merely "this key was recently
// down". Repeats and fast successive presses each retain their own receipt.
class Stream {
public:
    explicit Stream(uint64_t lifetimeMs=1000):lifetimeMs_(lifetimeMs){}
    struct Receipt { unsigned slot; bool duplicate; };
    Receipt Observe(Source source, unsigned vk, bool down, uint32_t time, uint64_t now) {
        const unsigned bit = static_cast<unsigned>(source);
        unsigned match = records_.size();
        uint32_t best = 9;
        for (unsigned i = 0; i < records_.size(); ++i) {
            const auto& r = records_[i];
            if (!r.sources || (r.sources & bit) || now - r.observed > lifetimeMs_ || r.vk != vk || r.down != down) continue;
            const int32_t delta = static_cast<int32_t>(time - r.time);
            const uint32_t distance = delta < 0 ? static_cast<uint32_t>(-int64_t(delta)) : static_cast<uint32_t>(delta);
            if (distance < best) { match = i; best = distance; }
        }
        if (match != records_.size()) {
            auto& r = records_[match];
            const bool duplicate = bit != 4 && (r.sources & 3);
            r.sources |= bit;
            return {match, duplicate};
        }
        const unsigned slot = next_++ % records_.size();
        records_[slot] = {vk, time, now, bit, down, false};
        return {slot, false};
    }
    bool ActionHandled(Receipt r) const { return records_[r.slot].action; }
    void HandleAction(Receipt r) { records_[r.slot].action = true; }
    void Reset() { records_ = {}; next_ = 0; }
private:
    struct Record {
        unsigned vk = 0;
        uint32_t time = 0;
        uint64_t observed = 0;
        unsigned sources = 0;
        bool down = false, action = false;
    };
    std::array<Record, 4096> records_{};
    unsigned next_ = 0;
    uint64_t lifetimeMs_;
};
}
