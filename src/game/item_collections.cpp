#include "game/item_collections.h"

#include <algorithm>
#include <cstdint>
#include <string>
#include <unordered_set>
#include <vector>

#include "unity/il2cpp.h"
#include "unity/il2cpp_api.h"
#include "unity/scene.h"

std::vector<Il2CppObject*> FindAllDefinitions() {
    Il2CppObject* t = TypeObject(g_classes.itemDefinition);
    if (g_classes.resources) {
        if (const MethodInfo* m = FindMethod(g_classes.resources, "FindObjectsOfTypeAll", 1, {"Type"})) {
            bool ok;
            Il2CppObject* r = Call(m, nullptr, {t}, &ok);
            if (ok)
                return ListItems(r);
        }
    }
    return FindSceneObjects(g_classes.itemDefinition);
}

static int ItemInfoAmount(Il2CppObject* boxedInfo) {
    if (!boxedInfo)
        return 0;
    void* data = il2cpp_object_unbox(boxedInfo);
    const MethodInfo* m = FindMethod(g_classes.itemInfo, "get_Amount", 0);
    return m ? UnboxInt(Call(m, data, {})) : 0;
}

int StackAmount(Il2CppObject* stack) {
    return UnboxInt(CallByName(stack, "get_Amount"));
}

std::vector<Il2CppObject*> CollectionStacks(Il2CppObject* coll) {
    return ListItems(CallByName(coll, "GetAllItemStacks"));
}

bool StillInGame(Il2CppObject* coll) {
    // Checks that the collection still belongs to an active inventory (guards against stale pointers).
    for (Il2CppObject* inv : FindSceneObjects(g_classes.inventory))
        for (Il2CppObject* c : ListItems(CallByName(inv, "get_ItemCollectionsReadOnly")))
            if (c == coll)
                return true;
    return false;
}

bool StackInColl(Il2CppObject* coll, Il2CppObject* stack) {
    for (Il2CppObject* s : CollectionStacks(coll))
        if (s == stack)
            return true;
    return false;
}

int CollAmountOfDef(Il2CppObject* coll, Il2CppObject* def) {
    const MethodInfo* m =
        FindMethodPrefix(il2cpp_object_get_class(coll), "GetItemAmount", {"ItemDefinition", "Boolean", "Boolean"});
    if (!m)
        return -1;
    bool f1 = false, f2 = false;
    bool ok;
    Il2CppObject* r = Call(m, coll, {def, &f1, &f2}, &ok);
    return ok ? UnboxInt(r) : -1;
}

bool IsUniqueDef(Il2CppObject* def) {
    bool ok;
    Il2CppObject* r = CallByName(def, "get_IsUnique", {}, &ok);
    return ok && r && *(bool*)il2cpp_object_unbox(r);
}

std::unordered_set<Il2CppObject*> g_localInvs;

static bool IsLocalColl(Il2CppObject* coll) {
    Il2CppObject* inv = CallByName(coll, "get_Inventory");
    return inv && g_localInvs.count(inv);
}

static Il2CppObject* CreateItemFor(Il2CppObject* def) {
    const MethodInfo* m =
        g_classes.manager ? FindMethodPrefix(g_classes.manager, "CreateItem", {"ItemDefinition"}) : nullptr;
    if (!m) {
        g_lastError = "CreateItem not found";
        return nullptr;
    }
    bool ok;
    return CallPrefix(m, nullptr, {def}, &ok);
}

static bool LocalAdd(Il2CppObject* coll, Il2CppObject* item, int amount) {
    const MethodInfo* m = FindMethodPrefix(il2cpp_object_get_class(coll), "AddItemLocally", {"Item", "Int32"});
    if (!m) {
        g_lastError = "AddItemLocally(Item, Int32) not found";
        return false;
    }
    int32_t a = amount;
    bool ok;
    Call(m, coll, {item, &a}, &ok);
    return ok;
}

int NetAddItem(Il2CppObject* coll, Il2CppObject* item, int amount) {
    Il2CppObject* def = CallByName(item, "get_ItemDefinition");
    int before = def ? CollAmountOfDef(coll, def) : -1;
    Il2CppClass* k = il2cpp_object_get_class(coll);
    bool ok = false;
    if (IsLocalColl(coll))
        ok = LocalAdd(coll, item, amount);
    else if (const MethodInfo* m = FindMethodPrefix(k, "AddItemNetworked", {"Item", "Int32"})) {
        int32_t a = amount;
        Call(m, coll, {item, &a}, &ok);
    } else {
        g_lastError = "AddItemNetworked(Item, Int32) not found";
        return 0;
    }
    if (!ok)
        return 0;
    int after = def ? CollAmountOfDef(coll, def) : -1;
    return (before >= 0 && after >= 0) ? after - before : amount;
}

int NetRemoveItem(Il2CppObject* coll, Il2CppObject* item, int amount) {
    Il2CppClass* k = il2cpp_object_get_class(coll);
    const char* fn = IsLocalColl(coll) ? "RemoveItemLocally" : "RemoveItemNetworked";
    const MethodInfo* m = FindMethodPrefix(k, fn, {"Item", "Int32"});
    if (!m) {
        g_lastError = std::string(fn) + "(Item, Int32) not found";
        return 0;
    }
    int32_t a = amount;
    bool ok;
    Il2CppObject* r = Call(m, coll, {item, &a}, &ok);
    return ok ? ItemInfoAmount(r) : 0;
}

static float DefaultDurability(Il2CppObject* def) {
    Il2CppObject* defItem = CallByName(def, "get_DefaultItem");
    const MethodInfo* gd = defItem ? FindMethodPrefix(g_classes.inventory, "GetDurability", {"Item"}) : nullptr;
    if (gd) {
        bool ok;
        Il2CppObject* r = Call(gd, nullptr, {defItem}, &ok);
        if (ok && r) {
            float f = *(float*)il2cpp_object_unbox(r);
            if (f > 0)
                return f;
        }
    }
    return 100.0f;
}

static const int MAX_UNIQUE = 200;  // items with a durability that are added at once

static int AddNewLocally(Il2CppObject* coll, Il2CppObject* def, int amount) {
    const int before = CollAmountOfDef(coll, def);
    const bool unique = IsUniqueDef(def);
    const int loops = unique ? std::min(amount, MAX_UNIQUE) : 1;
    for (int i = 0; i < loops; i++) {
        Il2CppObject* item = CreateItemFor(def);
        if (!item || !LocalAdd(coll, item, unique ? 1 : amount))
            break;
    }
    const int after = CollAmountOfDef(coll, def);
    return (before >= 0 && after >= 0) ? std::max(0, after - before) : 0;
}

static int AddNewStack(Il2CppObject* coll, Il2CppObject* def, int amount) {
    Il2CppClass* k = il2cpp_object_get_class(coll);
    const int before = CollAmountOfDef(coll, def);
    int32_t a = amount;
    bool ok;
    if (const MethodInfo* m = FindMethodPrefix(k, "AddItemNetworked", {"ItemDefinition", "Int32"})) {
        Call(m, coll, {def, &a}, &ok);
        int after = CollAmountOfDef(coll, def);
        if (ok && before >= 0 && after > before)
            return after - before;
    }
    if (const MethodInfo* m =
            FindMethodPrefix(k, "CreateNewStackItemNetworked", {"ItemDefinition", "Int32", "Boolean"})) {
        bool notify = true;
        Call(m, coll, {def, &a, &notify}, &ok);
        int after = CollAmountOfDef(coll, def);
        if (ok && before >= 0)
            return std::max(0, after - before);
    }
    if (g_lastError.empty())
        g_lastError = "rejected by the game (storage full?)";
    return 0;
}

// Creates unique items (tools, weapons ...) one by one.
static int AddNewUnique(Il2CppObject* coll, Il2CppObject* def, int amount) {
    const int before = CollAmountOfDef(coll, def);
    const MethodInfo* m = FindMethodPrefix(il2cpp_object_get_class(coll), "CreateNewUniqueItemNetworked",
                                           {"ItemDefinition", "Single", "Boolean"});
    if (!m) {
        g_lastError = "CreateNewUniqueItemNetworked not found";
        return 0;
    }
    float dur = DefaultDurability(def);
    const int n = std::min(amount, MAX_UNIQUE);
    for (int i = 0; i < n; i++) {
        bool notify = (i == n - 1), ok;
        Call(m, coll, {def, &dur, &notify}, &ok);
        if (!ok)
            break;
    }
    const int after = CollAmountOfDef(coll, def);
    return (before >= 0 && after >= 0) ? after - before : n;
}

int NetAddNew(Il2CppObject* coll, Il2CppObject* def, int amount) {
    if (IsLocalColl(coll))
        return AddNewLocally(coll, def, amount);
    return IsUniqueDef(def) ? AddNewUnique(coll, def, amount) : AddNewStack(coll, def, amount);
}

void NotifyCollChanged(Il2CppObject* coll) {
    if (const MethodInfo* m = FindMethod(il2cpp_object_get_class(coll), "CallOnItemCollectionUpdate", 0))
        Call(m, coll, {});
}
