#include "game/item_names.h"

#include <cwctype>
#include <string>
#include <unordered_map>
#include <vector>

#include "core/app.h"
#include "core/text.h"
#include "game/localization.h"
#include "lang/lang.h"
#include "unity/il2cpp.h"
#include "unity/il2cpp_api.h"
#include "unity/scene.h"

static std::wstring Prettify(const std::wstring& id) {
    std::wstring out;
    for (wchar_t ch : id) {
        wchar_t c = (ch == L'_') ? L' ' : ch;
        if (c == L' ' && (out.empty() || out.back() == L' '))
            continue;
        out += c;
    }
    while (!out.empty() && out.back() == L' ')
        out.pop_back();
    return out;
}

NameTables g_nameTables;

static std::wstring NormKey(const std::wstring& s) {
    std::wstring o;
    for (wchar_t c : s)
        if (iswalnum(c))
            o += (wchar_t)towlower(c);
    return o;
}

static void BuildTableNames(const std::string& wanted) {
    g_nameTables.all.clear();
    g_nameTables.items.clear();
    g_nameTables.locale = wanted;
    Il2CppClass* st = FindClass("UnityEngine.Localization.Tables", "StringTable");
    const MethodInfo* fa =
        g_classes.resources ? FindMethod(g_classes.resources, "FindObjectsOfTypeAll", 1, {"Type"}) : nullptr;
    if (!st || !fa) {
        Log("Tables: StringTable class or FindObjectsOfTypeAll missing");
        return;
    }
    bool ok;
    auto tables = ListItems(Call(fa, nullptr, {TypeObject(st)}, &ok));
    bool logTables = !g_nameTables.tried;
    g_nameTables.tried = true;
    if (logTables)
        Log("Tables: %zu string tables loaded, wanted locale \"%s\"", tables.size(), wanted.c_str());
    for (Il2CppObject* t : tables) {
        std::string code = Lower8(LocaleCode(CallByName(t, "get_LocaleIdentifier", {}, &ok)));
        Il2CppObject* shared = CallByName(t, "get_SharedData", {}, &ok);
        std::string tname =
            shared ? Narrow(StrW((Il2CppString*)CallByName(shared, "get_TableCollectionName", {}, &ok))) : "?";
        auto entries = shared ? ListItems(CallByName(shared, "get_Entries", {}, &ok)) : std::vector<Il2CppObject*>{};
        if (logTables) {
            std::string sample;
            for (size_t i = 0; i < entries.size() && i < 4; i++)
                sample += Narrow(StrW((Il2CppString*)CallByName(entries[i], "get_Key", {}, &ok))) + " | ";
            Log("  table \"%s\" [%s] %zu entries, e.g. %s", tname.c_str(), code.c_str(), entries.size(),
                sample.c_str());
        }
        if (wanted.empty() || code.rfind(wanted, 0) != 0)
            continue;
        const MethodInfo* ge = FindMethodPrefix(il2cpp_object_get_class(t), "GetEntry", {"String"});
        if (!ge)
            continue;
        for (Il2CppObject* e : entries) {
            Il2CppString* key = (Il2CppString*)CallByName(e, "get_Key", {}, &ok);
            if (!key)
                continue;
            Il2CppObject* te = CallPrefix(ge, t, {key}, &ok);
            if (!te)
                continue;
            Il2CppObject* v = CallByName(te, "get_Value", {}, &ok);
            if (!v)
                v = CallByName(te, "get_LocalizedValue", {}, &ok);
            std::wstring text = StrW((Il2CppString*)v);
            if (text.empty())
                continue;
            std::wstring nk = NormKey(StrW(key));
            g_nameTables.all.emplace(nk, text);
            if (tname.find("ItemDefinition") != std::string::npos)
                g_nameTables.items.emplace(nk, text);
        }
    }
    Log("Tables: %zu texts indexed for locale \"%s\"", g_nameTables.all.size(), wanted.c_str());
}

static std::wstring TableName(const std::wstring& id) {
    std::string wanted = g_language.choice == 1 ? "de" : g_language.choice == 2 ? "en" : GameLocaleCode();
    if (!g_nameTables.tried || wanted != g_nameTables.locale)
        BuildTableNames(wanted);
    if (g_nameTables.all.empty())
        return L"";
    std::wstring n = NormKey(id);
    const std::wstring cands[] = {n, n + L"name", n + L"title", L"item" + n, L"itemname" + n, n + L"itemname"};
    // 1) exact key in the item definition table
    for (const std::wstring& k : cands) {
        auto it = g_nameTables.items.find(k);
        if (it != g_nameTables.items.end())
            return it->second;
    }
    // 2) fuzzy: an item table key that starts or ends with the ID (shortest wins, no descriptions)
    const std::wstring* best = nullptr;
    size_t bestLen = (size_t)-1;
    if (n.size() >= 4)
        for (auto& kv : g_nameTables.items) {
            const std::wstring& k = kv.first;
            if (k.size() <= n.size() || k.find(L"description") != std::wstring::npos || k.find(L"desc") == k.size() - 4)
                continue;
            bool starts = k.compare(0, n.size(), n) == 0;
            bool ends = k.compare(k.size() - n.size(), n.size(), n) == 0;
            if ((starts || ends) && k.size() < bestLen) {
                best = &kv.second;
                bestLen = k.size();
            }
        }
    if (best) {
        if (g_nameTables.hitsLogged++ < 5)
            Log("Tables (fuzzy): %s -> %s", Narrow(id).c_str(), Narrow(*best).c_str());
        return *best;
    }
    // 3) exact key in any other table
    for (const std::wstring& k : cands) {
        auto it = g_nameTables.all.find(k);
        if (it != g_nameTables.all.end())
            return it->second;
    }
    return L"";
}

std::wstring DisplayName(Il2CppObject* def) {
    if (!def)
        return L"";
    auto it = g_nameTables.cache.find(def);
    if (it != g_nameTables.cache.end())
        return it->second;
    std::wstring id = UnityName(def);
    std::wstring res = TableName(id);
    if (res.empty())
        res = Translate(def, id);
    if (res.empty())
        res = Prettify(id);
    g_nameTables.cache[def] = res;
    return res;
}

void ItemNames(Il2CppObject* item, std::wstring& name, std::wstring& id) {
    Il2CppObject* def = CallByName(item, "get_ItemDefinition");
    id = UnityName(def);
    name = DisplayName(def);
    if (id.empty())
        id = T(L"(unknown)");
}
