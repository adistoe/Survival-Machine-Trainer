#include "game/potions.h"

#include <windows.h>

#include <algorithm>
#include <string>
#include <vector>

#include "core/app.h"
#include "core/text.h"
#include "game/player.h"
#include "game/tweaks.h"
#include "unity/il2cpp.h"
#include "unity/il2cpp_api.h"
#include "unity/scene.h"

Potion g_potion[POTIONS] = {{"InvincibilityData", "get_Invincible"}, {"InvisibilityData", "get_Invisible"}};

static Il2CppObject* PotionContainer(Potion& p) {
    if (!p.container.objects.empty() && Alive(p.container.objects[0]))
        return p.container.objects[0];
    if (!p.container.Old(10000))
        return nullptr;
    std::vector<Il2CppObject*> best;
    size_t fewest = 0;
    Il2CppClass* k = FindClass("GrapePickers.Effects", "EffectContainer");
    const MethodInfo* all =
        k && g_classes.resources ? FindMethod(g_classes.resources, "FindObjectsOfTypeAll", 1, {"Type"}) : nullptr;
    if (all)
        for (Il2CppObject* c : ListItems(Call(all, nullptr, {TypeObject(k)}))) {
            std::vector<Il2CppObject*> effects = ListItems(FieldObj(c, "allEffects"));
            if (std::none_of(effects.begin(), effects.end(), [&](Il2CppObject* e) {
                    Il2CppObject* d = FieldObj(e, "data");
                    return d && IsKind(d, p.data);
                }))
                continue;
            Log("%s: %s with %d effect(s)", p.data, Narrow(UnityName(c)).c_str(), (int)effects.size());
            if (best.empty() || effects.size() < fewest) {
                best = {c};
                fewest = effects.size();
            }
        }
    if (best.empty())
        LogOnce(std::string("no effect found: ") + p.data);
    p.container.Set(best);
    return best.empty() ? nullptr : best[0];
}

int MT_Potions() {
    int found = 0;
    for (int i = 0; i < POTIONS; i++)
        if (PotionContainer(g_potion[i]))
            found |= 1 << i;
    return found;
}

// When the effect has to be renewed: after half of its time, 0 if it does not end
static DWORD RenewAfter(const Potion& p, Il2CppObject* container, Il2CppObject* user) {
    DWORD renew = 0;
    for (Il2CppObject* e : ListItems(FieldObj(container, "allEffects"))) {
        Il2CppObject* d = FieldObj(e, "data");
        if (!d || !IsKind(d, p.data))
            continue;
        Il2CppObject* t = CallByName(e, "GetDuration", {user, container});
        float seconds = t ? *(float*)il2cpp_object_unbox(t) : 0;
        if (seconds > 0 && seconds < 86400)
            renew = (DWORD)(seconds * 500);
    }
    return renew;
}

// Is the effect still there, or is it too early to try again?
static bool StillWorks(const Potion& p, Il2CppObject* health) {
    if (!p.user)
        return false;
    const DWORD age = GetTickCount() - p.at;
    return age < 1000 || (BoolCall(health, p.active) && (!p.renew || age < p.renew));
}

void UpdatePotion(Potion& p, bool on) {
    if (!on && !p.user)
        return;
    Il2CppObject *user = Player(P_EFFECTS), *h = Player(P_HEALTH);
    if (!user || !h)
        return;
    if (p.user != user)
        p.user = nullptr;  // another game
    if (!on && !p.user)
        return;
    Il2CppObject* c = PotionContainer(p);
    Il2CppClass* k = il2cpp_object_get_class(user);
    const MethodInfo *add = FindMethod(k, "Register", 2, {"EffectContainer", "IApplier"}),
                     *remove = FindMethod(k, "Remove", 1, {"EffectContainer"});
    if (!c || !add || !remove) {
        LogOnce("effects not available");
        p.user = nullptr;
        return;
    }
    if (!on) {
        Call(remove, user, {c});
        p.user = nullptr;
        return;
    }
    if (StillWorks(p, h) || HealthVal(h, "get_HealthValue") <= 0)
        return;
    if (p.user)
        Call(remove, user, {c});  // no old timer may end the new effect
    bool ok;
    Call(add, user, {c, user}, &ok);
    p.user = user;
    p.at = GetTickCount();
    p.renew = ok ? RenewAfter(p, c, user) : 0;
}
