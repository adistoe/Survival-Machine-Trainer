// Options for the player: health, stamina, movement, damage and wear.
#pragma once
#include <map>

#include "game/options.h"
#include "unity/il2cpp_api.h"

void UpdateHealth(Extras x);

// Stamina is refilled faster than sprinting or fighting can use it up.
void UpdateStamina();
void UpdateJump(const Extras& x);
void UpdateSpeed(const Extras& x);
void UpdateGlider(const Extras& x);

extern std::map<int, Il2CppObject*> g_modifiers;  // only used if the game's list still contains it

void UpdateModifiers(const Extras& x);
