// Names of the items, as shown in the tables.
#pragma once
#include <string>
#include <unordered_map>

#include "unity/il2cpp_api.h"

// No item view with a localization setup exists while playing, so we read Unity Localization's
// loaded StringTables directly: for the wanted language, every entry is indexed by a normalized
// key (lowercase letters and digits only) and item IDs are looked up with the same normalization.
extern std::unordered_map<std::wstring, std::wstring> g_tableNames;  // normalized key -> text (all tables)
extern std::string g_tableLocale;                                    // locale the map was built for
extern std::unordered_map<Il2CppObject*, std::wstring> g_nameCache;

std::wstring DisplayName(Il2CppObject* def);
void ItemNames(Il2CppObject* item, std::wstring& name, std::wstring& id);
