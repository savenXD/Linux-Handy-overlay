#pragma once
#include "common.h"
#include <array>

namespace cronq::action_mailbox {
// Bounded ownership registry, with no heap allocations in the keyboard hook.
// Tokens are identities, not a security boundary against same-process code.
class Mailbox {
public:
    bool Post(HWND target, WPARAM action, LPARAM source) {
        if (!TryAcquireSRWLockExclusive(&lock_)) return false; // never stall a low-level hook
        Entry* free = nullptr;
        for (auto& entry : entries_) if (!entry.token) { free = &entry; break; }
        if (!free) { ReleaseSRWLockExclusive(&lock_); return false; }
        do { ++next_; } while (!next_ || Contains(next_));
        *free = {next_, target, action, source};
        const bool posted = PostMessageW(target, WM_CRONQ_HOTKEY, next_, 0) != FALSE;
        if (!posted) *free = {};
        ReleaseSRWLockExclusive(&lock_);
        return posted;
    }
    bool Take(HWND target, UINT_PTR token, WPARAM* action, LPARAM* source) {
        AcquireSRWLockExclusive(&lock_);
        bool found = false;
        for (auto& entry : entries_) {
            if (!token || entry.token != token || entry.target != target) continue;
            *action = entry.action; *source = entry.source;
            entry = {};
            found = true;
            break;
        }
        ReleaseSRWLockExclusive(&lock_);
        return found;
    }
    void Clear() {
        AcquireSRWLockExclusive(&lock_);
        entries_ = {};
        ReleaseSRWLockExclusive(&lock_);
    }
private:
    struct Entry { UINT_PTR token = 0; HWND target = nullptr; WPARAM action = 0; LPARAM source = 0; };
    bool Contains(UINT_PTR token) const {
        for (const auto& entry : entries_) if (entry.token == token) return true;
        return false;
    }
    SRWLOCK lock_ = SRWLOCK_INIT;
    std::array<Entry, 256> entries_{};
    UINT_PTR next_ = 0;
};
}
