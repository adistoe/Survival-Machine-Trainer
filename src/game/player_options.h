// Options for the player: health, stamina, movement, damage and wear.
#pragma once
#include <map>

#include "game/options.h"
#include "unity/il2cpp_api.h"

// What is changed at the moment
struct PlayerChanges {
    bool god = false;
    bool invisible = false;
    bool glider = false;
    std::map<int, Il2CppObject*> modifiers;  // by kind, only used if the list of the game still contains it
};

extern PlayerChanges g_playerChanges;

void UpdateHealth(Extras x);

// Stamina is refilled faster than sprinting or fighting can use it up.
void UpdateStamina();
void UpdateJump(const Extras& x);
void UpdateSpeed(const Extras& x);
void UpdateGlider(const Extras& x);

void UpdateModifiers(const Extras& x);
