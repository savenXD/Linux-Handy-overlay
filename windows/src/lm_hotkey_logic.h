#pragma once

namespace cronq::lm_hotkey_logic {
enum class Action { None, Start, Stop, Opacity };
struct Result { bool owns = false; Action action = Action::None; };
inline bool Owns(unsigned vk, unsigned mods, bool aHeld, bool enabled) {
    return enabled && mods == 1 && (vk == 'A' || (aHeld && (vk == 'K' || vk == 'S')));
}
// Alt+A is a prefix for model commands. Its original opacity adjustment is
// deferred until A is released, and suppressed when the prefix was consumed.
struct State {
    bool pending = false, used = false, opacity = false;
    void Reset() { pending = used = opacity = false; }
    Result Key(unsigned vk, bool down, bool wasDown, unsigned mods, bool aHeld, bool enabled, bool opacityAllowed) {
        if (!enabled) { Reset(); return {}; }
        const bool owns = Owns(vk, mods, aHeld, enabled);
        if (vk == 'A' && down && !wasDown && mods == 1) {
            pending = true; used = false; opacity = opacityAllowed;
        } else if (down && !wasDown && mods == 1 && aHeld && (vk == 'K' || vk == 'S')) {
            used = true;
            return {true, vk == 'K' ? Action::Stop : Action::Start};
        } else if (vk == 'A' && !down && pending) {
            const bool adjust = opacity && !used;
            Reset();
            return {true, adjust ? Action::Opacity : Action::None};
        }
        return {owns, Action::None};
    }
};
}
