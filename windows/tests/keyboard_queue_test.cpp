#include "keyboard_queue.h"
#include <cstdlib>
#define REQUIRE(x)                                                                                                     \
    do {                                                                                                               \
        if (!(x)) {                                                                                                    \
            std::printf("FAIL line %d\n", __LINE__);                                                                   \
            std::abort();                                                                                              \
        }                                                                                                              \
    } while (0)
#include <thread>
#include <cstdio>
using namespace cronq::keyboard_queue;
int main() {
    Spsc<unsigned, 64> queue;
    std::thread producer([&] {
        for (unsigned i = 0; i < 100000; ++i)
            while (!queue.Push(i))
                std::this_thread::yield();
    });
    for (unsigned i = 0; i < 100000; ++i) {
        unsigned value;
        while (!queue.Pop(&value))
            std::this_thread::yield();
        REQUIRE(value == i);
    }
    producer.join();
    REQUIRE(queue.Size() == 0);
    Spsc<unsigned, 2> paused, alive;
    REQUIRE(paused.Push(1));
    REQUIRE(paused.Push(2));
    REQUIRE(!paused.Push(3));
    REQUIRE(alive.Push(99));
    unsigned value;
    REQUIRE(alive.Pop(&value) && value == 99);
    Delivery delivery;
    const auto old = delivery.Generation();
    REQUIRE(delivery.Push({'Q', 1, old, 100, false}));
    delivery.Boundary();
    Event event;
    REQUIRE(!delivery.Pop(&event, 200));
    REQUIRE(!delivery.Push({'Q', 1, old, 200, false}));
    const auto current = delivery.Generation();
    for (unsigned i = 0; i < Delivery::kCapacity; ++i)
        REQUIRE(delivery.Push({i, 1, current, 300, false}));
    REQUIRE(!delivery.Push({999, 1, current, 300, false}));
    for (unsigned i = 0; i < Delivery::kCapacity; ++i) {
        REQUIRE(delivery.Pop(&event, 800));
        REQUIRE(event.vk == i);
    }
    REQUIRE(delivery.Push({'A', 1, current, 100, false}));
    REQUIRE(!delivery.Pop(&event, 2201));
    REQUIRE(delivery.Dropped() == 2);
    std::puts("keyboard_queue_test: ordering, independent producers, boundaries, expiry and capacity passed");
}
