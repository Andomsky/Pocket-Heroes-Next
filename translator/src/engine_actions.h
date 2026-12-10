// Things the patch's Java code asks of the game engine directly, where the game has no Java call for them.
// Each runs guest code, so it must be called on the game's GL thread, like the engine's own natives.
#pragma once

#include <jni.h>

#include "loader.h"

namespace phx {

// Gives the player n goblin coins the way the game itself does (IncreaseGoblinCoin): the counter, the coin
// sound, the coin labels on screen and the achievement that counts collected coins.
void add_goblin_coins(const GuestLibrary& lib, JNIEnv* env, int n);

}  // namespace phx
