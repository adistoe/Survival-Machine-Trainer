#include "game/machine.h"

#include <windows.h>

#include <cstdint>
#include <cstring>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "core/app.h"
#include "game/options.h"
#include "game/tweaks.h"
#include "lang/lang.h"
#include "unity/il2cpp.h"
#include "unity/il2cpp_api.h"
#include "unity/scene.h"

std::wstring MT_RepairMachine() {
    g_lastError.clear();
    Il2CppClass* sc = FindClass("", "Structure");
    if (!sc)
        return L"Structure class not found.";
    int damaged = 0, repaired = 0;
    for (Il2CppObject* s : FindSceneObjects(sc)) {
        if (!strcmp(il2cpp_class_get_name(il2cpp_object_get_class(s)), "Repair"))
            continue;
        if (!BoolCall(s, "get_IsPieceBuilt"))
            continue;
        Il2CppObject* h = CallByName(s, "get_StructureHealth");
        float cur = HealthVal(h, "get_HealthValue"), mx = HealthVal(h, "get_MaxHealthValue");
        if (cur < 0 || mx <= 0 || cur >= mx - 0.01f)
            continue;
        damaged++;
        if (const MethodInfo* m = FindMethodPrefix(il2cpp_object_get_class(s), "Repair", {"Boolean"})) {
            bool useMaterials = false, ok;
            Call(m, s, {&useMaterials}, &ok);
        }
        if (HealthVal(h, "get_HealthValue") < mx - 0.01f)  // fallback: heal the health component directly
            if (const MethodInfo* hf = FindMethod(il2cpp_object_get_class(h), "HealToFull", 0))
                Call(hf, h, {});
        if (HealthVal(h, "get_HealthValue") >= mx - 0.01f)
            repaired++;
    }
    Log("Machine repair: %d damaged, %d repaired", damaged, repaired);
    if (damaged == 0)
        return T(L"Nothing to repair, the machine is in perfect condition.");
    return std::to_wstring(repaired) + T(L" of ") + std::to_wstring(damaged) + T(L" damaged parts repaired.") +
           (repaired < damaged ? T(L" (see SMTrainer.log)") : L"");
}

// Attacks and wear are separate: every player's game wears out the core components on its own, without any damage.
// So the host stops its own wear and sends the health of the components to the others.
static Held g_structures;
std::set<Il2CppObject*> g_protected;
bool g_wearOff;

static int SendHealth(const std::vector<Il2CppObject*>& components) {
    Il2CppClass* k = FindClass("", "SavePlayerData");
    if (!k)
        return 0;
    int players = 0;
    for (Il2CppObject* p : FindSceneObjects(k)) {
        if (BoolCall(p, "get_HasInputAuthority"))
            continue;  // ourselves
        Il2CppObject* object = FieldObj(p, "Object");
        int player = object ? UnboxInt(CallByName(object, "get_InputAuthority")) : 0;
        if (!player) {
            LogOnce("other player not identified, health of the components not sent");
            continue;
        }
        for (Il2CppObject* c : components) {
            float health = HealthVal(CallByName(c, "get_StructureHealth"), "get_HealthValue");
            bool ok = true;
            if (health > 0)
                CallByName(c, "SetHealthRPC", {&player, &health}, &ok);
            if (!ok)
                LogOnce("health of a component not sent: " + g_lastError);
        }
        players++;
    }
    return players;
}

// Writes to the log what happens to the components: at the start, every 5 minutes and when one loses health.
static void LogWear(const std::vector<Il2CppObject*>& components, int players) {
    static std::map<Il2CppObject*, float> last;
    static DWORD at;
    const bool start = !g_wearOff, all = start || GetTickCount() - at >= 300000;
    if (start)
        last.clear();
    if (all) {
        at = GetTickCount();
        Log("Wear: %d components, health sent to %d other players", (int)components.size(), players);
    }
    for (Il2CppObject* c : components) {
        Il2CppObject* h = CallByName(c, "get_StructureHealth");
        float health = HealthVal(h, "get_HealthValue");
        auto it = last.find(c);
        if (all || (it != last.end() && health < it->second - 0.01f)) {
            Il2CppObject* a = CallByName(h, "get_HealthAttribute");
            int* type = (int*)FieldPtr(a, "m_AutoUpdateValueType");
            float* amount = (float*)FieldPtr(a, "m_AutoUpdateAmount");
            Log("  %p %s: health %.2f of %.2f%s, wear type %d amount %.4f (game %.4f), host %d, invincible %d", c,
                ClassName(il2cpp_object_get_class(c)).c_str(), health, HealthVal(h, "get_MaxHealthValue"),
                all ? "" : (" after " + std::to_string(it->second)).c_str(), type ? *type : -1, amount ? *amount : -1,
                Original<float>(a, "m_AutoUpdateAmount"), BoolCall(c, "get_HasStateAuthority"),
                BoolCall(h, "get_Invincible"));
        }
        last[c] = health;
    }
}

void UpdateMachine(bool protect, bool noWear) {
    std::vector<Il2CppObject*> components;
    for (Il2CppObject* s : HeldObjects(g_structures, "Structure", 2000)) {
        if (IsKind(s, "Repair") || !BoolCall(s, "get_IsPieceBuilt"))
            continue;
        Il2CppObject* h = CallByName(s, "get_StructureHealth");
        if (!h)
            continue;
        const bool component = IsKind(s, "WeakPoint");
        if (component && (noWear || g_wearOff))
            if (Il2CppObject* a = CallByName(h, "get_HealthAttribute")) {
                SetField<float>(a, "m_AutoUpdateAmount", noWear ? 0 : Original<float>(a, "m_AutoUpdateAmount"));
                components.push_back(s);
            }
        if (!protect) {
            if (g_protected.erase(h))
                SetBool(h, "set_Invincible", false);
            continue;
        }
        if (!BoolCall(h, "get_Invincible")) {
            SetBool(h, "set_Invincible", true);
            g_protected.insert(h);
        }
        float cur = HealthVal(h, "get_HealthValue"), mx = HealthVal(h, "get_MaxHealthValue");
        if (cur < 0 || mx <= 0 || cur >= mx * 0.97f || (component && cur > 0 && !noWear))
            continue;  // worn, not damaged
        bool useMaterials = false;
        Call(FindMethodPrefix(il2cpp_object_get_class(s), "Repair", {"Boolean"}), s,
             {&useMaterials});  // for all players
    }
    static DWORD sent;
    static int players;
    if (noWear && (!g_wearOff || GetTickCount() - sent >= 10000)) {
        players = SendHealth(components);
        sent = GetTickCount();
    }
    if (noWear)
        LogWear(components, players);
    g_wearOff = noWear;
    if (!protect)
        g_protected.clear();
    if (!protect && !noWear)
        g_structures.Clear();
}

Held g_engine, g_burners, g_heaters;
std::map<Il2CppObject*, float> g_energy;

void UpdateFuel(double share) {
    std::map<Il2CppObject*, float> now;
    auto update = [&](Il2CppObject* o) {
        float* e = (float*)FieldPtr(o, "_energyTaken");
        if (!e) {
            LogOnce("fuel field not found");
            return;
        }
        auto last = g_energy.find(o);
        if (last != g_energy.end() && *e < last->second)
            *e += (float)((last->second - *e) * (1 - share));
        now[o] = *e;
    };
    for (Il2CppObject* o : HeldObjects(g_engine, "FuelSystem", 2000))
        update(o);
    for (Il2CppObject* o : HeldObjects(g_burners, "FuelUser", 2000))
        update(o);
    g_energy.swap(now);
}

void UpdateHeaters(double times) {
    for (Il2CppObject* h : HeldObjects(g_heaters, "Heater", 2000))
        SetField<float>(h, "range", (Original<float>(h, "range") + 3) * times - 3);  // the game adds 3 m itself
}

Held g_drive;

void UpdateGears(const Extras& x) {
    for (Il2CppObject* e : HeldObjects(g_drive, "EngineSystem", 2000)) {
        if (!BoolCall(e, "get_HasStateAuthority"))
            continue;
        std::vector<Il2CppObject*> levels = ListItems(FieldObj(FieldObj(e, "upgrade"), "upgrade"));
        if (levels.empty()) {
            LogOnce("gears of the machine not found");
            continue;
        }
        for (int i = 0; i < 3 && i < (int)levels.size(); i++)
            SetField<float>(levels[i], "vehicleSpeed", Original<float>(levels[i], "vehicleSpeed") * x.v[O_GEAR1 + i]);

        // The game uses the value when the gear is changed, so a gear already in use needs the new speed now
        int32_t* state = (int32_t*)FieldPtr(e, "_speed");  // 1 = stopped, 2 to 4 = gears
        int gear = state ? *state - 2 : -1;
        if (gear < 0 || gear >= (int)levels.size())
            continue;
        float *want = (float*)FieldPtr(levels[gear], "vehicleSpeed"),
              *now = (float*)FieldPtr(FieldObj(e, "spline"), "_followSpeed");
        const MethodInfo* set = FindMethod(il2cpp_object_get_class(e), "SetSpeed", 1);
        if (!want || !now || !set) {
            LogOnce("speed of the machine not found");
            continue;
        }
        if (*now != *want)
            Call(set, e, {want});
    }
}
