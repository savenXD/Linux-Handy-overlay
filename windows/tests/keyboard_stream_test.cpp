#include "keyboard_stream.h"
#include <cstdio>
using namespace cronq::keyboard_stream;
#define CHECK(x) do { if (!(x)) { std::printf("FAIL %d: %s\n", __LINE__, #x); return 1; } } while (0)
int main() {
    Stream s;
    auto h = s.Observe(Source::Hook, 'X', true, 100, 100);
    CHECK(!h.duplicate);
    s.HandleAction(h);
    auto r = s.Observe(Source::Raw, 'X', true, 100, 101);
    CHECK(r.duplicate && s.ActionHandled(r));
    auto os = s.Observe(Source::Hotkey, 'X', true, 100, 102);
    CHECK(s.ActionHandled(os));
    // New press and typematic repeat must not disappear into the previous pair.
    auto repeat = s.Observe(Source::Hook, 'X', true, 110, 110);
    CHECK(!repeat.duplicate && !s.ActionHandled(repeat));
    CHECK(s.Observe(Source::Raw, 'X', true, 110, 111).duplicate);
    CHECK(!s.Observe(Source::Raw, 'X', false, 112, 112).duplicate);
    CHECK(s.Observe(Source::Hook, 'X', false, 112, 113).duplicate);
    // Raw-first delivery and small timestamp skew also correlate once.
    auto first = s.Observe(Source::Raw, 'A', true, 200, 200);
    CHECK(!first.duplicate);
    CHECK(s.Observe(Source::Hook, 'A', true, 202, 203).duplicate);
    // The OS fallback may be queued before raw input; its action is not repeated.
    auto rescue = s.Observe(Source::Hotkey, 'X', true, 300, 300);
    s.HandleAction(rescue);
    auto key = s.Observe(Source::Raw, 'X', true, 300, 301);
    CHECK(!key.duplicate && s.ActionHandled(key));
    // Two identical transitions from the same source remain separate events.
    CHECK(!s.Observe(Source::Raw, 'B', true, 400, 400).duplicate);
    CHECK(!s.Observe(Source::Raw, 'B', true, 400, 400).duplicate);
    CHECK(s.Observe(Source::Hook, 'B', true, 400, 401).duplicate);
    CHECK(s.Observe(Source::Hook, 'B', true, 400, 401).duplicate);
    // Timestamp wrap and stale history.
    s.Observe(Source::Raw, 'C', true, 0xfffffffe, 1000);
    CHECK(s.Observe(Source::Hook, 'C', true, 1, 1001).duplicate);
    s.Observe(Source::Raw, 'D', true, 500, 2000);
    CHECK(!s.Observe(Source::Hook, 'D', true, 500, 4000).duplicate);
    s.Reset();
    CHECK(!s.Observe(Source::Hook, 'A', true, 200, 5000).duplicate);
    std::puts("keyboard_stream_test: all checks passed");
}
