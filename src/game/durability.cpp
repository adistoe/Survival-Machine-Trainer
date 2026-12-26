#include "game/durability.h"

#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include "core/app.h"
#include "core/text.h"
#include "game/item_collections.h"
#include "lang/lang.h"
#include "unity/il2cpp.h"
#include "unity/il2cpp_api.h"
#include "unity/scene.h"

float GetDur(Il2CppObject* item) {
    const MethodInfo* m = FindMethodPrefix(g_classes.inventory, "GetDurability", {"Item"});
    if (!m)
        return -1;
    bool ok;
    Il2CppObject* r = Call(m, nullptr, {item}, &ok);
    return (ok && r) ? *(float*)il2cpp_object_unbox(r) : -1;
}

static bool AttrNumber(Il2CppObject* v, float& out) {
    if (!v)
        return false;
    const char* n = il2cpp_class_get_name(il2cpp_object_get_class(v));
    void* d = il2cpp_object_unbox(v);
    if (!strcmp(n, "Single")) {
        out = *(float*)d;
        return true;
    }
    if (!strcmp(n, "Int32")) {
        out = (float)*(int32_t*)d;
        return true;
    }
    if (!strcmp(n, "UInt32")) {
        out = (float)*(uint32_t*)d;
        return true;
    }
    if (!strcmp(n, "Double")) {
        out = (float)*(double*)d;
        return true;
    }
    return false;
}

static std::vector<Il2CppObject*> AttributeList(Il2CppObject* obj) {
    if (!obj)
        return {};
    const MethodInfo* m = FindMethod(il2cpp_object_get_class(obj), "GetAttributeList", 0);
    bool ok;
    Il2CppObject* r = m ? Call(m, obj, {}, &ok) : nullptr;
    return ListItems(r);
}

static int g_attrLogged = 0;

static void LogAttributes(Il2CppObject* item, const char* label) {
    std::string out;
    for (Il2CppObject* a : AttributeList(item)) {
        std::string n = Narrow(StrW((Il2CppString*)CallByName(a, "get_Name")));
        bool ok;
        Il2CppObject* v = CallByName(a, "GetValueAsObject", {}, &ok);
        float f;
        std::string val =
            AttrNumber(v, f)
                ? std::to_string(f)
                : (v ? "<" + std::string(il2cpp_class_get_name(il2cpp_object_get_class(v))) + ">" : "null");
        out += n + "=" + val + "; ";
    }
    Log("Attributes %s: %s", label, out.c_str());
}

float MaxDurFor(Il2CppObject* item, Il2CppObject* def) {
    for (Il2CppObject* src : {item, def}) {
        for (Il2CppObject* a : AttributeList(src)) {
            std::string n = Lower8(Narrow(StrW((Il2CppString*)CallByName(a, "get_Name"))));
            bool isMax = n.find("max") != std::string::npos &&
                         (n.find("durab") != std::string::npos || n.find("health") != std::string::npos);
            if (!isMax)
                continue;
            bool ok;
            float f;
            if (AttrNumber(CallByName(a, "GetValueAsObject", {}, &ok), f) && f > 0)
                return f;
        }
    }
    Il2CppObject* defItem = def ? CallByName(def, "get_DefaultItem") : nullptr;
    float d = defItem ? GetDur(defItem) : -1;
    return d > 0 ? d : -1;
}

static bool RepairItem(Il2CppObject* coll, Il2CppObject* stack) {
    Il2CppObject* item = CallByName(stack, "get_Item");
    Il2CppObject* def = item ? CallByName(item, "get_ItemDefinition") : nullptr;
    if (!def || !IsUniqueDef(def))
        return false;
    float cur = GetDur(item), mx = MaxDurFor(item, def);
    if (g_attrLogged < 3) {
        g_attrLogged++;
        LogAttributes(item, Narrow(UnityName(def)).c_str());
        Log("Durability %g / maximum %g", cur, mx);
    }
    if (mx <= 0) {
        g_lastError = "maximum durability of this item is unknown (see SMTrainer.log)";
        return false;
    }
    if (cur < 0 || cur >= mx)
        return false;
    if (const MethodInfo* m = FindMethodPrefix(g_classes.inventory, "SetDurability", {"Item", "Single"})) {
        bool ok;
        Call(m, nullptr, {item, &mx}, &ok);
        if (GetDur(item) >= mx - 0.001f)
            return true;
    }
    // Fallback: write the item's "Durability" attribute directly.
    for (Il2CppObject* a : AttributeList(item)) {
        std::string n = Lower8(Narrow(StrW((Il2CppString*)CallByName(a, "get_Name"))));
        if (n != "durability")
            continue;
        Il2CppClass* ac = il2cpp_object_get_class(a);
        const MethodInfo* so = FindMethodPrefix(ac, "SetOverrideValue", {"Single"});
        if (!so)
            so = FindMethodPrefix(ac, "SetValue", {"Single"});
        if (!so) {
            Log("Repair: no setter on attribute %s", ClassName(ac).c_str());
            break;
        }
        bool ok;
        CallPrefix(so, a, {&mx}, &ok);
        if (const MethodInfo* rv = FindMethod(il2cpp_object_get_class(item), "ReevaluateAttributes", 0))
            Call(rv, item, {});
        break;
    }
    bool done = GetDur(item) >= mx - 0.001f;
    if (!done) {
        Log("Repair: durability still %g after both attempts", GetDur(item));
        g_lastError = "the game did not accept the new durability (see SMTrainer.log)";
    }
    return done;
}

std::wstring MT_Repair(Il2CppObject* coll, Il2CppObject* stack) {
    g_lastError.clear();
    if (!StillInGame(coll))
        return T(L"This inventory no longer exists. Please click \u201CRefresh\u201D.");
    int n = 0, cand = 0;
    for (Il2CppObject* s : CollectionStacks(coll)) {
        if (stack && s != stack)
            continue;
        Il2CppObject* item = CallByName(s, "get_Item");
        Il2CppObject* def = item ? CallByName(item, "get_ItemDefinition") : nullptr;
        if (!def || !IsUniqueDef(def))
            continue;
        cand++;
        if (RepairItem(coll, s))
            n++;
    }
    if (n > 0)
        NotifyCollChanged(coll);
    if (stack && cand == 0)
        return T(L"This item has no durability (only tools, weapons and gear do).");
    if (n == 0)
        return g_lastError.empty() ? std::wstring(T(L"Nothing to repair, everything is already in perfect condition."))
                                   : T(L"Repair failed: ") + W(g_lastError);
    return std::to_wstring(n) + T(L" item(s) repaired.");
}
