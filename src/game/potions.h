// Effects of the potions of the game, used by guests for god mode and invisibility.
#pragma once
#include <windows.h>

#include "unity/il2cpp_api.h"
#include "unity/scene.h"

// The host decides about hits and what enemies see. A guest therefore uses the effects of the game's potions, which the
// game passes on to the host.
enum { POTION_GOD, POTION_INVISIBLE, POTIONS };

struct Potion {
    const char *data, *active;     // class of the effect, getter on the player's health
    Held container;                // the effect with the fewest side effects
    Il2CppObject* user = nullptr;  // the player that has it from us
    DWORD at = 0, renew = 0;       // start and time until it is renewed, 0 = lasts
};

extern Potion g_potion[POTIONS];

// Which of them the game offers, one bit each.
int MT_Potions();
void UpdatePotion(Potion& p, bool on);
