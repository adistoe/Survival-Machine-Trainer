// Durability and repair of items.
#pragma once
#include <string>

#include "unity/il2cpp_api.h"

// The game stores the condition of unique items as "Durability" (Inventory.Get/SetDurability).
float GetDur(Il2CppObject* item);

// Maximum durability: every item has its own maximum (e.g. 300). We look for
// 1) an attribute like "MaxDurability" on the item or its definition,
// 2) otherwise the durability of a fresh instance (the definition's default item).
float MaxDurFor(Il2CppObject* item, Il2CppObject* def);
std::wstring MT_Repair(Il2CppObject* coll, Il2CppObject* stack);
