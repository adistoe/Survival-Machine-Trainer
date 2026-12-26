// Inventories, their items and all item types, as shown in the tables.
#pragma once
#include <string>
#include <utility>
#include <vector>

#include "unity/il2cpp_api.h"

struct CollEntry {
    Il2CppObject* coll;
    std::wstring label;
    std::wstring inventory;
    std::wstring section;
    int count;
};

struct StackEntry {
    Il2CppObject* stack;
    std::wstring name;
    std::wstring id;
    int amount;
    float dur = -1, maxDur = 0;
};

struct DefEntry {
    Il2CppObject* def;
    std::wstring name;
    std::wstring id;
};

// What the tables show
struct InventoryData {
    std::vector<CollEntry> collections;
    std::vector<StackEntry> stacks;  // of the selected collection
    std::vector<DefEntry> definitions;
    std::vector<std::pair<Il2CppObject*, int>> found;  // collections with the item of the last search and its amount
};

extern InventoryData g_data;

// Drops everything that belongs to the last save.
void ForgetInventories();

// The MT_* functions below run on the game's main thread.
std::wstring MT_LoadInventories(bool quiet = false);
std::wstring MT_SetLanguage(int lang);
std::wstring MT_LoadStacks(Il2CppObject* coll);
std::wstring MT_SetAmount(Il2CppObject* coll, Il2CppObject* stack, int target);
std::wstring MT_Delete(Il2CppObject* coll, Il2CppObject* stack);

// Returns all collections containing an item of this definition.
std::wstring MT_Find(Il2CppObject* def);
std::wstring MT_AddNew(Il2CppObject* coll, Il2CppObject* def, int amount);
