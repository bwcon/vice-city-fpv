// The copy of the player who stands at the launch spot while the player sits in
// the drone: it holds a phone up like the pilot of the game's own drones, in the
// player's clothes and with a VR headset as goggles. Script fiber only.
#pragma once

#include "shv.h"

namespace standin {

// `ped`: the fresh copy of `player`.
void start(Entity ped, Entity player);
void tick();
// Before the copy is deleted.
void stop();

}  // namespace standin
