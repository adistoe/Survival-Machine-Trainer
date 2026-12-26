#include "game/blueprints.h"

#include <algorithm>
#include <set>
#include <string>
#include <vector>

#include "core/app.h"
#include "core/text.h"
#include "lang/lang.h"
#include "unity/il2cpp.h"
#include "unity/il2cpp_api.h"
#include "unity/scene.h"

std::wstring MT_UnlockBlueprints() {
    std::string err;
    if (!InitApi(err))
        return W(err);
    Il2CppClass* k = FindClass("", "NetworkedResearchManager");
    Il2CppClass* inv = FindClass("Opsive.UltimateInventorySystem.Core", "InventorySystemManager");
    std::vector<Il2CppObject*> managers;
    if (k)
        managers = FindSceneObjects(k);
    const MethodInfo* get = inv ? FindMethod(inv, "GetAllCraftingrecipies", 0) : nullptr;
    if (managers.empty() || !get)
        return T(L"No blueprints found. Load a save first.");
    Il2CppObject* research = managers[0];
    if (!BoolCall(research, "get_HasStateAuthority"))
        return T(L"Only the host can unlock blueprints.");

    auto is = [&](const char* name, Il2CppObject* recipe, bool def) {
        bool ok;
        Il2CppObject* r = CallByName(research, name, {recipe}, &ok);
        return ok && r ? *(bool*)il2cpp_object_unbox(r) : def;
    };
    const int CAPACITY = 2000;  // of the shared list
    int used = UnboxInt(CallByName(CallByName(research, "GetSaveData"), "get_Count"), CAPACITY), added = 0;
    std::vector<Il2CppObject*> recipes;
    bool failed = false;
    for (Il2CppObject* r : ListItems(Call(get, nullptr, {}))) {
        if (!UnboxInt(CallByName(r, "get_ID")) || is("IsBasic", r, true))
            continue;
        recipes.push_back(r);
        if (failed || is("IsRecipeUnlocked", r, true))
            continue;
        bool ok = false;
        if (used + added < CAPACITY)
            CallByName(research, "UnlockDebug", {r}, &ok);
        if (ok && is("IsRecipeUnlocked", r, false))
            added++;
        else
            failed = true;
    }
    if (recipes.empty())
        return T(L"No blueprints found. Load a save first.");

    // Quests that are already running only react to the message
    std::set<Il2CppObject*> tell;
    auto running = [](const char* name) {
        std::vector<Il2CppObject*> out;
        Il2CppClass* q = FindClass("", name);
        const MethodInfo* m =
            q && g_classes.resources ? FindMethod(g_classes.resources, "FindObjectsOfTypeAll", 1, {"Type"}) : nullptr;
        if (m)
            for (Il2CppObject* o : ListItems(Call(m, nullptr, {TypeObject(q)}))) {
                int* state = (int*)FieldPtr(o, "_subtaskState");
                if (state && (*state == 1 || *state == 2))
                    out.push_back(o);  // active or visible
            }
        return out;
    };
    auto known = [&](Il2CppObject* r) {
        return r && std::find(recipes.begin(), recipes.end(), r) != recipes.end() && is("IsRecipeUnlocked", r, false);
    };
    for (Il2CppObject* q : running("SubTaskFindOrCreateUnlocker"))
        if (Il2CppObject* r = FieldObj(q, "itemRecipe"))
            if (known(r))
                tell.insert(r);
    for (Il2CppObject* q : running("SubTaskFindData")) {
        int* what = (int*)FieldPtr(q, "searchFor");
        if (!what || *what < 2)
            continue;  // places
        Il2CppObject *recipe = FieldObj(q, "craftingRecipe"), *category = FieldObj(q, "craftingCategory");
        for (Il2CppObject* r : recipes) {
            bool fits = *what == 2;  // any blueprint
            if (*what == 3)
                fits = r == recipe;
            if (*what == 4) {
                Il2CppObject* c = CallByName(r, "get_Category");
                fits = c && c == category;
                if (c && !fits)
                    for (Il2CppObject* p : ListItems(CallByName(c, "get_Parents")))
                        fits |= p == category;
            }
            if (fits && known(r)) {
                tell.insert(r);
                break;
            }
        }
    }
    for (Il2CppObject* r : tell) {
        int id = UnboxInt(CallByName(r, "get_ID"));
        bool randomized = false;
        CallByName(research, "NotifyOfUnlockedRecipeRPC", {&id, &randomized});
    }
    Log("Blueprints: %d recipes, %d unlocked before, %d added, %d quests informed%s", (int)recipes.size(), used, added,
        (int)tell.size(), failed ? ", stopped" : "");
    if (failed)
        return std::to_wstring(added) + T(L" blueprints unlocked, then the game refused (see SMTrainer.log).");
    return added ? std::to_wstring(added) + T(L" blueprints unlocked for all players.")
                 : T(L"All blueprints are already unlocked.");
}
