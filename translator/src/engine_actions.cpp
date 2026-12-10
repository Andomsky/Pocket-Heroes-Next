#include "engine_actions.h"

#include "cpu.h"
#include "jni_bridge.h"
#include "log.h"

namespace phx {

void add_goblin_coins(const GuestLibrary& lib, JNIEnv* env, int n) {
    gaddr increase = lib.symbol("_Z18IncreaseGoblinCoinib");  // IncreaseGoblinCoin(int amount, bool sound)
    if (!increase) {
        log(Level::Warn, "IncreaseGoblinCoin is missing: no goblin coins given");
        return;
    }
    NativeFrame frame(env);
    call_guest(increase, {static_cast<std::uint32_t>(n), 1});
    log(Level::Info, "gave %d goblin coins", n);
}

}  // namespace phx
