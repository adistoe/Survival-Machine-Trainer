// Reads and changes the item collections of an inventory.
#pragma once
#include <unordered_set>
#include <vector>

#include "unity/il2cpp_api.h"

// All loaded item definitions (ScriptableObjects).
std::vector<Il2CppObject*> FindAllDefinitions();
int StackAmount(Il2CppObject* stack);
std::vector<Il2CppObject*> CollectionStacks(Il2CppObject* coll);
bool StillInGame(Il2CppObject* coll);
bool StackInColl(Il2CppObject* coll, Il2CppObject* stack);
int CollAmountOfDef(Il2CppObject* coll, Il2CppObject* def);
bool IsUniqueDef(Il2CppObject* def);

// Inventories owned by the local player (own inventory, own chest). For these
// the local functions are used: otherwise the networked variants also send the change
// to other players, whose game applies it to their own inventory.
extern std::unordered_set<Il2CppObject*> g_localInvs;

// Survival Machine synchronizes inventories via Photon Fusion. The standard functions
// (AddItem/RemoveItem) were replaced by the game with "...Networked" variants that
// distribute the change to all players. Those are used for shared/remote inventories.
// Increases the amount of an existing item. Returns the amount actually added.
int NetAddItem(Il2CppObject* coll, Il2CppObject* item, int amount);
int NetRemoveItem(Il2CppObject* coll, Il2CppObject* item, int amount);

// Adds new items of a definition (stackable or unique).
int NetAddNew(Il2CppObject* coll, Il2CppObject* def, int amount);
void NotifyCollChanged(Il2CppObject* coll);
