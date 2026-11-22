#include "lm_hotkey_logic.h"
#include "lock_logic.h"
#include <cstdio>
using namespace cronq::lm_hotkey_logic;
#define CHECK(value) do { if(!(value)){std::printf("FAIL line %d\n",__LINE__);return 1;} } while(0)
int main() {
    State s;
    CHECK(s.Key('A',true,false,1,true,true,true).action==Action::None);
    CHECK(s.Key('K',true,false,1,true,true,true).action==Action::Stop);
    CHECK(s.Key('K',true,true,1,true,true,true).action==Action::None);
    CHECK(s.Key('A',false,true,1,false,true,true).action==Action::None);
    CHECK(s.Key('A',true,false,1,true,true,true).owns);
    CHECK(s.Key('S',true,false,1,true,true,true).action==Action::Start);
    CHECK(s.Key('A',false,true,1,false,true,true).action==Action::None);
    CHECK(s.Key('A',true,false,1,true,true,true).owns);
    CHECK(s.Key('A',false,true,0,false,true,true).action==Action::Opacity);
    CHECK(s.Key('A',false,false,0,false,true,true).action==Action::None);
    CHECK(!s.Key('K',true,false,1,false,true,true).owns);
    CHECK(!s.Key('S',true,false,3,true,true,true).owns);
    CHECK(!s.Key('K',true,false,1,true,false,true).owns);
    CHECK(!Owns('K',9,true,true)); // Alt+Shift+K still belongs to the kill switch.
    CHECK(!Owns('K',1,true,false)); // Lock mode still disables model shortcuts.
    CHECK(Owns('K',1,true,true)); // This must take precedence over Alt+K locking.
    cronq::lock_logic::State unlocked;
    CHECK(cronq::lock_logic::Evaluate('K',true,false,1,true,false,unlocked)==cronq::lock_logic::Action::Lock);
    s.Reset();
    CHECK(s.Key('A',true,false,1,true,true,false).owns);
    CHECK(s.Key('A',false,true,1,false,true,false).action==Action::None); // Hidden overlay: no opacity change.
    std::puts("lm_hotkey_logic_test: all checks passed");
}
