#include "game/player_options.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <map>
#include <vector>

#include "game/options.h"
#include "game/player.h"
#include "game/potions.h"
#include "game/tweaks.h"
#include "unity/il2cpp.h"
#include "unity/il2cpp_api.h"
#include "unity/scene.h"

PlayerChanges g_playerChanges;

void UpdateHealth(Extras x) {
    Il2CppObject* h = Player(P_HEALTH);
    if (!h)
        return;
    UpdatePotion(g_potion[POTION_GOD], x.guest && x.On(O_GOD));
    UpdatePotion(g_potion[POTION_INVISIBLE], x.guest && x.On(O_INVISIBLE));
    if (x.guest)
        x.v[O_GOD] = x.v[O_INVISIBLE] = 0;  // the rest is for the host
    if (x.On(O_GOD)) {
        if (!BoolCall(h, "get_Invincible"))
            SetBool(h, "set_Invincible", true);
        g_playerChanges.god = true;
        float cur = HealthVal(h, "get_HealthValue"), mx = HealthVal(h, "get_MaxHealthValue");
        if (cur > 0 && mx > 0 && cur < mx * 0.99f)
            CallByName(h, "HealToFull");  // hunger and similar effects
    } else if (g_playerChanges.god) {
        SetBool(h, "set_Invincible", false);
        g_playerChanges.god = false;
    }

    if (x.On(O_INVISIBLE) ? !BoolCall(h, "get_Invisible") : g_playerChanges.invisible) {
        SetBool(h, "set_Invisible", x.On(O_INVISIBLE));  // enemies ignore the player
        if (Il2CppObject* s = Player(P_SKIN))
            SetBool(s, "SetInvisible", x.On(O_INVISIBLE));  // look of the potion
    }
    g_playerChanges.invisible = x.On(O_INVISIBLE);
}

void UpdateStamina() {
    Il2CppObject* s = Player(P_STAMINA);
    float cur = HealthVal(s, "get_Value"), mx = HealthVal(s, "get_MaxValue");
    if (!s || mx <= 0 || cur >= mx)
        return;
    if (const MethodInfo* m = FindMethod(il2cpp_object_get_class(s), "set_Value", 1))
        Call(m, s, {&mx});
    else
        LogOnce("method not found: set_Value");
}

void UpdateJump(const Extras& x) {
    Il2CppObject* j = Ability("Jump");
    if (!j)
        return;
    if (Changed<float>(j, "m_AirborneJumpForce") || Changed<int32_t>(j, "m_AirborneJumpFrames"))
        g_tweaks.erase(
            {j, "m_MaxAirborneJumpCount"});  // jump boots were put on: their number of jumps counts as the original
    double k = std::sqrt(x.v[O_JUMP]);       // the height grows with the square of the force
    double force = Original<float>(j, "m_Force"), count = Original<int32_t>(j, "m_MaxAirborneJumpCount");
    bool boots = count != 0;  // the game itself already allows another jump
    double airForce = boots ? Original<float>(j, "m_AirborneJumpForce") : force;
    double airFrames = Original<int32_t>(j, boots ? "m_AirborneJumpFrames" : "m_Frames");
    bool more = x.v[O_JUMPS] > 1;
    if (!boots && !more) {
        airForce = Original<float>(j, "m_AirborneJumpForce");
        airFrames = Original<int32_t>(j, "m_AirborneJumpFrames");
    }
    SetField<float>(j, "m_Force", force * k);
    SetField<float>(j, "m_AirborneJumpForce", airForce * k);
    SetField<int32_t>(j, "m_AirborneJumpFrames", airFrames);
    SetField<int32_t>(j, "m_MaxAirborneJumpCount", count < 0 ? count : std::max(count, x.v[O_JUMPS] - 1));
}

// Walking speed. Buffs of the game add to the acceleration and later take the same amount away again, while other
// states may set it to a fixed value (crouching). A changed value that is still close to ours comes from a buff. Our
// own value is slightly off, so that it never equals one of the game by chance.
static struct {
    Il2CppObject* move;
    float base[3], set[3];
} g_speed;

void UpdateSpeed(const Extras& x) {
    Il2CppObject* move = Player(P_MOVE);
    float* a = move ? (float*)FieldPtr(move, "m_MotorAcceleration") : nullptr;
    if (!a || (!x.On(O_SPEED) && g_speed.move != move)) {
        if (move && !a)
            LogOnce("field not found: m_MotorAcceleration");
        return;
    }
    if (g_speed.move != move) {
        g_speed.move = move;
        for (int i = 0; i < 3; i++)
            g_speed.base[i] = g_speed.set[i] = a[i];
    }
    float toSet = 0, toBase = 0, size = 0;
    for (int i = 0; i < 3; i++) {
        toSet += std::fabs(a[i] - g_speed.set[i]);
        toBase += std::fabs(a[i] - g_speed.base[i]);
        size += std::fabs(g_speed.set[i]);
    }
    bool buff = toSet < toBase && toSet > size * 1e-3f;
    if (toSet > size * 1e-5f)
        for (int i = 0; i < 3; i++)
            g_speed.base[i] = buff ? a[i] - (g_speed.set[i] - g_speed.base[i]) : a[i];
    double times = x.On(O_SPEED) ? x.v[O_SPEED] * 1.0001 : 1;
    for (int i = 0; i < 3; i++)
        a[i] = g_speed.set[i] = (float)(g_speed.base[i] * times);

    static struct {
        Il2CppObject* move;
        float base[3], set[3];
    } air;  // buffs do not touch the acceleration in the air

    if (float* p = (float*)FieldPtr(move, "m_MotorAirborneAcceleration")) {
        if (air.move != move || p[0] != air.set[0] || p[2] != air.set[2]) {
            air.move = move;
            for (int i = 0; i < 3; i++)
                air.base[i] = p[i];
        }
        for (int i = 0; i < 3; i++)
            p[i] = air.set[i] = (float)(air.base[i] * times);
    }
    if (!x.On(O_SPEED))
        g_speed.move = nullptr;
}

// Speed of the glider. The lowest speed stays, so that braking still works.
void UpdateGlider(const Extras& x) {
    if (!x.On(O_GLIDE) && !g_playerChanges.glider)
        return;
    Il2CppObject* g = Ability("GliderAbility");
    if (!g)
        return;
    for (const char* f : {"basicSpeed", "maxSpeed"})
        SetField<float>(g, f, Original<float>(g, f) * x.v[O_GLIDE]);
    g_playerChanges.glider = x.On(O_GLIDE);
}

// The game adds up all modifiers of a character (buffs, equipment). One more entry of our own changes damage and wear
// for the local player only. Values of StatType in the game:
enum { STAT_DAMAGE = 0, STAT_DURABILITY = 6, STAT_DAMAGE_REDUCTION = 13 };

static void SetModifier(int stat, bool on, float value) {
    Il2CppObject* s = Player(P_SCALING);
    Il2CppObject* all = s ? FieldObj(s, "_globalModifiers") : nullptr;
    bool ok = false;
    Il2CppObject* list = all ? CallByName(all, "get_Item", {&stat}, &ok) : nullptr;
    if (!list) {
        if (s)
            LogOnce("modifier list not found");
        return;
    }
    std::vector<Il2CppObject*> items = ListItems(list);
    Il2CppObject* mine = g_playerChanges.modifiers.count(stat) ? g_playerChanges.modifiers[stat] : nullptr;
    bool present = mine && std::find(items.begin(), items.end(), mine) != items.end();
    Il2CppClass* k = il2cpp_object_get_class(s);
    if (!on) {
        if (present)
            Call(FindMethodPrefix(k, "RemoveModifier", {"StatType", "ModifierData"}), s, {&stat, mine});
        g_playerChanges.modifiers.erase(stat);
        return;
    }
    if (!present) {
        Il2CppClass* mk = FindClass("", "ModifierData");
        const MethodInfo* add = FindMethodPrefix(k, "AddModifier", {"StatType", "ModifierData"});
        if (!mk || !add) {
            LogOnce("modifiers not available");
            return;
        }
        mine = il2cpp_object_new(mk);
        CallByName(mine, ".ctor");
        float* from = (float*)FieldPtr(mine, "MinHealth");
        float* to = (float*)FieldPtr(mine, "maxHealth");
        if (!from || !to || !FieldPtr(mine, "Value")) {
            LogOnce("modifier fields not found");
            return;
        }
        *from = -1;
        *to = 1e9f;  // independent of the player's health
        Call(add, s, {&stat, mine}, &ok);
        if (!ok)
            return;
        g_playerChanges.modifiers[stat] = mine;
    }
    *(float*)FieldPtr(mine, "Value") = value;
}

void UpdateModifiers(const Extras& x) {
    SetModifier(STAT_DAMAGE, x.On(O_DEAL), (float)(x.v[O_DEAL] - 1));
    SetModifier(STAT_DAMAGE_REDUCTION, x.On(O_TAKE), (float)(1 - x.v[O_TAKE] / 100));
    SetModifier(STAT_DURABILITY, x.On(O_NOWEAR), 1e6f);  // the game divides the wear by this
}
