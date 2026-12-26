// The local player and its components.
#pragma once
#include <string>

#include "unity/il2cpp_api.h"
#include "unity/scene.h"

// Damage is applied through Health.Damage(amount, attacker) with the local player's NetworkObject
// as attacker, so the game credits the kill to the player (kill counters, loot, quests).
Il2CppObject* LocalPlayerNetworkObject();

// Components of the local player
enum { P_SAVE, P_HEALTH, P_MOVE, P_SCALING, P_SKIN, P_STAMINA, P_EFFECTS, P_COUNT };

extern Held g_player;

Il2CppObject* Component(Il2CppObject* go, const char* ns, const char* className);
Il2CppObject* Player(int part);
Il2CppObject* Ability(const char* name);

// Whether the local player is in the world. err says why that is unknown.
bool MT_SaveLoaded(std::string& err);

// Whether the player has joined the game of someone else. Without a loaded save nobody counts as a client.
bool MT_IsClient();

// The "unstuck" teleport of the game: it takes the player to the machine after a countdown of 5 seconds.
std::wstring MT_Teleport();
