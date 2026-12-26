#include "game/localization.h"

#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include "core/app.h"
#include "core/text.h"
#include "unity/il2cpp.h"
#include "unity/il2cpp_api.h"
#include "unity/scene.h"

LocInfo g_loc;

static void InitLocalization() {
    if (g_loc.tried)
        return;
    g_loc.tried = true;
    Il2CppClass* liv = FindClass("Opsive.UltimateInventorySystem.Integrations.UnityLocalization", "LocalizeItemView");
    g_loc.entryRefClass = FindClass("UnityEngine.Localization.Tables", "TableEntryReference");
    g_loc.locStringClass = FindClass("UnityEngine.Localization", "LocalizedString");
    if (!liv || !g_loc.entryRefClass || !g_loc.locStringClass || !g_classes.resources) {
        Log("Localization: classes missing");
        return;
    }
    g_loc.entryFromString = FindMethodPrefix(g_loc.entryRefClass, "op_Implicit", {"String"});
    g_loc.lsCtor = FindMethodPrefix(g_loc.locStringClass, ".ctor", {"TableReference", "TableEntryReference"});
    g_loc.lsGet = FindMethod(g_loc.locStringClass, "GetLocalizedString", 0);
    if (!g_loc.entryFromString || !g_loc.lsCtor || !g_loc.lsGet) {
        Log("Localization: methods missing");
        return;
    }
    const MethodInfo* fa = FindMethod(g_classes.resources, "FindObjectsOfTypeAll", 1, {"Type"});
    for (Il2CppObject* o : ListItems(fa ? Call(fa, nullptr, {TypeObject(liv)}) : nullptr)) {
        Il2CppObject* lse = CallByName(o, "get_LocalizeStringEvent");
        Il2CppObject* ls = lse ? CallByName(lse, "get_StringReference") : nullptr;
        bool ok;
        Il2CppObject* tr = ls ? CallByName(ls, "get_TableReference", {}, &ok) : nullptr;
        if (!tr)
            continue;
        uint32_t al;
        int32_t sz = il2cpp_class_value_size(il2cpp_object_get_class(tr), &al);
        if (sz <= 0 || sz > 256)
            continue;
        g_loc.tableRef.assign((uint8_t*)il2cpp_object_unbox(tr), (uint8_t*)il2cpp_object_unbox(tr) + sz);
        g_loc.attrName = StrW((Il2CppString*)CallByName(o, "get_AttributeName"));
        g_loc.keyFormat = StrW((Il2CppString*)CallByName(o, "get_KeyFormat"));
        g_loc.underscores = BoolCall(o, "get_ReplaceWhiteSpaceWithUnderscores");
        const MethodInfo* gtn = FindMethod(il2cpp_object_get_class(tr), "get_TableCollectionName", 0);
        Il2CppObject* tname =
            gtn ? Call(gtn, il2cpp_object_unbox(tr), {}) : nullptr;  // struct: call with the unboxed pointer
        Log("Localization: table=\"%s\" attribute=\"%s\" format=\"%s\" underscores=%d",
            Narrow(StrW((Il2CppString*)tname)).c_str(), Narrow(g_loc.attrName).c_str(), Narrow(g_loc.keyFormat).c_str(),
            (int)g_loc.underscores);
        g_loc.ok = true;
        break;
    }
    if (!g_loc.ok)
        Log("Localization: no item view with a string table found");
}

static std::wstring AttributeValue(Il2CppObject* def, const std::wstring& attr) {
    const MethodInfo* tg = FindMethodPrefix(il2cpp_object_get_class(def), "TryGetAttribute", {"String"});
    if (!tg)
        return L"";
    Il2CppObject* attribute = nullptr;
    bool inc = true, ok;
    Il2CppString* an = il2cpp_string_new(Narrow(attr).c_str());
    Il2CppObject* r = CallPrefix(tg, def, {an, &attribute, &inc}, &ok);
    if (!ok || !r || !*(bool*)il2cpp_object_unbox(r) || !attribute)
        return L"";
    for (const char* mn : {"GetValueAsObject", "get_ValueAsObject", "GetValue", "get_Value"}) {
        const MethodInfo* m = FindMethod(il2cpp_object_get_class(attribute), mn, 0);
        if (!m)
            continue;
        Il2CppObject* v = Call(m, attribute, {}, &ok);
        if (!ok || !v)
            continue;
        if (!strcmp(il2cpp_class_get_name(il2cpp_object_get_class(v)), "String"))
            return StrW((Il2CppString*)v);
        return StrW((Il2CppString*)CallByName(v, "ToString"));
    }
    if (g_loc.logged++ < 1) {
        std::string ms;
        void* it = nullptr;
        for (Il2CppClass* c = il2cpp_object_get_class(attribute); c; c = il2cpp_class_get_parent(c)) {
            it = nullptr;
            while (const MethodInfo* m = il2cpp_class_get_methods(c, &it))
                if (il2cpp_method_get_param_count(m) == 0) {
                    ms += il2cpp_method_get_name(m);
                    ms += " ";
                }
        }
        Log("Localization: attribute value not readable (%s). Methods: %s",
            ClassName(il2cpp_object_get_class(attribute)).c_str(), ms.c_str());
    }
    return L"";
}

int g_lang = 0;
Il2CppObject* g_localeOverride = nullptr;
static bool g_localeLogged = false;

Il2CppObject* FindLocale(const char* prefix) {
    Il2CppClass* lsc = FindClass("UnityEngine.Localization.Settings", "LocalizationSettings");
    const MethodInfo* gal = lsc ? FindMethod(lsc, "get_AvailableLocales", 0) : nullptr;
    bool ok;
    Il2CppObject* prov = gal ? Call(gal, nullptr, {}, &ok) : nullptr;
    if (!prov) {
        Log("Languages: AvailableLocales not found");
        return nullptr;
    }
    std::string all;
    Il2CppObject* hit = nullptr;
    for (Il2CppObject* loc : ListItems(CallByName(prov, "get_Locales"))) {
        Il2CppObject* idb = CallByName(loc, "get_Identifier", {}, &ok);
        const MethodInfo* gc = idb ? FindMethod(il2cpp_object_get_class(idb), "get_Code", 0) : nullptr;
        std::string code = gc ? Narrow(StrW((Il2CppString*)Call(gc, il2cpp_object_unbox(idb), {}))) : "";
        all += code + " ";
        if (!hit && Lower8(code).rfind(prefix, 0) == 0)
            hit = loc;
    }
    if (!g_localeLogged) {
        g_localeLogged = true;
        Log("Languages in game: %s", all.c_str());
    }
    return hit;
}

std::wstring Translate(Il2CppObject* def, const std::wstring& id) {
    InitLocalization();
    if (!g_loc.ok)
        return L"";
    std::wstring value = g_loc.attrName.empty() ? id : AttributeValue(def, g_loc.attrName);
    if (value.empty())
        value = id;
    std::wstring key = g_loc.keyFormat;
    size_t p = key.find(L"{0}");
    if (key.empty())
        key = value;
    else if (p != std::wstring::npos)
        key.replace(p, 3, value);
    if (g_loc.underscores)
        for (auto& ch : key)
            if (ch == L' ')
                ch = L'_';
    bool ok;
    Il2CppObject* entry = Call(g_loc.entryFromString, nullptr, {il2cpp_string_new(Narrow(key).c_str())}, &ok);
    if (!ok || !entry) {
        if (++g_loc.fails > 15 && g_loc.hits == 0)
            g_loc.ok = false;
        return L"";
    }
    Il2CppObject* ls = il2cpp_object_new(g_loc.locStringClass);
    std::vector<uint8_t> tr = g_loc.tableRef;
    Call(g_loc.lsCtor, ls, {tr.data(), il2cpp_object_unbox(entry)}, &ok);
    if (!ok) {
        if (++g_loc.fails > 15 && g_loc.hits == 0)
            g_loc.ok = false;
        return L"";
    }
    if (g_lang != 0 && g_localeOverride)
        if (const MethodInfo* so = FindMethodPrefix(g_loc.locStringClass, "set_LocaleOverride", {"Locale"}))
            Call(so, ls, {g_localeOverride});
    Il2CppObject* s = Call(g_loc.lsGet, ls, {}, &ok);
    std::wstring res = ok ? StrW((Il2CppString*)s) : L"";
    if (!ok && ++g_loc.fails > 15 && g_loc.hits == 0) {
        g_loc.ok = false;
        Log("Localization disabled (only errors)");
    }
    if (res.rfind(L"No translation found", 0) == 0 || res == key)
        res.clear();
    if (!res.empty())
        g_loc.hits++;
    if (g_loc.logged < 4 && !res.empty()) {
        g_loc.logged++;
        Log("Localization: %s -> %s", Narrow(key).c_str(), Narrow(res).c_str());
    }
    return res;
}

std::string LocaleCode(Il2CppObject* identBoxed) {
    if (!identBoxed)
        return "";
    const MethodInfo* gc = FindMethod(il2cpp_object_get_class(identBoxed), "get_Code", 0);
    return gc ? Narrow(StrW((Il2CppString*)Call(gc, il2cpp_object_unbox(identBoxed), {}))) : "";
}

std::string GameLocaleCode() {
    Il2CppClass* lsc = FindClass("UnityEngine.Localization.Settings", "LocalizationSettings");
    const MethodInfo* gs = lsc ? FindMethod(lsc, "get_SelectedLocale", 0) : nullptr;
    bool ok;
    Il2CppObject* loc = gs ? Call(gs, nullptr, {}, &ok) : nullptr;
    return loc ? Lower8(LocaleCode(CallByName(loc, "get_Identifier", {}, &ok))) : "";
}
