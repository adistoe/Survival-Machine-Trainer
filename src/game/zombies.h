// Kills, spawns and keeps away zombies.
#pragma once
#include <string>
#include <vector>

#include "unity/il2cpp_api.h"
#include "unity/scene.h"

std::wstring MT_KillAllZombies(bool headshots);

// No new zombies: the game activates its areas only near a player, so without that distance they stay empty,
// and a night of the zombies is a normal one for a machine without weak points.
extern Held g_areas, g_nights, g_weakPoints;  // g_weakPoints: clock of the game, its weak points
extern void (*pFieldSet)(Il2CppObject*, void*, void*);

void UpdateCalm(bool on);

// Spawning zombies, the same way as the quests of the game do it. Values of EnemyType in the game:
struct ZombieType {
    int type;
    const wchar_t* key;
    const wchar_t* label;
};

inline constexpr ZombieType kZombies[] = {
    {0, L"Basic", L"Normal"},         {1, L"Armored", L"Armored"},          {2, L"Range", L"Ranged"},
    {3, L"Bomber", L"Sticky bomber"}, {4, L"GraveDigger", L"Grave digger"}, {5, L"Stinker", L"Stinker"},
    {8, L"Healer", L"Healer"}};

inline constexpr int ZOMBIES = sizeof(kZombies) / sizeof(*kZombies), MAX_SPAWN = 100, SPAWN_DEFAULT = 5;

// Spawns up to count zombies of random types out of the given ones around the player. Returns how many appeared.
int MT_SpawnZombies(int count, const std::vector<int>& types, std::wstring& problem);
