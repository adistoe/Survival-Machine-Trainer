#include "game/player.h"

#include <windows.h>

#include <algorithm>
#include <string>
#include <vector>

#include "lang/lang.h"
#include "unity/il2cpp.h"
#include "unity/il2cpp_api.h"
#include "unity/scene.h"

Il2CppObject* LocalPlayerNetworkObject() {
    Il2CppClass* spd = FindClass("", "SavePlayerData");
    if (!spd)
        return nullptr;
    Il2CppClass* noClass = FindClass("Fusion", "NetworkObject");
    for (Il2CppObject* p : FindSceneObjects(spd)) {
        if (!BoolCall(p, "get_HasInputAuthority"))
            continue;
        bool ok;
        // Fusion exposes the owning NetworkObject as property or field depending on the version.
        if (Il2CppObject* no = CallByName(p, "get_Object", {}, &ok))
            return no;
        if (Il2CppObject* no = FieldObj(p, "Object"))
            return no;
        // Last resort: the NetworkObject component on the player's GameObject.
        Il2CppObject* go = CallByName(p, "get_gameObject");
        if (go && noClass && g_classes.gameObject)
            if (const MethodInfo* gc = FindMethodPrefix(g_classes.gameObject, "GetComponent", {"Type"}))
                if (il2cpp_method_get_param_count(gc) == 1)
                    if (Il2CppObject* no = Call(gc, go, {TypeObject(noClass)}, &ok))
                        return no;
    }
    return nullptr;
}

Held g_player;

Il2CppObject* Component(Il2CppObject* go, const char* ns, const char* className) {
    Il2CppClass* k = FindClass(ns, className);
    if (!go || !k || !g_classes.gameObject)
        return nullptr;
    for (const char* get : {"GetComponent", "GetComponentInChildren", "GetComponentInParent"}) {
        const MethodInfo* m = FindMethodPrefix(g_classes.gameObject, get, {"Type"});
        if (!m || il2cpp_method_get_param_count(m) != 1)
            continue;
        bool ok;
        Il2CppObject* c = Call(m, go, {TypeObject(k)}, &ok);
        if (ok && c && Alive(c))
            return c;
    }
    LogOnce(std::string("component not found on the player: ") + className);
    return nullptr;
}

Il2CppObject* Player(int part) {
    bool lost = g_player.objects.size() != P_COUNT || !Alive(g_player.objects[P_SAVE]);
    static DWORD searched;
    if (lost ? GetTickCount() - searched > 500 : g_player.Old(5000)) {
        searched = GetTickCount();
        std::vector<Il2CppObject*> parts(P_COUNT, nullptr);
        if (Il2CppClass* k = FindClass("", "SavePlayerData"))
            for (Il2CppObject* p : FindSceneObjects(k))
                if (BoolCall(p, "get_HasInputAuthority")) {
                    parts[P_SAVE] = p;
                    break;
                }
        if (Il2CppObject* p = parts[P_SAVE]) {
            Il2CppObject* go = CallByName(p, "get_gameObject");
            parts[P_HEALTH] = FieldObj(p, "playerHealth");
            if (!parts[P_HEALTH])
                parts[P_HEALTH] = Component(go, "", "CharacterHealth");
            parts[P_MOVE] = Component(go, "Opsive", "UltimateCharacterLocomotion");
            parts[P_SCALING] = Component(go, "", "LocalCombatScaling");
            parts[P_SKIN] = Component(go, "", "SkinManager");
            parts[P_STAMINA] = Component(go, "", "StaminaController");
            parts[P_EFFECTS] = Component(go, "GrapePickers", "EffectsController");
            g_player.Set(parts);
        } else
            g_player.Clear();
    }
    Il2CppObject* o = g_player.objects.size() == P_COUNT ? g_player.objects[part] : nullptr;
    return o && Alive(o) ? o : nullptr;
}

Il2CppObject* Ability(const char* name) {
    Il2CppObject* move = Player(P_MOVE);
    if (!move)
        return nullptr;
    for (const char* list : {"get_Abilities", "get_ItemAbilities"})
        for (Il2CppObject* a : ListItems(CallByName(move, list)))
            if (a && IsKind(a, name))
                return a;
    LogOnce(std::string("ability not found: ") + name);
    return nullptr;
}

bool MT_SaveLoaded(std::string& err) {
    if (!InitApi(err))
        return false;
    Il2CppClass* players = FindClass("", "SavePlayerData");
    if (!players) {
        err = "Player class not found (game update?).";
        return false;
    }
    const std::vector<Il2CppObject*> all = FindSceneObjects(players);
    return std::any_of(all.begin(), all.end(), [](Il2CppObject* p) { return BoolCall(p, "get_HasInputAuthority"); });
}

bool MT_IsClient() {
    std::string err;
    if (!InitApi(err))
        return false;
    Il2CppClass *players = FindClass("", "SavePlayerData"), *clocks = FindClass("", "DayAndNightTimeMenager");
    if (!players || !clocks)
        return false;
    std::vector<Il2CppObject*> all = FindSceneObjects(players), clock = FindSceneObjects(clocks);
    if (clock.empty() ||
        std::none_of(all.begin(), all.end(), [](Il2CppObject* p) { return BoolCall(p, "get_HasInputAuthority"); }))
        return false;
    return !BoolCall(clock[0], "get_HasStateAuthority");
}

std::wstring MT_Teleport() {
    Il2CppObject* a = Ability("ToFarAbility");
    if (!a)
        return T(L"Player not found. Load a save first.");
    bool notify = false, ok = false;
    Call(FindMethodPrefix(il2cpp_object_get_class(a), "ForceTeleportation", {"Boolean"}), a, {&notify}, &ok);
    return ok ? T(L"Teleporting to the machine in 5 seconds \u2026")
              : T(L"The teleport did not work (see SMTrainer.log).");
}
