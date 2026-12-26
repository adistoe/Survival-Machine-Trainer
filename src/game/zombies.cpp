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
        if (!BoolCall(e, "get_IsAlive"))
            continue;
        Il2CppObject* h = FieldObj(e, "myHealth");
        if (!h)
            continue;
        alive++;
        float hp = HealthVal(h, "get_HealthValue"), sh = HealthVal(h, "get_ShieldValue");
        float amount = (hp > 0 ? hp : 0) + (sh > 0 ? sh : 0);
        amount = amount * 10.0f + 10000.0f;  // generous margin for armor/difficulty modifiers
        bool ok = false;
        if (attacker && headshots) {
            int32_t type = HIT_HEADSHOT;
            float range = 0;
            if (const MethodInfo* m = FindMethod(il2cpp_object_get_class(h), "Damage", 4,
                                                 {"Single", "NetworkObject", "SFXUse", "Single"}))
                Call(m, h, {&amount, attacker, &type, &range}, &ok);
            else
                Log("Kill all: headshots not available");
        }
        if (attacker && !ok)
            if (const MethodInfo* m =
                    FindMethodPrefix(il2cpp_object_get_class(h), "Damage", {"Single", "NetworkObject"}))
                if (il2cpp_method_get_param_count(m) == 2)
                    Call(m, h, {&amount, attacker}, &ok);
        if (!BoolCall(h, "IsAlive")) {
            killed++;
            continue;
        }
        // Fallback (not credited to a player): immediate death
        if (const MethodInfo* d = FindMethod(il2cpp_object_get_class(h), "ImmediateDeath", 0))
            Call(d, h, {}, &ok);
        if (!BoolCall(h, "IsAlive"))
            killed++;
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

int MT_SpawnZombies(int count, const std::vector<int>& types, std::wstring& problem) {
    std::string err;
    if (!InitApi(err)) {
        problem = W(err);
        return 0;
    }
    Il2CppObject* move = Player(P_MOVE);
    if (!move) {
        problem = T(L"Player not found. Load a save first.");
        return 0;
    }
    Il2CppClass* nk = FindClass("", "NetworkEnemySpawner");
    const MethodInfo* get = nk ? FindMethod(nk, "get_Instance", 0) : nullptr;
    Il2CppObject* net = get ? Call(get, nullptr, {}) : nullptr;
    if (!net || !Alive(net)) {
        problem = T(L"No zombies can be spawned here.");
        return 0;
    }
    if (!BoolCall(net, "get_HasStateAuthority")) {
        problem = T(L"Only the host can spawn zombies.");
        return 0;
    }

    // Types the game has loaded, and a spawner that is always there (used by quests and at night)
    std::vector<int> usable;
    for (Il2CppObject* e : ListItems(FieldObj(net, "allEnemy"))) {
        int* t = (int*)FieldPtr(e, "type");
        if (t && FieldObj(e, "manager") && std::find(types.begin(), types.end(), *t) != types.end())
            usable.push_back(*t);
    }
    if (usable.empty()) {
        problem = T(L"The game does not offer these types here.");
        return 0;
    }
    Il2CppObject* spawner = nullptr;
    for (const char* owner : {"CombatFacade", "VehicleCombatManager"})
        if (Il2CppClass* k = FindClass("", owner))
            for (Il2CppObject* o : FindSceneObjects(k))
                if (!spawner) {
                    spawner = FieldObj(o, "spawner");
                    if (spawner && !Alive(spawner))
                        spawner = nullptr;
                }
    const MethodInfo* spawn =
        spawner ? FindMethodPrefix(il2cpp_object_get_class(spawner), "Spawn",
                                   {"Vector3", "EnemyType", "Transform", "Boolean", "Single", "Single"})
                : nullptr;
    Il2CppObject* transform = CallByName(move, "get_transform");
    Il2CppObject* position = transform ? CallByName(transform, "get_position") : nullptr;
    if (!spawn || !position) {
        LogOnce(spawn ? "player position not found" : "enemy spawner not found");
        problem = T(L"No zombies can be spawned here.");
        return 0;
    }

    static std::mt19937 rng(GetTickCount());
    float at[3];
    memcpy(at, il2cpp_object_unbox(position), sizeof(at));
    int done = 0;
    for (int i = 0; i < count; i++) {
        double angle = std::uniform_real_distribution<double>(0, 6.2832)(rng),
               distance = std::uniform_real_distribution<double>(7, 14)(rng);
        float p[3] = {(float)(at[0] + std::cos(angle) * distance), at[1] + 3,
                      (float)(at[2] + std::sin(angle) * distance)};  // the game puts them on the ground below
        int type = usable[std::uniform_int_distribution<size_t>(0, usable.size() - 1)(rng)];
        bool machineCombat = false, ok = false;
        float zero = 0;
        Il2CppObject* zombie = Call(spawn, spawner, {p, &type, nullptr, &machineCombat, &zero, &zero}, &ok);
        if (!ok || !zombie) {
            problem = T(L"The game refused to spawn more zombies (see SMTrainer.log).");
            break;
        }
        done++;
    }
    return done;
}
