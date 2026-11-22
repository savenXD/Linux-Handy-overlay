#include "input_delivery.h"
#include "chat_view.h"
#include "overlay.h"
#include "input.h"
namespace cronq::input_delivery {
namespace {
keyboard_queue::Delivery queue;
bool inFlight = false;
void Continue() { PostMessageW(overlay::Hwnd(), WM_CRONQ_INPUT_DRAIN, 0, 0); }
} // namespace
uint64_t Generation() { return queue.Generation(); }
void Boundary() {
    queue.Boundary();
    chat_view::InvalidateTypingBinding();
}
bool Enqueue(unsigned vk, LPARAM packed, bool clipboard, uint64_t generation, uint64_t captured) {
    return queue.Push({vk, packed, generation, captured, clipboard});
}
bool Busy() { return inFlight; }
unsigned Pending() { return queue.Size(); }
uint64_t Dropped() { return queue.Dropped(); }
void Pump() {
    if (inFlight || !queue.Size())
        return;
    if (!chat_view::IsAvailable()) {
        // No controller to receive input; expire bounded work instead of replay
        // into a future browser instance. Keep counters independent of content.
        queue.DropAll();
        return;
    }
    if (!chat_view::TypingBindingReady()) {
        chat_view::PrepareTypingTarget();
        return;
    }
    inFlight = true;
    const auto generation = Generation();
    chat_view::CheckTypingBinding([generation](bool valid) {
        if (generation != Generation()) {
            inFlight = false;
            return;
        }
        if (!valid) {
            Boundary();
            chat_view::PrepareTypingTarget();
            inFlight = false;
            return;
        }
        keyboard_queue::Event event;
        if (!queue.Pop(&event, GetTickCount64())) {
            inFlight = false;
            return;
        }
        chat_view::DispatchBufferedKey(event.vk, event.packed, event.clipboard, [generation](bool ok) {
            if (!ok && generation == Generation()) {
                Boundary();
                if (input::GetTypingTarget() == input::TypingTarget::Overlay)
                    input::SetSharedTypingTarget();
            }
            inFlight = false;
            Continue();
        });
    });
}
} // namespace cronq::input_delivery
