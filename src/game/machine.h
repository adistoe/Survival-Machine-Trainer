// The machine: repair, protection, wear, fuel, heaters and gears.
#pragma once
#include <map>
#include <set>
#include <string>

#include "game/options.h"
#include "unity/il2cpp_api.h"
#include "unity/scene.h"

// Every machine part, wall and weak point is a "Structure" with its own Health component.
// Structure.Repair(useMaterials=false) is the game's own repair (networked, like the repair tool).
// World objects of type "Repair" (broken bridges etc. that belong to quests) are skipped.
std::wstring MT_RepairMachine();

extern std::set<Il2CppObject*> g_protected;  // parts that were not invincible before
extern bool g_wearOff;

void UpdateMachine(bool protect, bool noWear);

// Gives back a share of the fuel energy used since the last update. The consumption itself stays unchanged,
// because the game divides by it and would stop the engine at zero.
extern Held g_engine, g_burners, g_heaters;
extern std::map<Il2CppObject*, float> g_energy;

void UpdateFuel(double share);
void UpdateHeaters(double times);

// Speed of the machine, separately for its three gears. Only the host moves it.
extern Held g_drive;

void UpdateGears(const Extras& x);
