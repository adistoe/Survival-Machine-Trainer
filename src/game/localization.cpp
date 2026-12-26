#include "game/localization.h"

#include <algorithm>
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

// Reads from a label of the game's inventory how it looks up the names. Returns whether it has a table.
static bool ReadItemView(Il2CppObject* view) {
    Il2CppObject* event = CallByName(view, "get_LocalizeStringEvent");
    Il2CppObject* text = event ? CallByName(event, "get_StringReference") : nullptr;
    Il2CppObject* table = text ? CallByName(text, "get_TableReference") : nullptr;
    if (!table)
        return false;
    uint32_t align;
    int32_t size = il2cpp_class_value_size(il2cpp_object_get_class(table), &align);
    if (size <= 0 || size > 256)
        return false;
    uint8_t* data = (uint8_t*)il2cpp_object_unbox(table);
    g_loc.tableRef.assign(data, data + size);
    g_loc.attrName = StrW((Il2CppString*)CallByName(view, "get_AttributeName"));
    g_loc.keyFormat = StrW((Il2CppString*)CallByName(view, "get_KeyFormat"));
    g_loc.underscores = BoolCall(view, "get_ReplaceWhiteSpaceWithUnderscores");
    const MethodInfo* getName = FindMethod(il2cpp_object_get_class(table), "get_TableCollectionName", 0);
    Il2CppObject* name = getName ? Call(getName, data, {}) : nullptr;  // struct: call with the unboxed pointer
    Log("Localization: table=\"%s\" attribute=\"%s\" format=\"%s\" underscores=%d",
        Narrow(StrW((Il2CppString*)name)).c_str(), Narrow(g_loc.attrName).c_str(), Narrow(g_loc.keyFormat).c_str(),
        (int)g_loc.underscores);
    return true;
}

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
    for (Il2CppObject* view : ListItems(fa ? Call(fa, nullptr, {TypeObject(liv)}) : nullptr))
        if (ReadItemView(view)) {
            g_loc.ok = true;
            return;
        }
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

NameLanguage g_language;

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
    if (!g_language.logged) {
        g_language.logged = true;
        Log("Languages in game: %s", all.c_str());
    }
    return hit;
}

static std::wstring TranslationKey(Il2CppObject* def, const std::wstring& id) {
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
        std::replace(key.begin(), key.end(), L' ', L'_');
    return key;
}

// Asks the game for a text. ok is false if a call failed, not if there is no translation.
static std::wstring LocalizedText(const std::wstring& key, bool& ok) {
    Il2CppObject* entry = Call(g_loc.entryFromString, nullptr, {il2cpp_string_new(Narrow(key).c_str())}, &ok);
    ok = ok && entry;
    if (!ok)
        return L"";
    Il2CppObject* text = il2cpp_object_new(g_loc.locStringClass);
    std::vector<uint8_t> table = g_loc.tableRef;
    Call(g_loc.lsCtor, text, {table.data(), il2cpp_object_unbox(entry)}, &ok);
    if (!ok)
        return L"";
    if (g_language.choice != 0 && g_language.locale)
        if (const MethodInfo* set = FindMethodPrefix(g_loc.locStringClass, "set_LocaleOverride", {"Locale"}))
            Call(set, text, {g_language.locale});
    Il2CppObject* s = Call(g_loc.lsGet, text, {}, &ok);
    return ok ? StrW((Il2CppString*)s) : L"";
}

std::wstring Translate(Il2CppObject* def, const std::wstring& id) {
    InitLocalization();
    if (!g_loc.ok)
        return L"";
    const std::wstring key = TranslationKey(def, id);
    bool ok;
    std::wstring res = LocalizedText(key, ok);
    if (!ok && ++g_loc.fails > 15 && g_loc.hits == 0) {
        g_loc.ok = false;
        Log("Localization disabled (only errors)");
    }
    if (res.empty() || res.rfind(L"No translation found", 0) == 0 || res == key)
        return L"";
    g_loc.hits++;
    if (g_loc.logged < 4) {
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
