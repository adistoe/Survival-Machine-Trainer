// Fills the tables of the inventories, their items and all item types.
#pragma once
#include "unity/il2cpp_api.h"

extern bool g_findActive;  // inventory table restricted to the locations of an item

int SelColl();
int SelStack();
void ShowItemsOf();
void FillColls(Il2CppObject* select = nullptr, bool toTop = false);
void FillItems(Il2CppObject* select = nullptr, bool toTop = false);
void FillDefs(bool toTop = false);
void ShowAmount();

// Loads the items of the selected inventory. Keeps the selected item; if it is gone, the one that took its row is
// selected.
void ReloadStacks(bool keep = false);
