#include "unity/scene.h"

#include <windows.h>

#include <cstdint>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "core/app.h"
#include "unity/il2cpp.h"
#include "unity/il2cpp_api.h"

Api g_classes;
static const char* UIS = "Opsive.UltimateInventorySystem";

bool InitApi(std::string& err) {
    if (g_classes.ready)
        return true;
    g_classes.inventory = FindClass("Opsive.UltimateInventorySystem.Core.InventoryCollections", "Inventory");
    if (!g_classes.inventory)
        g_classes.inventory = FindClass(UIS, "Inventory");
    g_classes.itemCollection = FindClass(UIS, "ItemCollection");
    g_classes.itemInfo = FindClass(UIS, "ItemInfo");
    g_classes.itemAmount = FindClass(UIS, "ItemAmount");
    g_classes.itemDefinition = FindClass(UIS, "ItemDefinition");
    g_classes.manager = FindClass(UIS, "InventorySystemManager");
    g_classes.unityObject = FindClass("UnityEngine", "Object");
    g_classes.component = FindClass("UnityEngine", "Component");
    g_classes.resources = FindClass("UnityEngine", "Resources");
    g_classes.gameObject = FindClass("UnityEngine", "GameObject");
    const bool found = g_classes.inventory && g_classes.itemInfo && g_classes.itemDefinition && g_classes.unityObject;
    static bool logged;  // it is tried again while the game starts
    if (found || !logged)
        Log("Classes: Inventory=%p ItemCollection=%p ItemInfo=%p ItemAmount=%p ItemDefinition=%p Manager=%p Object=%p",
            g_classes.inventory, g_classes.itemCollection, g_classes.itemInfo, g_classes.itemAmount,
            g_classes.itemDefinition, g_classes.manager, g_classes.unityObject);
    logged = true;
    if (!found) {
        err = "Inventory classes not found (game update?). See the log for details.";
        return false;
    }
    g_classes.ready = true;
    auto has = [](Il2CppClass* k, const char* n, std::vector<const char*> p) {
        return k && FindMethodPrefix(k, n, std::move(p)) ? "yes" : "NO";
    };
    Log("Methods: AddItem=%s RemoveItem=%s GetAllItemStacks=%s CreateItem=%s ItemInfo(Item,Int32)=%s ItemInfo(Int32,Item)=%s FindObjectsByType=%s",
        has(g_classes.itemCollection, "AddItem", {"ItemInfo"}),
        has(g_classes.itemCollection, "RemoveItem", {"ItemInfo"}),
        has(g_classes.itemCollection, "GetAllItemStacks", {}), has(g_classes.manager, "CreateItem", {"ItemDefinition"}),
        has(g_classes.itemInfo, ".ctor", {"Item", "Int32"}), has(g_classes.itemInfo, ".ctor", {"Int32", "Item"}),
        has(g_classes.unityObject, "FindObjectsByType", {"Type", "FindObjectsSortMode"}));
    return true;
}

std::wstring UnityName(Il2CppObject* obj) {
    if (!obj)
        return L"";
    const MethodInfo* m = FindMethod(g_classes.unityObject, "get_name", 0);
    Il2CppObject* s = Call(m, obj, {});
    return StrW((Il2CppString*)s);
}

std::vector<Il2CppObject*> FindSceneObjects(Il2CppClass* k) {
    Il2CppObject* t = TypeObject(k);
    // Unity 6: FindObjectsByType(Type, FindObjectsSortMode)
    if (const MethodInfo* m =
            FindMethod(g_classes.unityObject, "FindObjectsByType", 2, {"Type", "FindObjectsSortMode"})) {
        int32_t none = 0;
        bool ok;
        Il2CppObject* r = Call(m, nullptr, {t, &none}, &ok);
        if (ok)
            return ListItems(r);
    }
    if (const MethodInfo* m = FindMethod(g_classes.unityObject, "FindObjectsOfType", 1, {"Type"})) {
        bool ok;
        Il2CppObject* r = Call(m, nullptr, {t}, &ok);
        if (ok)
            return ListItems(r);
    }
    if (const MethodInfo* m = FindMethod(g_classes.unityObject, "FindObjectsOfType", 2, {"Type", "Boolean"})) {
        bool inc = false;
        bool ok;
        Il2CppObject* r = Call(m, nullptr, {t, &inc}, &ok);
        if (ok)
            return ListItems(r);
    }
    // Fallback: all loaded objects, keeping only those active in the scene.
    std::vector<Il2CppObject*> out;
    if (g_classes.resources) {
        if (const MethodInfo* m = FindMethod(g_classes.resources, "FindObjectsOfTypeAll", 1, {"Type"})) {
            for (Il2CppObject* o : ListItems(Call(m, nullptr, {t}))) {
                Il2CppObject* go = CallByName(o, "get_gameObject");
                bool ok;
                Il2CppObject* act = go ? CallByName(go, "get_activeInHierarchy", {}, &ok) : nullptr;
                if (act && *(bool*)il2cpp_object_unbox(act))
                    out.push_back(o);
            }
        }
    }
    return out;
}

void LogOnce(const std::string& s) {
    static std::set<std::string> done;
    if (done.insert(s).second)
        Log("Options: %s", s.c_str());
}

bool Alive(Il2CppObject* o) {
    void** p = (void**)FieldPtr(o, "m_CachedPtr");
    return p && *p;
}

std::vector<Il2CppObject*> HeldObjects(Held& held, const char* className, DWORD ms) {
    if (held.Old(ms)) {
        Il2CppClass* k = FindClass("", className);
        if (!k) {
            LogOnce(std::string("class not found: ") + className);
            return {};
        }
        held.Set(FindSceneObjects(k));
    }
    std::vector<Il2CppObject*> r;
    for (Il2CppObject* o : held.objects)
        if (Alive(o))
            r.push_back(o);
    return r;
}
