// Options for weapons: headshots and reloading.
#pragma once
#include <cstdint>
#include <map>
#include <string>

#include "game/options.h"
#include "unity/scene.h"

enum { HIT_HEADSHOT = 11 };  // value of SFXUse in the game, the type of a hit

// Kills count as headshots: the last hit decides, and its type comes from the weapon. A random critical hit would
// replace that type, so there are none meanwhile. Arrows and the like carry a type of their own, new ones copy it from
// their prefab.
struct WeaponState {
    Held weapons;
    std::map<std::wstring, int32_t> projectiles;  // name of the prefab, its own type
};

extern WeaponState g_weaponState;

void UpdateHeadshots(bool on);

// Finishes a running reload early, with the same calls that the animation makes at its end.
void UpdateReload(const Extras& x);
