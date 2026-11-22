#include "keyboard_health.h"
#include <cstdio>
using namespace cronq::keyboard_health;
#define CHECK(x) do { if (!(x)) { std::printf("FAIL %d: %s\n", __LINE__, #x); return 1; } } while (0)
int main() {
    Monitor m;
    CHECK(!m.Missing(60000)); // inactivity is not a broken hook
    m.Hook('A', true, 100);
    m.Raw('A', true, 110);
    CHECK(!m.Missing(1000));
    m.Raw('B', false, 1100);
    m.Hook('B', false, 1150); // reverse delivery order
    CHECK(!m.Missing(2000));
    m.Raw('C', true, 2100);
    m.Hook('C', false, 2110); // wrong transition cannot confirm the press
    m.Hook('D', true, 2120); // unrelated activity cannot conceal a blocked key
    CHECK(!m.Missing(2299));
    CHECK(m.Missing(2300));
    m.Reset();
    m.Hook('E', true, 3000);
    m.Raw('E', true, 3300); // stale hook activity is not proof of current delivery
    m.Raw('E', true, 3450); // typematic repeat cannot postpone detection
    CHECK(m.Missing(3500));
    m.Reset();
    m.Raw(999, true, 4000);
    m.Hook(999, true, 4000);
    CHECK(!m.Missing(5000));
    RepairBudget b;
    CHECK(b.Take(100));
    CHECK(!b.Take(1099));
    CHECK(b.Take(1100));
    CHECK(b.Take(2100));
    CHECK(!b.Take(3100));
    CHECK(!b.Take(10099));
    CHECK(b.Take(10100));
    b.Reset();
    CHECK(b.Take(10101)); // explicit retry / resume is immediate
    std::puts("keyboard_health_test: all checks passed");
}
