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

struct MachineState {
    Held structures;
    std::set<Il2CppObject*> protectedParts;  // parts that were not invincible before
    bool wearOff = false;
    Held engine;
    Held burners;
    std::map<Il2CppObject*, float> energy;  // fuel energy at the last update
    Held heaters;
    Held drive;
};

extern MachineState g_machine;

void UpdateMachine(bool protect, bool noWear);

// Gives back a share of the fuel energy used since the last update. The consumption itself stays unchanged,
// because the game divides by it and would stop the engine at zero.
void UpdateFuel(double share);
void UpdateHeaters(double times);

// Speed of the machine, separately for its three gears. Only the host moves it.
void UpdateGears(const Extras& x);
