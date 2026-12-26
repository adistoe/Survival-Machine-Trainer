// Translates item names with the localization of the game.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "unity/il2cpp_api.h"

// The game translates item names via Unity Localization (LocalizeItemView). We read
// the same settings (attribute name, key format, table) from one of the game's item views
// and query the translation the same way. If that fails, the ID is made readable instead.
struct LocInfo {
    bool tried = false, ok = false;
    std::vector<uint8_t> tableRef;  // TableReference (struct)
    std::wstring attrName, keyFormat;
    bool underscores = false;
    Il2CppClass* entryRefClass = nullptr;
    Il2CppClass* locStringClass = nullptr;
    const MethodInfo* entryFromString = nullptr;
    const MethodInfo* lsCtor = nullptr;
    const MethodInfo* lsGet = nullptr;
    int logged = 0, fails = 0, hits = 0;
};

extern LocInfo g_loc;

// Language of the names
struct NameLanguage {
    int choice = 0;                  // 0 = as in game, 1 = German, 2 = English
    Il2CppObject* locale = nullptr;  // of the game, for the chosen language
    bool logged = false;
};

extern NameLanguage g_language;

Il2CppObject* FindLocale(const char* prefix);
std::wstring Translate(Il2CppObject* def, const std::wstring& id);
std::string LocaleCode(Il2CppObject* identBoxed);

// Locale code the game currently uses (e.g. "de" or "en").
std::string GameLocaleCode();
