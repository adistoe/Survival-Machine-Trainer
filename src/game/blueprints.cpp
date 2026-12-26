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

// Asks the game about a recipe; fallback is the answer if it does not reply.
static bool Ask(Il2CppObject* research, const char* question, Il2CppObject* recipe, bool fallback) {
    bool ok;
    Il2CppObject* r = CallByName(research, question, {recipe}, &ok);
    return ok && r ? *(bool*)il2cpp_object_unbox(r) : fallback;
}

struct UnlockResult {
    std::vector<Il2CppObject*> recipes;  // all that can be unlocked
    int before = 0;
    int added = 0;
    bool failed = false;
};

static UnlockResult UnlockAll(Il2CppObject* research, const std::vector<Il2CppObject*>& all) {
    const int CAPACITY = 2000;  // of the shared list
    UnlockResult res;
    res.before = UnboxInt(CallByName(CallByName(research, "GetSaveData"), "get_Count"), CAPACITY);
    for (Il2CppObject* r : all) {
        if (!UnboxInt(CallByName(r, "get_ID")) || Ask(research, "IsBasic", r, true))
            continue;
        res.recipes.push_back(r);
        if (res.failed || Ask(research, "IsRecipeUnlocked", r, true))
            continue;
        bool ok = false;
        if (res.before + res.added < CAPACITY)
            CallByName(research, "UnlockDebug", {r}, &ok);
        if (ok && Ask(research, "IsRecipeUnlocked", r, false))
            res.added++;
        else
            res.failed = true;
    }
    return res;
}

static std::vector<Il2CppObject*> RunningQuests(const char* className) {
    std::vector<Il2CppObject*> out;
    Il2CppClass* q = FindClass("", className);
    const MethodInfo* all =
        q && g_classes.resources ? FindMethod(g_classes.resources, "FindObjectsOfTypeAll", 1, {"Type"}) : nullptr;
    if (all)
        for (Il2CppObject* o : ListItems(Call(all, nullptr, {TypeObject(q)}))) {
            int* state = (int*)FieldPtr(o, "_subtaskState");
            if (state && (*state == 1 || *state == 2))
                out.push_back(o);  // active or visible
        }
    return out;
}

static bool IsInCategory(Il2CppObject* recipe, Il2CppObject* category) {
    Il2CppObject* c = CallByName(recipe, "get_Category");
    if (!c || c == category)
        return c != nullptr;
    const std::vector<Il2CppObject*> parents = ListItems(CallByName(c, "get_Parents"));
    return std::find(parents.begin(), parents.end(), category) != parents.end();
}

// Does a quest that searches for something accept this recipe?
static bool Fits(Il2CppObject* quest, int searchFor, Il2CppObject* recipe) {
    switch (searchFor) {
    case 2:  // any blueprint
        return true;
    case 3:
        return recipe == FieldObj(quest, "craftingRecipe");
    case 4:
        return IsInCategory(recipe, FieldObj(quest, "craftingCategory"));
    }
    return false;
}

// Recipes that running quests wait for
static std::set<Il2CppObject*> QuestRecipes(Il2CppObject* research, const std::vector<Il2CppObject*>& recipes) {
    std::set<Il2CppObject*> out;
    for (Il2CppObject* q : RunningQuests("SubTaskFindOrCreateUnlocker")) {
        Il2CppObject* r = FieldObj(q, "itemRecipe");
        if (r && std::find(recipes.begin(), recipes.end(), r) != recipes.end() &&
            Ask(research, "IsRecipeUnlocked", r, false))
            out.insert(r);
    }
    for (Il2CppObject* q : RunningQuests("SubTaskFindData")) {
        int* what = (int*)FieldPtr(q, "searchFor");
        if (!what || *what < 2)
            continue;  // places
        for (Il2CppObject* r : recipes)
            if (Fits(q, *what, r) && Ask(research, "IsRecipeUnlocked", r, false)) {
                out.insert(r);
                break;
            }
    }
    return out;
}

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

    const UnlockResult res = UnlockAll(research, ListItems(Call(get, nullptr, {})));
    if (res.recipes.empty())
        return T(L"No blueprints found. Load a save first.");

    // Quests that are already running only react to the message
    const std::set<Il2CppObject*> tell = QuestRecipes(research, res.recipes);
    for (Il2CppObject* r : tell) {
        int id = UnboxInt(CallByName(r, "get_ID"));
        bool randomized = false;
        CallByName(research, "NotifyOfUnlockedRecipeRPC", {&id, &randomized});
    }
    Log("Blueprints: %d recipes, %d unlocked before, %d added, %d quests informed%s", (int)res.recipes.size(),
        res.before, res.added, (int)tell.size(), res.failed ? ", stopped" : "");
    if (res.failed)
        return std::to_wstring(res.added) + T(L" blueprints unlocked, then the game refused (see SMTrainer.log).");
    return res.added ? std::to_wstring(res.added) + T(L" blueprints unlocked for all players.")
                     : T(L"All blueprints are already unlocked.");
}
