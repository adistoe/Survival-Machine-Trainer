#include "game/weapons.h"

#include <windows.h>

#include <algorithm>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "game/options.h"
#include "game/player.h"
#include "game/tweaks.h"
#include "unity/il2cpp.h"
#include "unity/il2cpp_api.h"
#include "unity/scene.h"

WeaponState g_weaponState;

static void SetHeadshot(Il2CppObject* weapon, bool on) {
    SetField<int32_t>(weapon, "m_DamageType", on ? (int32_t)HIT_HEADSHOT : Original<int32_t>(weapon, "m_DamageType"));
    SetField<float>(weapon, "m_CriticalHitChance", on ? -1e6 : Original<float>(weapon, "m_CriticalHitChance"));
}

static void SetProjectiles(bool on) {
    Il2CppClass* k = FindClass("Opsive", "TrajectoryObject");
    const MethodInfo* all =
        k && g_classes.resources ? FindMethod(g_classes.resources, "FindObjectsOfTypeAll", 1, {"Type"}) : nullptr;
    if (!all) {
        LogOnce("projectiles not found");
        return;
    }
    for (Il2CppObject* o : ListItems(Call(all, nullptr, {TypeObject(k)}))) {
        std::wstring name = UnityName(o);
        auto it = g_weaponState.projectiles.find(name.substr(0, name.find(L"(Clone)")));
        int32_t* type = (int32_t*)FieldPtr(o, "m_DamageType");
        if (type && it != g_weaponState.projectiles.end())
            *type = on ? HIT_HEADSHOT : it->second;
    }
}

static void StopHeadshots() {
    for (Il2CppObject* w : g_weaponState.weapons.objects)
        if (Alive(w))
            SetHeadshot(w, false);
    if (!g_weaponState.projectiles.empty())
        SetProjectiles(false);
    g_weaponState.projectiles.clear();
    g_weaponState.weapons.Clear();
}

// Finds the weapons of the player. Those that are no longer theirs get their values back.
static bool FindWeapons(Il2CppObject* move) {
    Il2CppObject* go = CallByName(move, "get_gameObject");
    const MethodInfo* get = g_classes.gameObject
                                ? FindMethod(g_classes.gameObject, "GetComponentsInChildren", 2, {"Type", "Boolean"})
                                : nullptr;
    if (!go || !get) {
        LogOnce("weapons not found");
        return false;
    }
    std::vector<Il2CppObject*> mine;
    bool inactive = true;  // weapons that are not in the hand
    for (const char* kind : {"ShootableWeapon", "MeleeWeapon"})
        if (Il2CppClass* k = FindClass("Opsive", kind))
            for (Il2CppObject* w : ListItems(Call(get, go, {TypeObject(k), &inactive})))
                mine.push_back(w);
    for (Il2CppObject* w : g_weaponState.weapons.objects)
        if (Alive(w) && std::find(mine.begin(), mine.end(), w) == mine.end())
            SetHeadshot(w, false);
    g_weaponState.weapons.Set(mine);
    return true;
}

// Remembers the own type of a weapon's projectile. Returns whether it is a new one.
static bool RememberProjectile(Il2CppObject* weapon) {
    Il2CppObject* prefab = FieldObj(weapon, "m_Projectile");
    if (!prefab || !Alive(prefab))
        return false;
    Il2CppObject* p = Component(prefab, "Opsive", "TrajectoryObject");
    int32_t* type = (int32_t*)FieldPtr(p, "m_DamageType");
    if (!type || *type == HIT_HEADSHOT)
        return false;
    g_weaponState.projectiles.insert({UnityName(prefab), *type});
    return true;
}

void UpdateHeadshots(bool on) {
    if (!on) {
        StopHeadshots();
        return;
    }
    Il2CppObject* move = Player(P_MOVE);
    if (!move)
        return;
    const bool search = g_weaponState.weapons.Old(2000);
    if (search && !FindWeapons(move))
        return;
    bool fresh = false;
    for (Il2CppObject* w : g_weaponState.weapons.objects) {
        if (!Alive(w))
            continue;
        SetHeadshot(w, true);
        if (search && RememberProjectile(w))
            fresh = true;
    }
    if (fresh)
        SetProjectiles(true);
}

void UpdateReload(const Extras& x) {
    static DWORD since;
    Il2CppObject* r = Ability("Reload");
    if (!r || !BoolCall(r, "get_IsActive")) {
        since = 0;
        return;
    }
    DWORD now = GetTickCount() | 1;
    if (!since)
        since = now;
    bool* started = (bool*)FieldPtr(r, "_animationStarted");
    float* duration = (float*)FieldPtr(r, "_reloadDuration");
    if (!started || !duration) {
        LogOnce("reload fields not found");
        return;
    }
    if (!x.On(O_INSTANT) && (!*started || now - since < *duration * 1000 / x.v[O_RELOAD]))
        return;
    for (const char* step : {"OnItemReload", "OnItemReloadComplete"})
        for (const char* slot : {"", "FirstSlot", "SecondSlot", "ThirdSlot"})
            if (BoolCall(r, "get_IsActive"))
                CallByName(r, (std::string(step) + slot).c_str());
    since = 0;
}
