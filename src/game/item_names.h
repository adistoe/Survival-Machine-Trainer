// Names of the items, as shown in the tables.
#pragma once
#include <string>
#include <unordered_map>

#include "unity/il2cpp_api.h"

// No item view with a localization setup exists while playing, so we read Unity Localization's
// loaded StringTables directly: for the wanted language, every entry is indexed by a normalized
// key (lowercase letters and digits only) and item IDs are looked up with the same normalization.
struct NameTables {
    std::unordered_map<std::wstring, std::wstring> all;    // normalized key -> text
    std::unordered_map<std::wstring, std::wstring> items;  // same, item definition tables only
    std::string locale;                                    // locale the maps were built for
    bool tried = false;
    int hitsLogged = 0;
    std::unordered_map<Il2CppObject*, std::wstring> cache;  // names already looked up
};

extern NameTables g_nameTables;

// Makes an ID readable.
std::wstring Prettify(const std::wstring& id);
std::wstring NormKey(const std::wstring& s);

// Name from the tables that are already indexed, empty if there is none.
std::wstring LookUpName(const std::wstring& id);

std::wstring DisplayName(Il2CppObject* def);
void ItemNames(Il2CppObject* item, std::wstring& name, std::wstring& id);
