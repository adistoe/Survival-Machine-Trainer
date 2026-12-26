#include "game/zombies.h"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <random>
#include <string>
#include <vector>

#include "core/app.h"
#include "core/text.h"
#include "game/player.h"
#include "game/time_of_day.h"
#include "game/tweaks.h"
#include "game/weapons.h"
#include "lang/lang.h"
#include "unity/il2cpp.h"
#include "unity/il2cpp_api.h"
#include "unity/scene.h"

// Damage by the player, so that the kill counts for them
static void DamageByPlayer(Il2CppObject* health, Il2CppObject* attacker, float amount, bool headshot) {
    Il2CppClass* k = il2cpp_object_get_class(health);
    bool ok = false;
    if (headshot) {
        int32_t type = HIT_HEADSHOT;
        float range = 0;
        if (const MethodInfo* m = FindMethod(k, "Damage", 4, {"Single", "NetworkObject", "SFXUse", "Single"}))
            Call(m, health, {&amount, attacker, &type, &range}, &ok);
        else
            Log("Kill all: headshots not available");
    }
    if (ok)
        return;
    const MethodInfo* m = FindMethodPrefix(k, "Damage", {"Single", "NetworkObject"});
    if (m && il2cpp_method_get_param_count(m) == 2)
        Call(m, health, {&amount, attacker}, &ok);
}

static bool KillZombie(Il2CppObject* health, Il2CppObject* attacker, bool headshot) {
    float hp = HealthVal(health, "get_HealthValue"), sh = HealthVal(health, "get_ShieldValue");
    float amount = (hp > 0 ? hp : 0) + (sh > 0 ? sh : 0);
    amount = amount * 10.0f + 10000.0f;  // generous margin for armor/difficulty modifiers
    if (attacker)
        DamageByPlayer(health, attacker, amount, headshot);
    if (!BoolCall(health, "IsAlive"))
        return true;
    // Fallback (not credited to a player): immediate death
    if (const MethodInfo* d = FindMethod(il2cpp_object_get_class(health), "ImmediateDeath", 0))
        Call(d, health, {});
    return !BoolCall(health, "IsAlive");
}

std::wstring MT_KillAllZombies(bool headshots) {
    g_lastError.clear();
    Il2CppClass* ec = FindClass("", "EnemyController");
    if (!ec)
        return L"EnemyController class not found.";
    Il2CppObject* attacker = LocalPlayerNetworkObject();
    if (!attacker)
        Log("Kill all: local player NetworkObject not found, kills will not be credited");
    int alive = 0, killed = 0;
    for (Il2CppObject* e : FindSceneObjects(ec)) {
        Il2CppObject* health = BoolCall(e, "get_IsAlive") ? FieldObj(e, "myHealth") : nullptr;
        if (!health)
            continue;
        alive++;
        killed += KillZombie(health, attacker, headshots);
    }
    Log("Kill all: %d alive, %d killed, attacker %s", alive, killed, attacker ? "set" : "missing");
    if (alive == 0)
        return T(L"No living zombies found nearby.");
    return std::to_wstring(killed) + T(L" of ") + std::to_wstring(alive) + T(L" zombies killed") +
           (attacker ? T(L" (credited to you).") : T(L" (could not be credited to you)."));
}

CalmState g_calm;

static void SetWeakPoints(Il2CppObject* clock, Il2CppObject* points) {
    Il2CppObject** p = (Il2CppObject**)FieldPtr(clock, "_weakPoints");
    void* f = nullptr;
    for (Il2CppClass* k = il2cpp_object_get_class(clock); k && !f; k = il2cpp_class_get_parent(k))
        f = il2cpp_class_get_field_from_name(k, "_weakPoints");
    if (g_il2cpp.setField && f)
        g_il2cpp.setField(clock, f, points);
    else if (p)
        *p = points;
}

void UpdateCalm(bool on) {
    for (Il2CppObject* a : HeldObjects(g_calm.areas, "ChaseAreaActivator", 2000))
        SetField<float>(a, "distanceToActivateArea", on ? 0 : Original<float>(a, "distanceToActivateArea"));
    if (!on) {
        if (g_calm.weakPoints.objects.size() == 2 && Alive(g_calm.weakPoints.objects[0]) &&
            !FieldObj(g_calm.weakPoints.objects[0], "_weakPoints"))
            SetWeakPoints(g_calm.weakPoints.objects[0], g_calm.weakPoints.objects[1]);
        g_calm.weakPoints.Clear();
        g_calm.areas.Clear();
        g_calm.nights.Clear();
        return;
    }
    for (Il2CppObject* c : HeldObjects(g_time.clocks, "DayAndNightTimeMenager", 2000)) {
        if (!FieldPtr(c, "_weakPoints")) {
            LogOnce("weak points not found");
            continue;
        }
        if (!BoolCall(c, "get_HasStateAuthority"))
            return;
        if (Il2CppObject* points = FieldObj(c, "_weakPoints")) {
            g_calm.weakPoints.Set({c, points});
            SetWeakPoints(c, nullptr);
        }
    }
    for (Il2CppObject* n : HeldObjects(g_calm.nights, "VehicleCombatManager", 2000)) {
        int32_t* wave = (int32_t*)FieldPtr(n, "currentWaveStatus");  // 3 = waiting for the night, 4 = over
        if (wave && *wave < 3)
            CallByName(n, "StopNight");  // an attack is going on: no more waves
    }
}

// The chosen types that the game has loaded
static std::vector<int> UsableTypes(Il2CppObject* net, const std::vector<int>& types) {
    std::vector<int> usable;
    for (Il2CppObject* e : ListItems(FieldObj(net, "allEnemy"))) {
        int* t = (int*)FieldPtr(e, "type");
        if (t && FieldObj(e, "manager") && std::find(types.begin(), types.end(), *t) != types.end())
            usable.push_back(*t);
    }
    return usable;
}

// A spawner that is always there (used by quests and at night)
static Il2CppObject* FindSpawner() {
    for (const char* owner : {"CombatFacade", "VehicleCombatManager"})
        if (Il2CppClass* k = FindClass("", owner))
            for (Il2CppObject* o : FindSceneObjects(k)) {
                Il2CppObject* spawner = FieldObj(o, "spawner");
                if (spawner && Alive(spawner))
                    return spawner;
            }
    return nullptr;
}

static bool ReadPosition(Il2CppObject* component, float (&at)[3]) {
    Il2CppObject* transform = CallByName(component, "get_transform");
    Il2CppObject* position = transform ? CallByName(transform, "get_position") : nullptr;
    if (position)
        memcpy(at, il2cpp_object_unbox(position), sizeof(at));
    return position != nullptr;
}

// Spawns one zombie of a random type around a place.
static bool SpawnZombie(const MethodInfo* spawn, Il2CppObject* spawner, const float (&at)[3],
                        const std::vector<int>& types) {
    static std::mt19937 rng(GetTickCount());
    double angle = std::uniform_real_distribution<double>(0, 6.2832)(rng),
           distance = std::uniform_real_distribution<double>(7, 14)(rng);
    float p[3] = {(float)(at[0] + std::cos(angle) * distance), at[1] + 3,
                  (float)(at[2] + std::sin(angle) * distance)};  // the game puts them on the ground below
    int type = types[std::uniform_int_distribution<size_t>(0, types.size() - 1)(rng)];
    bool machineCombat = false, ok = false;
    float zero = 0;
    Il2CppObject* zombie = Call(spawn, spawner, {p, &type, nullptr, &machineCombat, &zero, &zero}, &ok);
    return ok && zombie;
}

int MT_SpawnZombies(int count, const std::vector<int>& types, std::wstring& problem) {
    auto fail = [&](const std::wstring& why) {
        problem = why;
        return 0;
    };
    std::string err;
    if (!InitApi(err))
        return fail(W(err));
    Il2CppObject* move = Player(P_MOVE);
    if (!move)
        return fail(T(L"Player not found. Load a save first."));
    Il2CppClass* nk = FindClass("", "NetworkEnemySpawner");
    const MethodInfo* get = nk ? FindMethod(nk, "get_Instance", 0) : nullptr;
    Il2CppObject* net = get ? Call(get, nullptr, {}) : nullptr;
    if (!net || !Alive(net))
        return fail(T(L"No zombies can be spawned here."));
    if (!BoolCall(net, "get_HasStateAuthority"))
        return fail(T(L"Only the host can spawn zombies."));
    const std::vector<int> usable = UsableTypes(net, types);
    if (usable.empty())
        return fail(T(L"The game does not offer these types here."));

    Il2CppObject* spawner = FindSpawner();
    const MethodInfo* spawn =
        spawner ? FindMethodPrefix(il2cpp_object_get_class(spawner), "Spawn",
                                   {"Vector3", "EnemyType", "Transform", "Boolean", "Single", "Single"})
                : nullptr;
    float at[3];
    if (!ReadPosition(move, at) || !spawn) {
        LogOnce(spawn ? "player position not found" : "enemy spawner not found");
        return fail(T(L"No zombies can be spawned here."));
    }
    for (int i = 0; i < count; i++)
        if (!SpawnZombie(spawn, spawner, at, usable)) {
            problem = T(L"The game refused to spawn more zombies (see SMTrainer.log).");
            return i;
        }
    return count;
}
