#include "game/inventories.h"

#include <algorithm>
#include <cstdint>
#include <cwchar>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "core/app.h"
#include "core/text.h"
#include "game/durability.h"
#include "game/item_collections.h"
#include "game/item_names.h"
#include "game/localization.h"
#include "lang/lang.h"
#include "unity/il2cpp.h"
#include "unity/il2cpp_api.h"
#include "unity/scene.h"

InventoryData g_data;

void ForgetInventories() {
    g_data = {};
    g_localInvs.clear();
    g_nameTables.cache.clear();
    g_nameTables.locale = "\x01";  // force rebuilding the name table
    g_language.locale = nullptr;
}

// Order in the list (0 and 1 belong to the player) and readable name, by inventory
using Roles = std::unordered_map<Il2CppObject*, std::pair<int, std::wstring>>;

// Assigns a readable role to inventories (own inventory, other player, storage ...).
static Roles CollectRoles() {
    Roles roles;
    if (Il2CppClass* spd = FindClass("", "SavePlayerData")) {
        for (Il2CppObject* p : FindSceneObjects(spd)) {
            bool me = BoolCall(p, "get_HasInputAuthority");
            if (Il2CppObject* inv = FieldObj(p, "playerInventory"))
                roles[inv] = {me ? 0 : 2, me ? T(L"Your inventory") : T(L"Other player's inventory")};
            if (Il2CppObject* ch = FieldObj(p, "personalChest"))
                roles[ch] = {me ? 1 : 3, me ? T(L"Your personal chest") : T(L"Other player's personal chest")};
        }
    }
    if (Il2CppClass* ss = FindClass("", "StorageSystem")) {
        for (Il2CppObject* s : FindSceneObjects(ss))
            if (Il2CppObject* inv = CallByName(s, "get_Inventory"))
                if (!roles.count(inv))
                    roles[inv] = {4, T(L"Storage")};
    }
    return roles;
}

static void LoadCollections(const Roles& roles) {
    struct Tmp {
        int prio;
        CollEntry e;
    };

    std::vector<Tmp> tmp;
    for (Il2CppObject* inv : FindSceneObjects(g_classes.inventory)) {
        Il2CppObject* go = CallByName(inv, "get_gameObject");
        std::wstring owner = UnityName(go);
        auto it = roles.find(inv);
        int prio = it != roles.end() ? it->second.first : 9;
        std::wstring prefix = it != roles.end() ? L"\u2605 " + it->second.second + L":  " : L"";
        for (Il2CppObject* c : ListItems(CallByName(inv, "get_ItemCollectionsReadOnly"))) {
            std::wstring cname = StrW((Il2CppString*)CallByName(c, "get_Name"));
            size_t n = CollectionStacks(c).size();
            std::wstring label = prefix + owner + L"  \u203A  " + (cname.empty() ? T(L"(no name)") : cname) + L"  (" +
                                 std::to_wstring(n) + L")";
            std::wstring shown = it != roles.end() ? L"\u2605 " + it->second.second + L" \u00B7 " + owner : owner;
            tmp.push_back({prio, {c, label, shown, cname.empty() ? T(L"(no name)") : cname, (int)n}});
        }
    }
    std::sort(tmp.begin(), tmp.end(),
              [](const Tmp& a, const Tmp& b) { return a.prio != b.prio ? a.prio < b.prio : a.e.label < b.e.label; });
    for (auto& t : tmp)
        g_data.collections.push_back(t.e);
}

// Every definition exists twice (registered + uninitialized copy).
// We use the version registered with the InventorySystemManager.
static Il2CppObject* RegisteredDefinition(const MethodInfo* byId, Il2CppObject* def, uint32_t id) {
    if (byId) {
        bool ok;
        Il2CppObject* reg = Call(byId, nullptr, {&id}, &ok);
        if (ok && reg)
            return reg;
    }
    return BoolCall(def, "get_IsInitialized") ? def : nullptr;
}

static void LoadDefinitions() {
    const MethodInfo* byId =
        g_classes.manager ? FindMethodPrefix(g_classes.manager, "GetItemDefinition", {"UInt32"}) : nullptr;
    std::unordered_map<uint32_t, Il2CppObject*> seen;
    for (Il2CppObject* d : FindAllDefinitions()) {
        bool ok;
        Il2CppObject* idb = CallByName(d, "get_ID", {}, &ok);
        if (!ok || !idb)
            continue;
        uint32_t id = *(uint32_t*)il2cpp_object_unbox(idb);
        if (seen.count(id))
            continue;
        if (Il2CppObject* reg = RegisteredDefinition(byId, d, id))
            seen[id] = reg;
    }
    for (auto& kv : seen) {
        std::wstring id = UnityName(kv.second);
        if (!id.empty())
            g_data.definitions.push_back({kv.second, DisplayName(kv.second), id});
    }
    std::sort(g_data.definitions.begin(), g_data.definitions.end(), [](const DefEntry& a, const DefEntry& b) {
        const std::wstring& x = a.name.empty() ? a.id : a.name;
        const std::wstring& y = b.name.empty() ? b.id : b.name;
        return _wcsicmp(x.c_str(), y.c_str()) < 0;
    });
}

std::wstring MT_LoadInventories(bool quiet) {
    std::string err;
    if (!InitApi(err))
        return W(err);
    g_data.collections.clear();
    std::string code = g_language.choice == 1 ? "de" : g_language.choice == 2 ? "en" : GameLocaleCode();
    g_uiDe = code.rfind("de", 0) == 0;
    const Roles roles = CollectRoles();
    g_localInvs.clear();
    for (auto& r : roles)
        if (r.second.first <= 1)
            g_localInvs.insert(r.first);
    LoadCollections(roles);
    if (g_data.definitions.empty())
        LoadDefinitions();
    if (!quiet)
        Log("%zu collections (%zu with role), %zu item definitions", g_data.collections.size(), roles.size(),
            g_data.definitions.size());
    if (g_data.collections.empty())
        return T(L"No inventories found. Load a save first, then click \u201CRefresh\u201D.");
    return std::to_wstring(g_data.collections.size()) + T(L" inventories/storages and ") +
           std::to_wstring(g_data.definitions.size()) + T(L" item types found. \u2605 = players and storage.");
}

std::wstring MT_SetLanguage(int lang) {
    g_language.choice = lang;
    g_language.locale = lang == 1 ? FindLocale("de") : lang == 2 ? FindLocale("en") : nullptr;
    g_nameTables.cache.clear();
    g_data.definitions.clear();
    g_nameTables.locale = "\x01";  // force rebuilding the name table
    std::wstring r = MT_LoadInventories();
    if (g_nameTables.all.empty() && !g_loc.ok)
        return T(
            L"No texts found for this language (it may not be loaded in the game). Names are derived from the ID.");
    return r;
}

std::wstring MT_LoadStacks(Il2CppObject* coll) {
    g_data.stacks.clear();
    if (!StillInGame(coll))
        return T(L"This inventory no longer exists. Please click \u201CRefresh\u201D.");
    for (Il2CppObject* s : CollectionStacks(coll)) {
        Il2CppObject* item = CallByName(s, "get_Item");
        if (!item)
            continue;
        StackEntry e{s, L"", L"", StackAmount(s)};
        ItemNames(item, e.name, e.id);
        Il2CppObject* def = CallByName(item, "get_ItemDefinition");
        if (def && IsUniqueDef(def)) {
            e.dur = GetDur(item);
            e.maxDur = MaxDurFor(item, def);
        }
        g_data.stacks.push_back(e);
    }
    std::sort(g_data.stacks.begin(), g_data.stacks.end(), [](const StackEntry& a, const StackEntry& b) {
        const std::wstring& x = a.name.empty() ? a.id : a.name;
        const std::wstring& y = b.name.empty() ? b.id : b.name;
        return _wcsicmp(x.c_str(), y.c_str()) < 0;
    });
    return std::to_wstring(g_data.stacks.size()) + T(L" entries.");
}

std::wstring MT_SetAmount(Il2CppObject* coll, Il2CppObject* stack, int target) {
    g_lastError.clear();
    if (!StillInGame(coll) || !StackInColl(coll, stack))
        return T(L"Entry no longer exists. The list was reloaded.");
    Il2CppObject* item = CallByName(stack, "get_Item");
    int cur = StackAmount(stack);
    if (target == cur)
        return T(L"Amount unchanged.");
    if (target > cur) {
        int want = target - cur;
        Il2CppObject* def = CallByName(item, "get_ItemDefinition");
        int added = (def && IsUniqueDef(def)) ? NetAddNew(coll, def, want) : NetAddItem(coll, item, want);
        if (added <= 0)
            return T(L"Adding failed: ") +
                   W(g_lastError.empty() ? "rejected by the game (storage full or stack limit?)" : g_lastError);
        return std::to_wstring(added) + T(L" added") + (added < want ? T(L" (limit reached).") : L".");
    }
    int removed = NetRemoveItem(coll, item, cur - target);
    if (removed <= 0)
        return T(L"Removing failed: ") + W(g_lastError.empty() ? "rejected by the game" : g_lastError);
    return std::to_wstring(removed) + T(L" removed.");
}

std::wstring MT_Delete(Il2CppObject* coll, Il2CppObject* stack) {
    g_lastError.clear();
    if (!StillInGame(coll) || !StackInColl(coll, stack))
        return T(L"Entry no longer exists. The list was reloaded.");
    Il2CppObject* item = CallByName(stack, "get_Item");
    int removed = NetRemoveItem(coll, item, StackAmount(stack));
    if (removed <= 0)
        return T(L"Deleting failed: ") + W(g_lastError.empty() ? "rejected by the game" : g_lastError);
    return T(L"Deleted (") + std::to_wstring(removed) + L").";
}

std::wstring MT_Find(Il2CppObject* def) {
    g_data.found.clear();
    int total = 0;
    for (auto& c : g_data.collections) {
        int n = CollAmountOfDef(c.coll, def);
        if (n > 0) {
            g_data.found.push_back({c.coll, n});
            total += n;
        }
    }
    if (g_data.found.empty())
        return L"\u201C" + DisplayName(def) + T(L"\u201D is not in any loaded inventory.");
    return L"\u201C" + DisplayName(def) + T(L"\u201D found: ") + std::to_wstring(total) + T(L" pieces in ") +
           std::to_wstring(g_data.found.size()) +
           T(L" inventories (left list filtered, \u201CRefresh\u201D clears the filter).");
}

std::wstring MT_AddNew(Il2CppObject* coll, Il2CppObject* def, int amount) {
    g_lastError.clear();
    if (!StillInGame(coll))
        return T(L"This inventory no longer exists. Please click \u201CRefresh\u201D.");
    int added = NetAddNew(coll, def, amount);
    if (added <= 0)
        return T(L"Adding failed: ") +
               W(g_lastError.empty() ? "rejected by the game (storage full or item not allowed here?)" : g_lastError);
    return std::to_wstring(added) + L" \u00D7 " + UnityName(def) + T(L" added") +
           (added < amount ? T(L" (limit reached).") : L".");
}
