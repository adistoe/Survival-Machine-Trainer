// Unlocks the blueprints.
#pragma once
#include <string>

// Adds all recipes to the unlocked ones, which the host shares with all players and which are part of the save.
// This is silent, a message per blueprint would flood the screen. Only quests waiting for a blueprint get the message
// of the game.
std::wstring MT_UnlockBlueprints();
