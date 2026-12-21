// SMTrainerCore.dll - inventory editor for Survival Machine.
// Loaded into the running game. Does not modify any game files.
// All access to game objects runs on the game's main thread
// (via a window message to the Unity window, see SMTrainerLoader.dll).

#define UNICODE
#define _UNICODE
#include <windows.h>
#include <commctrl.h>
#include <tlhelp32.h>
#include <string>
#include <vector>
#include <functional>
#include <algorithm>
#include <unordered_map>
#include <cstdio>
#include <cstdarg>
#include <cwctype>
#include "il2cpp_api.h"
#include "loader_api.h"
#include "ui_strings.h"

// UI language: true = German texts from ui_strings.h, false = English.
static bool g_uiDe = false;
static const wchar_t* T(const wchar_t* en) {
    if (!g_uiDe || !en) return en;
    for (const UiString& u : kUiStrings) if (!wcscmp(u.en, en)) return u.de;
    return en;
}

// ---------------------------------------------------------------- API loading
#define IL2CPP_DEF(ret, name, args) name##_t name = nullptr;
IL2CPP_FUNCS(IL2CPP_DEF)
#undef IL2CPP_DEF

bool il2cpp_load_api(HMODULE ga, char* missing, size_t len) {
    bool ok = true;
    missing[0] = 0;
#define IL2CPP_LOAD(ret, name, args) \
    name = (name##_t)GetProcAddress(ga, #name); \
    if (!name) { ok = false; strncat(missing, #name " ", len - strlen(missing) - 1); }
    IL2CPP_FUNCS(IL2CPP_LOAD)
#undef IL2CPP_LOAD
    return ok;
}

// ---------------------------------------------------------------- Logging
static wchar_t g_logPath[MAX_PATH];
static HMODULE g_self;

static void Log(const char* fmt, ...) {
    FILE* f = _wfopen(g_logPath, L"a");
    if (!f) return;
    SYSTEMTIME st; GetLocalTime(&st);
    fprintf(f, "[%02d:%02d:%02d] ", st.wHour, st.wMinute, st.wSecond);
    va_list ap; va_start(ap, fmt); vfprintf(f, fmt, ap); va_end(ap);
    fputc('\n', f);
    fclose(f);
}

static std::string Narrow(const std::wstring& w) {
    if (w.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), nullptr, 0, nullptr, nullptr);
    std::string s(n, 0);
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), &s[0], n, nullptr, nullptr);
    return s;
}

// ---------------------------------------------------------------- IL2CPP helpers
static std::wstring StrW(Il2CppString* s) {
    if (!s) return L"";
    int32_t n = il2cpp_string_length(s);
    const uint16_t* c = il2cpp_string_chars(s);
    if (!c || n <= 0) return L"";
    return std::wstring((const wchar_t*)c, (size_t)n);
}

static std::string ClassName(Il2CppClass* k) {
    if (!k) return "?";
    std::string ns = il2cpp_class_get_namespace(k) ? il2cpp_class_get_namespace(k) : "";
    std::string n = il2cpp_class_get_name(k) ? il2cpp_class_get_name(k) : "";
    return ns.empty() ? n : ns + "." + n;
}

// Finds a class in all loaded assemblies. nsPrefix filters the namespace (empty = any).
static Il2CppClass* FindClass(const char* nsPrefix, const char* name) {
    size_t count = 0;
    const Il2CppAssembly** asms = il2cpp_domain_get_assemblies(il2cpp_domain_get(), &count);
    Il2CppClass* fallback = nullptr;
    for (size_t a = 0; a < count; a++) {
        const Il2CppImage* img = il2cpp_assembly_get_image(asms[a]);
        size_t n = il2cpp_image_get_class_count(img);
        for (size_t i = 0; i < n; i++) {
            Il2CppClass* k = il2cpp_image_get_class(img, i);
            const char* kn = il2cpp_class_get_name(k);
            if (!kn || strcmp(kn, name) != 0) continue;
            const char* ns = il2cpp_class_get_namespace(k);
            if (!nsPrefix || !*nsPrefix) return k;
            if (ns && strncmp(ns, nsPrefix, strlen(nsPrefix)) == 0) {
                if (strcmp(ns, nsPrefix) == 0) return k;
                if (!fallback) fallback = k;
            }
        }
    }
    return fallback;
}

static std::string ParamClassName(const MethodInfo* m, uint32_t i) {
    const Il2CppType* t = il2cpp_method_get_param(m, i);
    if (!t) return "";
    Il2CppClass* k = il2cpp_class_from_type(t);
    return k ? (il2cpp_class_get_name(k) ? il2cpp_class_get_name(k) : "") : "";
}

static bool EndsWith(const char* s, const char* suffix) {
    size_t a = strlen(s), b = strlen(suffix);
    return a >= b && strcmp(s + a - b, suffix) == 0;
}

// Finds a method in the class and its base classes (most derived first,
// so that overridden virtual methods are resolved correctly).
// paramTypes: expected class names of the parameters (nullptr entry = any).
static const MethodInfo* FindMethod(Il2CppClass* k, const char* name, int argc,
                                    std::vector<const char*> paramTypes = {},
                                    bool suffixMatch = false) {
    for (Il2CppClass* c = k; c; c = il2cpp_class_get_parent(c)) {
        void* iter = nullptr;
        while (const MethodInfo* m = il2cpp_class_get_methods(c, &iter)) {
            const char* mn = il2cpp_method_get_name(m);
            if (!mn) continue;
            bool nameOk = suffixMatch ? EndsWith(mn, name) : strcmp(mn, name) == 0;
            if (!nameOk) continue;
            if (argc >= 0 && (int)il2cpp_method_get_param_count(m) != argc) continue;
            bool typesOk = true;
            for (size_t i = 0; i < paramTypes.size(); i++) {
                if (!paramTypes[i]) continue;
                if (ParamClassName(m, (uint32_t)i) != paramTypes[i]) { typesOk = false; break; }
            }
            if (typesOk) return m;
        }
    }
    return nullptr;
}

static std::string g_lastError;

// Finds a method whose leading parameters match prefixTypes. Additional (optional)
// parameters are allowed; the overload with the fewest parameters is preferred.
static const MethodInfo* FindMethodPrefix(Il2CppClass* k, const char* name, std::vector<const char*> prefixTypes) {
    const MethodInfo* best = nullptr;
    uint32_t bestCount = 0xFFFFFFFF;
    for (Il2CppClass* c = k; c; c = il2cpp_class_get_parent(c)) {
        void* iter = nullptr;
        while (const MethodInfo* m = il2cpp_class_get_methods(c, &iter)) {
            const char* mn = il2cpp_method_get_name(m);
            if (!mn || strcmp(mn, name) != 0) continue;
            uint32_t pc = il2cpp_method_get_param_count(m);
            if (pc < prefixTypes.size()) continue;
            bool ok = true;
            for (size_t i = 0; i < prefixTypes.size(); i++)
                if (ParamClassName(m, (uint32_t)i) != prefixTypes[i]) { ok = false; break; }
            if (ok && pc < bestCount) { best = m; bestCount = pc; }
        }
        if (best) return best;   // most derived class wins
    }
    return best;
}

static Il2CppObject* Call(const MethodInfo* m, void* obj, std::vector<void*> args, bool* ok);

// Calls a method found via FindMethodPrefix and fills optional parameters
// with default values (null or 0/false).
static Il2CppObject* CallPrefix(const MethodInfo* m, void* obj, std::vector<void*> args, bool* ok) {
    static uint8_t zeros[8][64];
    uint32_t pc = il2cpp_method_get_param_count(m);
    for (uint32_t i = (uint32_t)args.size(); i < pc; i++) {
        Il2CppClass* pk = il2cpp_class_from_type(il2cpp_method_get_param(m, i));
        bool vt = pk && il2cpp_class_is_valuetype(pk);
        args.push_back(vt ? (void*)zeros[i % 8] : nullptr);
    }
    return Call(m, obj, args, ok);
}

static std::string ExceptionText(Il2CppObject* exc) {
    if (!exc) return "";
    std::string s = ClassName(il2cpp_object_get_class(exc));
    const MethodInfo* gm = FindMethod(il2cpp_object_get_class(exc), "get_Message", 0);
    if (gm) {
        Il2CppObject* e2 = nullptr;
        Il2CppObject* msg = il2cpp_runtime_invoke(gm, exc, nullptr, &e2);
        if (!e2 && msg) s += ": " + Narrow(StrW((Il2CppString*)msg));
    }
    return s;
}

// Invokes a method. Errors (managed exceptions from the game) end up in g_lastError.
static Il2CppObject* Call(const MethodInfo* m, void* obj, std::vector<void*> args, bool* ok = nullptr) {
    if (ok) *ok = false;
    if (!m) { g_lastError = "method not found"; return nullptr; }
    Il2CppObject* exc = nullptr;
    Il2CppObject* r = il2cpp_runtime_invoke(m, obj, args.empty() ? nullptr : args.data(), &exc);
    if (exc) {
        g_lastError = std::string(il2cpp_method_get_name(m)) + " -> " + ExceptionText(exc);
        Log("Exception: %s", g_lastError.c_str());
        return nullptr;
    }
    if (ok) *ok = true;
    return r;
}

// Invokes an instance method by name on the object's runtime class.
static Il2CppObject* CallByName(Il2CppObject* obj, const char* name, std::vector<void*> args = {}, bool* ok = nullptr) {
    if (ok) *ok = false;
    if (!obj) { g_lastError = std::string(name) + ": object is null"; return nullptr; }
    const MethodInfo* m = FindMethod(il2cpp_object_get_class(obj), name, (int)args.size());
    if (!m) { g_lastError = std::string("missing method: ") + name + " on " + ClassName(il2cpp_object_get_class(obj)); return nullptr; }
    return Call(m, obj, args, ok);
}

static int UnboxInt(Il2CppObject* boxed, int def = 0) {
    return boxed ? *(int32_t*)il2cpp_object_unbox(boxed) : def;
}

// Reads an IReadOnlyList / List / ResizableArray / array into a vector.
static std::vector<Il2CppObject*> ListItems(Il2CppObject* list) {
    std::vector<Il2CppObject*> out;
    if (!list) return out;
    Il2CppClass* k = il2cpp_object_get_class(list);
    const char* kn = il2cpp_class_get_name(k);
    if (kn && strstr(kn, "[]")) {
        uint32_t n = il2cpp_array_length((Il2CppArray*)list);
        Il2CppObject** data = (Il2CppObject**)((uint8_t*)list + 0x20);
        for (uint32_t i = 0; i < n; i++) if (data[i]) out.push_back(data[i]);
        return out;
    }
    const MethodInfo* cnt = FindMethod(k, "get_Count", 0, {}, true);
    const MethodInfo* itm = FindMethod(k, "get_Item", 1, {}, true);
    if (!cnt || !itm) {
        // Last resort: ToArray()
        const MethodInfo* ta = FindMethod(k, "ToArray", 0);
        if (ta) return ListItems(Call(ta, list, {}));
        Log("ListItems: unknown list type %s", ClassName(k).c_str());
        return out;
    }
    int n = UnboxInt(Call(cnt, list, {}));
    for (int i = 0; i < n && i < 100000; i++) {
        int32_t idx = i;
        Il2CppObject* o = Call(itm, list, {&idx});
        if (o) out.push_back(o);
    }
    return out;
}

// ---------------------------------------------------------------- Game model
struct Api {
    bool ready = false;
    Il2CppClass* inventory = nullptr;     // Opsive ... Inventory
    Il2CppClass* itemCollection = nullptr;
    Il2CppClass* itemInfo = nullptr;      // struct
    Il2CppClass* itemAmount = nullptr;    // struct
    Il2CppClass* itemDefinition = nullptr;
    Il2CppClass* manager = nullptr;       // InventorySystemManager
    Il2CppClass* unityObject = nullptr;
    Il2CppClass* component = nullptr;
    Il2CppClass* resources = nullptr;
    Il2CppClass* gameObject = nullptr;
} A;

static const char* UIS = "Opsive.UltimateInventorySystem";

static bool InitApi(std::string& err) {
    if (A.ready) return true;
    A.inventory = FindClass("Opsive.UltimateInventorySystem.Core.InventoryCollections", "Inventory");
    if (!A.inventory) A.inventory = FindClass(UIS, "Inventory");
    A.itemCollection = FindClass(UIS, "ItemCollection");
    A.itemInfo = FindClass(UIS, "ItemInfo");
    A.itemAmount = FindClass(UIS, "ItemAmount");
    A.itemDefinition = FindClass(UIS, "ItemDefinition");
    A.manager = FindClass(UIS, "InventorySystemManager");
    A.unityObject = FindClass("UnityEngine", "Object");
    A.component = FindClass("UnityEngine", "Component");
    A.resources = FindClass("UnityEngine", "Resources");
    A.gameObject = FindClass("UnityEngine", "GameObject");
    Log("Classes: Inventory=%p ItemCollection=%p ItemInfo=%p ItemAmount=%p ItemDefinition=%p Manager=%p Object=%p",
        A.inventory, A.itemCollection, A.itemInfo, A.itemAmount, A.itemDefinition, A.manager, A.unityObject);
    if (!A.inventory || !A.itemInfo || !A.itemDefinition || !A.unityObject) {
        err = "Inventory classes not found (game update?). See the log for details.";
        return false;
    }
    A.ready = true;
    auto has = [](Il2CppClass* k, const char* n, std::vector<const char*> p) { return k && FindMethodPrefix(k, n, p) ? "yes" : "NO"; };
    Log("Methods: AddItem=%s RemoveItem=%s GetAllItemStacks=%s CreateItem=%s ItemInfo(Item,Int32)=%s ItemInfo(Int32,Item)=%s FindObjectsByType=%s",
        has(A.itemCollection, "AddItem", {"ItemInfo"}), has(A.itemCollection, "RemoveItem", {"ItemInfo"}),
        has(A.itemCollection, "GetAllItemStacks", {}), has(A.manager, "CreateItem", {"ItemDefinition"}),
        has(A.itemInfo, ".ctor", {"Item", "Int32"}), has(A.itemInfo, ".ctor", {"Int32", "Item"}),
        has(A.unityObject, "FindObjectsByType", {"Type", "FindObjectsSortMode"}));
    return true;
}

static Il2CppObject* TypeObject(Il2CppClass* k) {
    return il2cpp_type_get_object(il2cpp_class_get_type(k));
}

static std::wstring UnityName(Il2CppObject* obj) {
    if (!obj) return L"";
    const MethodInfo* m = FindMethod(A.unityObject, "get_name", 0);
    Il2CppObject* s = Call(m, obj, {});
    return StrW((Il2CppString*)s);
}

// All active objects of a type in the scene.
static std::vector<Il2CppObject*> FindSceneObjects(Il2CppClass* k) {
    Il2CppObject* t = TypeObject(k);
    // Unity 6: FindObjectsByType(Type, FindObjectsSortMode)
    if (const MethodInfo* m = FindMethod(A.unityObject, "FindObjectsByType", 2, {"Type", "FindObjectsSortMode"})) {
        int32_t none = 0;
        bool ok; Il2CppObject* r = Call(m, nullptr, {t, &none}, &ok);
        if (ok) return ListItems(r);
    }
    if (const MethodInfo* m = FindMethod(A.unityObject, "FindObjectsOfType", 1, {"Type"})) {
        bool ok; Il2CppObject* r = Call(m, nullptr, {t}, &ok);
        if (ok) return ListItems(r);
    }
    if (const MethodInfo* m = FindMethod(A.unityObject, "FindObjectsOfType", 2, {"Type", "Boolean"})) {
        bool inc = false;
        bool ok; Il2CppObject* r = Call(m, nullptr, {t, &inc}, &ok);
        if (ok) return ListItems(r);
    }
    // Fallback: all loaded objects, keeping only those active in the scene.
    std::vector<Il2CppObject*> out;
    if (A.resources) {
        if (const MethodInfo* m = FindMethod(A.resources, "FindObjectsOfTypeAll", 1, {"Type"})) {
            for (Il2CppObject* o : ListItems(Call(m, nullptr, {t}))) {
                Il2CppObject* go = CallByName(o, "get_gameObject");
                bool ok; Il2CppObject* act = go ? CallByName(go, "get_activeInHierarchy", {}, &ok) : nullptr;
                if (act && *(bool*)il2cpp_object_unbox(act)) out.push_back(o);
            }
        }
    }
    return out;
}

// All loaded item definitions (ScriptableObjects).
static std::vector<Il2CppObject*> FindAllDefinitions() {
    Il2CppObject* t = TypeObject(A.itemDefinition);
    if (A.resources) {
        if (const MethodInfo* m = FindMethod(A.resources, "FindObjectsOfTypeAll", 1, {"Type"})) {
            bool ok; Il2CppObject* r = Call(m, nullptr, {t}, &ok);
            if (ok) return ListItems(r);
        }
    }
    return FindSceneObjects(A.itemDefinition);
}

// Builds an ItemInfo(item, amount) in the buffer buf.
static bool MakeItemInfo(Il2CppObject* item, int amount, std::vector<uint8_t>& buf) {
    uint32_t align = 0;
    int32_t size = il2cpp_class_value_size(A.itemInfo, &align);
    if (size <= 0 || size > 4096) { g_lastError = "unknown ItemInfo size"; return false; }
    buf.assign((size_t)size, 0);
    int32_t amt = amount;
    if (const MethodInfo* c = FindMethodPrefix(A.itemInfo, ".ctor", {"Item", "Int32"})) {
        bool ok; CallPrefix(c, buf.data(), {item, &amt}, &ok); return ok;
    }
    if (const MethodInfo* c = FindMethodPrefix(A.itemInfo, ".ctor", {"Int32", "Item"})) {
        bool ok; CallPrefix(c, buf.data(), {&amt, item}, &ok); return ok;
    }
    if (A.itemAmount) {
        int32_t asz = il2cpp_class_value_size(A.itemAmount, &align);
        std::vector<uint8_t> ia((size_t)std::max(asz, 16), 0);
        const MethodInfo* ac = FindMethodPrefix(A.itemAmount, ".ctor", {"Item", "Int32"});
        bool ok = false;
        if (ac) CallPrefix(ac, ia.data(), {item, &amt}, &ok);
        else if ((ac = FindMethodPrefix(A.itemAmount, ".ctor", {"Int32", "Item"}))) CallPrefix(ac, ia.data(), {&amt, item}, &ok);
        if (ok) {
            if (const MethodInfo* c = FindMethodPrefix(A.itemInfo, ".ctor", {"ItemAmount"})) {
                CallPrefix(c, buf.data(), {ia.data()}, &ok); return ok;
            }
        }
    }
    g_lastError = "no matching ItemInfo constructor found";
    return false;
}

static int ItemInfoAmount(Il2CppObject* boxedInfo) {
    if (!boxedInfo) return 0;
    void* data = il2cpp_object_unbox(boxedInfo);
    const MethodInfo* m = FindMethod(A.itemInfo, "get_Amount", 0);
    return m ? UnboxInt(Call(m, data, {})) : 0;
}

static int StackAmount(Il2CppObject* stack) { return UnboxInt(CallByName(stack, "get_Amount")); }

static std::vector<Il2CppObject*> CollectionStacks(Il2CppObject* coll) {
    return ListItems(CallByName(coll, "GetAllItemStacks"));
}

// 
// ---------------------------------------------------------------- Data for the UI
struct CollEntry { Il2CppObject* coll; std::wstring label; };
struct StackEntry { Il2CppObject* stack; std::wstring name; std::wstring id; int amount; float dur = -1, maxDur = 0; };
struct DefEntry { Il2CppObject* def; std::wstring name; std::wstring id; };

static std::vector<CollEntry> g_colls;
static std::vector<StackEntry> g_stacks;
static std::vector<DefEntry> g_defs;

static std::wstring W(const std::string& s) {
    if (s.empty()) return L"";
    int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), nullptr, 0);
    std::wstring w(n, 0);
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), &w[0], n);
    return w;
}

static bool StillInGame(Il2CppObject* coll) {
    // Checks that the collection still belongs to an active inventory (guards against stale pointers).
    for (Il2CppObject* inv : FindSceneObjects(A.inventory))
        for (Il2CppObject* c : ListItems(CallByName(inv, "get_ItemCollectionsReadOnly")))
            if (c == coll) return true;
    return false;
}

static bool StackInColl(Il2CppObject* coll, Il2CppObject* stack) {
    for (Il2CppObject* s : CollectionStacks(coll)) if (s == stack) return true;
    return false;
}

// ---------------------------------------------------------------- Networked inventory functions
// Survival Machine synchronizes inventories via Photon Fusion. The standard functions
// (AddItem/RemoveItem) were replaced by the game with "...Networked" variants that
// distribute the change to all players. Those are used for shared/remote inventories.

static int CollAmountOfDef(Il2CppObject* coll, Il2CppObject* def) {
    const MethodInfo* m = FindMethodPrefix(il2cpp_object_get_class(coll), "GetItemAmount", {"ItemDefinition", "Boolean", "Boolean"});
    if (!m) return -1;
    bool f1 = false, f2 = false;
    bool ok; Il2CppObject* r = Call(m, coll, {def, &f1, &f2}, &ok);
    return ok ? UnboxInt(r) : -1;
}

static bool IsUniqueDef(Il2CppObject* def) {
    bool ok; Il2CppObject* r = CallByName(def, "get_IsUnique", {}, &ok);
    return ok && r && *(bool*)il2cpp_object_unbox(r);
}

// Inventories owned by the local player (own inventory, own chest). For these
// the local functions are used: otherwise the networked variants also send the change
// to other players, whose game applies it to their own inventory.
#include <unordered_set>
static std::unordered_set<Il2CppObject*> g_localInvs;
static bool IsLocalColl(Il2CppObject* coll) {
    Il2CppObject* inv = CallByName(coll, "get_Inventory");
    return inv && g_localInvs.count(inv);
}

static Il2CppObject* CreateItemFor(Il2CppObject* def) {
    const MethodInfo* m = A.manager ? FindMethodPrefix(A.manager, "CreateItem", {"ItemDefinition"}) : nullptr;
    if (!m) { g_lastError = "CreateItem not found"; return nullptr; }
    bool ok; return CallPrefix(m, nullptr, {def}, &ok);
}

static bool LocalAdd(Il2CppObject* coll, Il2CppObject* item, int amount) {
    const MethodInfo* m = FindMethodPrefix(il2cpp_object_get_class(coll), "AddItemLocally", {"Item", "Int32"});
    if (!m) { g_lastError = "AddItemLocally(Item, Int32) not found"; return false; }
    int32_t a = amount; bool ok;
    Call(m, coll, {item, &a}, &ok);
    return ok;
}

// Increases the amount of an existing item. Returns the amount actually added.
static int NetAddItem(Il2CppObject* coll, Il2CppObject* item, int amount) {
    Il2CppObject* def = CallByName(item, "get_ItemDefinition");
    int before = def ? CollAmountOfDef(coll, def) : -1;
    Il2CppClass* k = il2cpp_object_get_class(coll);
    bool ok = false;
    if (IsLocalColl(coll)) ok = LocalAdd(coll, item, amount);
    else if (const MethodInfo* m = FindMethodPrefix(k, "AddItemNetworked", {"Item", "Int32"})) {
        int32_t a = amount;
        Call(m, coll, {item, &a}, &ok);
    } else { g_lastError = "AddItemNetworked(Item, Int32) not found"; return 0; }
    if (!ok) return 0;
    int after = def ? CollAmountOfDef(coll, def) : -1;
    return (before >= 0 && after >= 0) ? after - before : amount;
}

static int NetRemoveItem(Il2CppObject* coll, Il2CppObject* item, int amount) {
    Il2CppClass* k = il2cpp_object_get_class(coll);
    const char* fn = IsLocalColl(coll) ? "RemoveItemLocally" : "RemoveItemNetworked";
    const MethodInfo* m = FindMethodPrefix(k, fn, {"Item", "Int32"});
    if (!m) { g_lastError = std::string(fn) + "(Item, Int32) not found"; return 0; }
    int32_t a = amount;
    bool ok; Il2CppObject* r = Call(m, coll, {item, &a}, &ok);
    return ok ? ItemInfoAmount(r) : 0;
}

static float DefaultDurability(Il2CppObject* def) {
    Il2CppObject* defItem = CallByName(def, "get_DefaultItem");
    const MethodInfo* gd = defItem ? FindMethodPrefix(A.inventory, "GetDurability", {"Item"}) : nullptr;
    if (gd) {
        bool ok; Il2CppObject* r = Call(gd, nullptr, {defItem}, &ok);
        if (ok && r) { float f = *(float*)il2cpp_object_unbox(r); if (f > 0) return f; }
    }
    return 100.0f;
}

// Adds new items of a definition (stackable or unique).
static int NetAddNew(Il2CppObject* coll, Il2CppObject* def, int amount) {
    Il2CppClass* k = il2cpp_object_get_class(coll);
    int before = CollAmountOfDef(coll, def);
    if (IsLocalColl(coll)) {
        bool unique = IsUniqueDef(def);
        int loops = unique ? std::min(amount, 200) : 1;
        for (int i = 0; i < loops; i++) {
            Il2CppObject* item = CreateItemFor(def);
            if (!item || !LocalAdd(coll, item, unique ? 1 : amount)) break;
        }
        int after = CollAmountOfDef(coll, def);
        return (before >= 0 && after >= 0) ? std::max(0, after - before) : 0;
    }
    if (!IsUniqueDef(def)) {
        if (const MethodInfo* m = FindMethodPrefix(k, "AddItemNetworked", {"ItemDefinition", "Int32"})) {
            int32_t a = amount; bool ok;
            Call(m, coll, {def, &a}, &ok);
            int after = CollAmountOfDef(coll, def);
            if (ok && before >= 0 && after > before) return after - before;
        }
        if (const MethodInfo* m = FindMethodPrefix(k, "CreateNewStackItemNetworked", {"ItemDefinition", "Int32", "Boolean"})) {
            int32_t a = amount; bool notify = true, ok;
            Call(m, coll, {def, &a, &notify}, &ok);
            int after = CollAmountOfDef(coll, def);
            if (ok && before >= 0) return std::max(0, after - before);
        }
        if (g_lastError.empty()) g_lastError = "rejected by the game (storage full?)";
        return 0;
    }
    // Create unique items (tools, weapons ...) one by one.
    const MethodInfo* m = FindMethodPrefix(k, "CreateNewUniqueItemNetworked", {"ItemDefinition", "Single", "Boolean"});
    if (!m) { g_lastError = "CreateNewUniqueItemNetworked not found"; return 0; }
    float dur = DefaultDurability(def);
    int n = std::min(amount, 200);
    for (int i = 0; i < n; i++) {
        bool notify = (i == n - 1), ok;
        Call(m, coll, {def, &dur, &notify}, &ok);
        if (!ok) break;
    }
    int after = CollAmountOfDef(coll, def);
    return (before >= 0 && after >= 0) ? after - before : n;
}

static bool BoolCall(Il2CppObject* obj, const char* m);
static std::string Lower8(std::string s) { for (auto& c : s) c = (char)tolower((unsigned char)c); return s; }
static float GetDur(Il2CppObject* item);
static float MaxDurFor(Il2CppObject* item, Il2CppObject* def);

// ---------------------------------------------------------------- Display names
// The game translates item names via Unity Localization (LocalizeItemView). We read
// the same settings (attribute name, key format, table) from one of the game's item views
// and query the translation the same way. If that fails, the ID is made readable instead.
struct LocInfo {
    bool tried = false, ok = false;
    std::vector<uint8_t> tableRef;       // TableReference (struct)
    std::wstring attrName, keyFormat;
    bool underscores = false;
    Il2CppClass* entryRefClass = nullptr;
    Il2CppClass* locStringClass = nullptr;
    const MethodInfo* entryFromString = nullptr;
    const MethodInfo* lsCtor = nullptr;
    const MethodInfo* lsGet = nullptr;
    int logged = 0, fails = 0, hits = 0;
} L;

static void InitLocalization() {
    if (L.tried) return;
    L.tried = true;
    Il2CppClass* liv = FindClass("Opsive.UltimateInventorySystem.Integrations.UnityLocalization", "LocalizeItemView");
    L.entryRefClass = FindClass("UnityEngine.Localization.Tables", "TableEntryReference");
    L.locStringClass = FindClass("UnityEngine.Localization", "LocalizedString");
    if (!liv || !L.entryRefClass || !L.locStringClass || !A.resources) { Log("Localization: classes missing"); return; }
    L.entryFromString = FindMethodPrefix(L.entryRefClass, "op_Implicit", {"String"});
    L.lsCtor = FindMethodPrefix(L.locStringClass, ".ctor", {"TableReference", "TableEntryReference"});
    L.lsGet = FindMethod(L.locStringClass, "GetLocalizedString", 0);
    if (!L.entryFromString || !L.lsCtor || !L.lsGet) { Log("Localization: methods missing"); return; }
    const MethodInfo* fa = FindMethod(A.resources, "FindObjectsOfTypeAll", 1, {"Type"});
    for (Il2CppObject* o : ListItems(fa ? Call(fa, nullptr, {TypeObject(liv)}) : nullptr)) {
        Il2CppObject* lse = CallByName(o, "get_LocalizeStringEvent");
        Il2CppObject* ls = lse ? CallByName(lse, "get_StringReference") : nullptr;
        bool ok; Il2CppObject* tr = ls ? CallByName(ls, "get_TableReference", {}, &ok) : nullptr;
        if (!tr) continue;
        uint32_t al; int32_t sz = il2cpp_class_value_size(il2cpp_object_get_class(tr), &al);
        if (sz <= 0 || sz > 256) continue;
        L.tableRef.assign((uint8_t*)il2cpp_object_unbox(tr), (uint8_t*)il2cpp_object_unbox(tr) + sz);
        L.attrName = StrW((Il2CppString*)CallByName(o, "get_AttributeName"));
        L.keyFormat = StrW((Il2CppString*)CallByName(o, "get_KeyFormat"));
        L.underscores = BoolCall(o, "get_ReplaceWhiteSpaceWithUnderscores");
        const MethodInfo* gtn = FindMethod(il2cpp_object_get_class(tr), "get_TableCollectionName", 0);
        Il2CppObject* tname = gtn ? Call(gtn, il2cpp_object_unbox(tr), {}) : nullptr;   // struct: call with the unboxed pointer
        Log("Localization: table=\"%s\" attribute=\"%s\" format=\"%s\" underscores=%d",
            Narrow(StrW((Il2CppString*)tname)).c_str(), Narrow(L.attrName).c_str(), Narrow(L.keyFormat).c_str(), (int)L.underscores);
        L.ok = true;
        break;
    }
    if (!L.ok) Log("Localization: no item view with a string table found");
}

static std::wstring AttributeValue(Il2CppObject* def, const std::wstring& attr) {
    const MethodInfo* tg = FindMethodPrefix(il2cpp_object_get_class(def), "TryGetAttribute", {"String"});
    if (!tg) return L"";
    Il2CppObject* attribute = nullptr;
    bool inc = true, ok;
    Il2CppString* an = il2cpp_string_new(Narrow(attr).c_str());
    Il2CppObject* r = CallPrefix(tg, def, {an, &attribute, &inc}, &ok);
    if (!ok || !r || !*(bool*)il2cpp_object_unbox(r) || !attribute) return L"";
    for (const char* mn : {"GetValueAsObject", "get_ValueAsObject", "GetValue", "get_Value"}) {
        const MethodInfo* m = FindMethod(il2cpp_object_get_class(attribute), mn, 0);
        if (!m) continue;
        Il2CppObject* v = Call(m, attribute, {}, &ok);
        if (!ok || !v) continue;
        if (!strcmp(il2cpp_class_get_name(il2cpp_object_get_class(v)), "String")) return StrW((Il2CppString*)v);
        return StrW((Il2CppString*)CallByName(v, "ToString"));
    }
    if (L.logged++ < 1) {
        std::string ms; void* it = nullptr;
        for (Il2CppClass* c = il2cpp_object_get_class(attribute); c; c = il2cpp_class_get_parent(c)) {
            it = nullptr;
            while (const MethodInfo* m = il2cpp_class_get_methods(c, &it))
                if (il2cpp_method_get_param_count(m) == 0) { ms += il2cpp_method_get_name(m); ms += " "; }
        }
        Log("Localization: attribute value not readable (%s). Methods: %s", ClassName(il2cpp_object_get_class(attribute)).c_str(), ms.c_str());
    }
    return L"";
}

// Language of the names: 0 = as in game, 1 = German, 2 = English
static int g_lang = 0;
static Il2CppObject* g_localeOverride = nullptr;
static bool g_localeLogged = false;

static Il2CppObject* FindLocale(const char* prefix) {
    Il2CppClass* lsc = FindClass("UnityEngine.Localization.Settings", "LocalizationSettings");
    const MethodInfo* gal = lsc ? FindMethod(lsc, "get_AvailableLocales", 0) : nullptr;
    bool ok; Il2CppObject* prov = gal ? Call(gal, nullptr, {}, &ok) : nullptr;
    if (!prov) { Log("Languages: AvailableLocales not found"); return nullptr; }
    std::string all;
    Il2CppObject* hit = nullptr;
    for (Il2CppObject* loc : ListItems(CallByName(prov, "get_Locales"))) {
        Il2CppObject* idb = CallByName(loc, "get_Identifier", {}, &ok);
        const MethodInfo* gc = idb ? FindMethod(il2cpp_object_get_class(idb), "get_Code", 0) : nullptr;
        std::string code = gc ? Narrow(StrW((Il2CppString*)Call(gc, il2cpp_object_unbox(idb), {}))) : "";
        all += code + " ";
        if (!hit && Lower8(code).rfind(prefix, 0) == 0) hit = loc;
    }
    if (!g_localeLogged) { g_localeLogged = true; Log("Languages in game: %s", all.c_str()); }
    return hit;
}

static std::wstring Translate(Il2CppObject* def, const std::wstring& id) {
    InitLocalization();
    if (!L.ok) return L"";
    std::wstring value = L.attrName.empty() ? id : AttributeValue(def, L.attrName);
    if (value.empty()) value = id;
    std::wstring key = L.keyFormat;
    size_t p = key.find(L"{0}");
    if (key.empty()) key = value; else if (p != std::wstring::npos) key.replace(p, 3, value);
    if (L.underscores) for (auto& ch : key) if (ch == L' ') ch = L'_';
    bool ok;
    Il2CppObject* entry = Call(L.entryFromString, nullptr, {il2cpp_string_new(Narrow(key).c_str())}, &ok);
    if (!ok || !entry) { if (++L.fails > 15 && L.hits == 0) L.ok = false; return L""; }
    Il2CppObject* ls = il2cpp_object_new(L.locStringClass);
    std::vector<uint8_t> tr = L.tableRef;
    Call(L.lsCtor, ls, {tr.data(), il2cpp_object_unbox(entry)}, &ok);
    if (!ok) { if (++L.fails > 15 && L.hits == 0) L.ok = false; return L""; }
    if (g_lang != 0 && g_localeOverride)
        if (const MethodInfo* so = FindMethodPrefix(L.locStringClass, "set_LocaleOverride", {"Locale"}))
            Call(so, ls, {g_localeOverride});
    Il2CppObject* s = Call(L.lsGet, ls, {}, &ok);
    std::wstring res = ok ? StrW((Il2CppString*)s) : L"";
    if (!ok && ++L.fails > 15 && L.hits == 0) { L.ok = false; Log("Localization disabled (only errors)"); }
    if (res.rfind(L"No translation found", 0) == 0 || res == key) res.clear();
    if (!res.empty()) L.hits++;
    if (L.logged < 4 && !res.empty()) { L.logged++; Log("Localization: %s -> %s", Narrow(key).c_str(), Narrow(res).c_str()); }
    return res;
}

static std::wstring Prettify(const std::wstring& id) {
    std::wstring out;
    for (wchar_t ch : id) {
        wchar_t c = (ch == L'_') ? L' ' : ch;
        if (c == L' ' && (out.empty() || out.back() == L' ')) continue;
        out += c;
    }
    while (!out.empty() && out.back() == L' ') out.pop_back();
    return out;
}

// ---------------------------------------------------------------- Translation via string tables
// No item view with a localization setup exists while playing, so we read Unity Localization's
// loaded StringTables directly: for the wanted language, every entry is indexed by a normalized
// key (lowercase letters and digits only) and item IDs are looked up with the same normalization.
static std::unordered_map<std::wstring, std::wstring> g_tableNames;   // normalized key -> text (all tables)
static std::unordered_map<std::wstring, std::wstring> g_itemNames;    // same, item definition tables only
static std::string g_tableLocale;                                      // locale the map was built for
static bool g_tablesTried = false;

static std::wstring NormKey(const std::wstring& s) {
    std::wstring o;
    for (wchar_t c : s) if (iswalnum(c)) o += (wchar_t)towlower(c);
    return o;
}

static std::string LocaleCode(Il2CppObject* identBoxed) {
    if (!identBoxed) return "";
    const MethodInfo* gc = FindMethod(il2cpp_object_get_class(identBoxed), "get_Code", 0);
    return gc ? Narrow(StrW((Il2CppString*)Call(gc, il2cpp_object_unbox(identBoxed), {}))) : "";
}

// Locale code the game currently uses (e.g. "de" or "en").
static std::string GameLocaleCode() {
    Il2CppClass* lsc = FindClass("UnityEngine.Localization.Settings", "LocalizationSettings");
    const MethodInfo* gs = lsc ? FindMethod(lsc, "get_SelectedLocale", 0) : nullptr;
    bool ok; Il2CppObject* loc = gs ? Call(gs, nullptr, {}, &ok) : nullptr;
    return loc ? Lower8(LocaleCode(CallByName(loc, "get_Identifier", {}, &ok))) : "";
}

static void BuildTableNames(const std::string& wanted) {
    g_tableNames.clear();
    g_itemNames.clear();
    g_tableLocale = wanted;
    Il2CppClass* st = FindClass("UnityEngine.Localization.Tables", "StringTable");
    const MethodInfo* fa = A.resources ? FindMethod(A.resources, "FindObjectsOfTypeAll", 1, {"Type"}) : nullptr;
    if (!st || !fa) { Log("Tables: StringTable class or FindObjectsOfTypeAll missing"); return; }
    bool ok;
    auto tables = ListItems(Call(fa, nullptr, {TypeObject(st)}, &ok));
    bool logTables = !g_tablesTried;
    g_tablesTried = true;
    if (logTables) Log("Tables: %zu string tables loaded, wanted locale \"%s\"", tables.size(), wanted.c_str());
    for (Il2CppObject* t : tables) {
        std::string code = Lower8(LocaleCode(CallByName(t, "get_LocaleIdentifier", {}, &ok)));
        Il2CppObject* shared = CallByName(t, "get_SharedData", {}, &ok);
        std::string tname = shared ? Narrow(StrW((Il2CppString*)CallByName(shared, "get_TableCollectionName", {}, &ok))) : "?";
        auto entries = shared ? ListItems(CallByName(shared, "get_Entries", {}, &ok)) : std::vector<Il2CppObject*>{};
        if (logTables) {
            std::string sample;
            for (size_t i = 0; i < entries.size() && i < 4; i++)
                sample += Narrow(StrW((Il2CppString*)CallByName(entries[i], "get_Key", {}, &ok))) + " | ";
            Log("  table \"%s\" [%s] %zu entries, e.g. %s", tname.c_str(), code.c_str(), entries.size(), sample.c_str());
        }
        if (wanted.empty() || code.rfind(wanted, 0) != 0) continue;
        const MethodInfo* ge = FindMethodPrefix(il2cpp_object_get_class(t), "GetEntry", {"String"});
        if (!ge) continue;
        for (Il2CppObject* e : entries) {
            Il2CppString* key = (Il2CppString*)CallByName(e, "get_Key", {}, &ok);
            if (!key) continue;
            Il2CppObject* te = CallPrefix(ge, t, {key}, &ok);
            if (!te) continue;
            Il2CppObject* v = CallByName(te, "get_Value", {}, &ok);
            if (!v) v = CallByName(te, "get_LocalizedValue", {}, &ok);
            std::wstring text = StrW((Il2CppString*)v);
            if (text.empty()) continue;
            std::wstring nk = NormKey(StrW(key));
            g_tableNames.emplace(nk, text);
            if (tname.find("ItemDefinition") != std::string::npos) g_itemNames.emplace(nk, text);
        }
    }
    Log("Tables: %zu texts indexed for locale \"%s\"", g_tableNames.size(), wanted.c_str());
}

static int g_tableHitsLogged = 0;
static std::wstring TableName(const std::wstring& id) {
    std::string wanted = g_lang == 1 ? "de" : g_lang == 2 ? "en" : GameLocaleCode();
    if (!g_tablesTried || wanted != g_tableLocale) BuildTableNames(wanted);
    if (g_tableNames.empty()) return L"";
    std::wstring n = NormKey(id);
    const std::wstring cands[] = {n, n + L"name", n + L"title", L"item" + n, L"itemname" + n, n + L"itemname"};
    // 1) exact key in the item definition table
    for (const std::wstring& k : cands) {
        auto it = g_itemNames.find(k);
        if (it != g_itemNames.end()) return it->second;
    }
    // 2) fuzzy: an item table key that starts or ends with the ID (shortest wins, no descriptions)
    const std::wstring* best = nullptr; size_t bestLen = (size_t)-1;
    if (n.size() >= 4)
        for (auto& kv : g_itemNames) {
            const std::wstring& k = kv.first;
            if (k.size() <= n.size() || k.find(L"description") != std::wstring::npos || k.find(L"desc") == k.size() - 4) continue;
            bool starts = k.compare(0, n.size(), n) == 0;
            bool ends = k.compare(k.size() - n.size(), n.size(), n) == 0;
            if ((starts || ends) && k.size() < bestLen) { best = &kv.second; bestLen = k.size(); }
        }
    if (best) {
        if (g_tableHitsLogged++ < 5) Log("Tables (fuzzy): %s -> %s", Narrow(id).c_str(), Narrow(*best).c_str());
        return *best;
    }
    // 3) exact key in any other table
    for (const std::wstring& k : cands) {
        auto it = g_tableNames.find(k);
        if (it != g_tableNames.end()) return it->second;
    }
    return L"";
}

static std::unordered_map<Il2CppObject*, std::wstring> g_nameCache;
static std::wstring DisplayName(Il2CppObject* def) {
    if (!def) return L"";
    auto it = g_nameCache.find(def);
    if (it != g_nameCache.end()) return it->second;
    std::wstring id = UnityName(def);
    std::wstring res = TableName(id);
    if (res.empty()) res = Translate(def, id);
    if (res.empty()) res = Prettify(id);
    g_nameCache[def] = res;
    return res;
}

static void ItemNames(Il2CppObject* item, std::wstring& name, std::wstring& id) {
    Il2CppObject* def = CallByName(item, "get_ItemDefinition");
    id = UnityName(def);
    name = DisplayName(def);
    if (id.empty()) id = T(L"(unknown)");
}

// Reads a reference field of an object by name.
static Il2CppObject* FieldObj(Il2CppObject* obj, const char* name) {
    if (!obj) return nullptr;
    for (Il2CppClass* k = il2cpp_object_get_class(obj); k; k = il2cpp_class_get_parent(k)) {
        void* f = il2cpp_class_get_field_from_name(k, name);
        if (f) return *(Il2CppObject**)((uint8_t*)obj + il2cpp_field_get_offset(f));
    }
    return nullptr;
}

static bool BoolCall(Il2CppObject* obj, const char* m) {
    bool ok; Il2CppObject* r = CallByName(obj, m, {}, &ok);
    return ok && r && *(bool*)il2cpp_object_unbox(r);
}

// Assigns a readable role to inventories (own inventory, other player, storage ...).
static std::unordered_map<Il2CppObject*, std::pair<int, std::wstring>> CollectRoles() {
    std::unordered_map<Il2CppObject*, std::pair<int, std::wstring>> roles;
    if (Il2CppClass* spd = FindClass("", "SavePlayerData")) {
        for (Il2CppObject* p : FindSceneObjects(spd)) {
            bool me = BoolCall(p, "get_HasInputAuthority");
            if (Il2CppObject* inv = FieldObj(p, "playerInventory"))
                roles[inv] = {me ? 0 : 2, me ? T(L"Your inventory") : T(L"Other player's inventory")};
            if (Il2CppObject* ch = FieldObj(p, "personalChest"))
                roles[ch] = {me ? 1 : 3, me ? T(L"Your personal chest") : T(L"Other player's personal chest")};
        }
    }
    if (Il2CppClass* ss = FindClass("", "StorageSystem")) {
        for (Il2CppObject* s : FindSceneObjects(ss))
            if (Il2CppObject* inv = CallByName(s, "get_Inventory"))
                if (!roles.count(inv)) roles[inv] = {4, T(L"Storage")};
    }
    return roles;
}

// The MT_* functions below run on the game's main thread.
static std::wstring MT_LoadInventories(bool quiet = false) {
    std::string err;
    if (!InitApi(err)) return W(err);
    g_colls.clear();
    {
        std::string code = g_lang == 1 ? "de" : g_lang == 2 ? "en" : GameLocaleCode();
        g_uiDe = code.rfind("de", 0) == 0;
    }
    auto roles = CollectRoles();
    g_localInvs.clear();
    for (auto& r : roles) if (r.second.first <= 1) g_localInvs.insert(r.first);
    struct Tmp { int prio; CollEntry e; };
    std::vector<Tmp> tmp;
    for (Il2CppObject* inv : FindSceneObjects(A.inventory)) {
        Il2CppObject* go = CallByName(inv, "get_gameObject");
        std::wstring owner = UnityName(go);
        auto it = roles.find(inv);
        int prio = it != roles.end() ? it->second.first : 9;
        std::wstring prefix = it != roles.end() ? L"\u2605 " + it->second.second + L":  " : L"";
        for (Il2CppObject* c : ListItems(CallByName(inv, "get_ItemCollectionsReadOnly"))) {
            std::wstring cname = StrW((Il2CppString*)CallByName(c, "get_Name"));
            size_t n = CollectionStacks(c).size();
            std::wstring label = prefix + owner + L"  \u203A  " + (cname.empty() ? T(L"(no name)") : cname) +
                                 L"  (" + std::to_wstring(n) + L")";
            tmp.push_back({prio, {c, label}});
        }
    }
    std::sort(tmp.begin(), tmp.end(), [](const Tmp& a, const Tmp& b) {
        return a.prio != b.prio ? a.prio < b.prio : a.e.label < b.e.label; });
    for (auto& t : tmp) g_colls.push_back(t.e);
    if (g_defs.empty()) {
        // Every definition exists twice (registered + uninitialized copy).
        // We use the version registered with the InventorySystemManager.
        const MethodInfo* byId = A.manager ? FindMethodPrefix(A.manager, "GetItemDefinition", {"UInt32"}) : nullptr;
        std::unordered_map<uint32_t, Il2CppObject*> seen;
        for (Il2CppObject* d : FindAllDefinitions()) {
            bool ok; Il2CppObject* idb = CallByName(d, "get_ID", {}, &ok);
            if (!ok || !idb) continue;
            uint32_t idv = *(uint32_t*)il2cpp_object_unbox(idb);
            if (seen.count(idv)) continue;
            Il2CppObject* reg = nullptr;
            if (byId) { uint32_t v = idv; reg = Call(byId, nullptr, {&v}, &ok); if (!ok) reg = nullptr; }
            if (!reg) { if (!BoolCall(d, "get_IsInitialized")) continue; reg = d; }
            seen[idv] = reg;
        }
        for (auto& kv : seen) {
            std::wstring id = UnityName(kv.second);
            if (!id.empty()) g_defs.push_back({kv.second, DisplayName(kv.second), id});
        }
        std::sort(g_defs.begin(), g_defs.end(), [](const DefEntry& a, const DefEntry& b) {
            const std::wstring& x = a.name.empty() ? a.id : a.name;
            const std::wstring& y = b.name.empty() ? b.id : b.name;
            return _wcsicmp(x.c_str(), y.c_str()) < 0; });
    }
    if (!quiet) Log("%zu collections (%zu with role), %zu item definitions", g_colls.size(), roles.size(), g_defs.size());
    if (g_colls.empty())
        return T(L"No inventories found. Load a save first, then click \u201CRefresh\u201D.");
    return std::to_wstring(g_colls.size()) + T(L" inventories/storages and ") + std::to_wstring(g_defs.size()) + T(L" item types found. \u2605 = players and storage.");
}

static std::wstring MT_SetLanguage(int lang) {
    g_lang = lang;
    g_localeOverride = lang == 1 ? FindLocale("de") : lang == 2 ? FindLocale("en") : nullptr;
    g_nameCache.clear();
    g_defs.clear();
    g_tableLocale = "\x01";   // force rebuilding the name table
    std::wstring r = MT_LoadInventories();
    if (g_tableNames.empty() && !L.ok)
        return T(L"No texts found for this language (it may not be loaded in the game). Names are derived from the ID.");
    return r;
}

static std::wstring MT_LoadStacks(Il2CppObject* coll) {
    g_stacks.clear();
    if (!StillInGame(coll)) return T(L"This inventory no longer exists. Please click \u201CRefresh\u201D.");
    for (Il2CppObject* s : CollectionStacks(coll)) {
        Il2CppObject* item = CallByName(s, "get_Item");
        if (!item) continue;
        StackEntry e{s, L"", L"", StackAmount(s)};
        ItemNames(item, e.name, e.id);
        Il2CppObject* def = CallByName(item, "get_ItemDefinition");
        if (def && IsUniqueDef(def)) { e.dur = GetDur(item); e.maxDur = MaxDurFor(item, def); }
        g_stacks.push_back(e);
    }
    std::sort(g_stacks.begin(), g_stacks.end(), [](const StackEntry& a, const StackEntry& b) {
        const std::wstring& x = a.name.empty() ? a.id : a.name;
        const std::wstring& y = b.name.empty() ? b.id : b.name;
        return _wcsicmp(x.c_str(), y.c_str()) < 0; });
    return std::to_wstring(g_stacks.size()) + T(L" entries.");
}

static std::wstring MT_SetAmount(Il2CppObject* coll, Il2CppObject* stack, int target) {
    g_lastError.clear();
    if (!StillInGame(coll) || !StackInColl(coll, stack)) return T(L"Entry no longer exists. The list was reloaded.");
    Il2CppObject* item = CallByName(stack, "get_Item");
    int cur = StackAmount(stack);
    if (target == cur) return T(L"Amount unchanged.");
    if (target > cur) {
        int want = target - cur;
        Il2CppObject* def = CallByName(item, "get_ItemDefinition");
        int added = (def && IsUniqueDef(def)) ? NetAddNew(coll, def, want) : NetAddItem(coll, item, want);
        if (added <= 0) return T(L"Adding failed: ") + W(g_lastError.empty() ? "rejected by the game (storage full or stack limit?)" : g_lastError);
        return std::to_wstring(added) + T(L" added") + (added < want ? T(L" (limit reached).") : L".");
    }
    int removed = NetRemoveItem(coll, item, cur - target);
    if (removed <= 0) return T(L"Removing failed: ") + W(g_lastError.empty() ? "rejected by the game" : g_lastError);
    return std::to_wstring(removed) + T(L" removed.");
}

static std::wstring MT_Delete(Il2CppObject* coll, Il2CppObject* stack) {
    g_lastError.clear();
    if (!StillInGame(coll) || !StackInColl(coll, stack)) return T(L"Entry no longer exists. The list was reloaded.");
    Il2CppObject* item = CallByName(stack, "get_Item");
    int removed = NetRemoveItem(coll, item, StackAmount(stack));
    if (removed <= 0) return T(L"Deleting failed: ") + W(g_lastError.empty() ? "rejected by the game" : g_lastError);
    return T(L"Deleted (") + std::to_wstring(removed) + L").";
}

// ---------------------------------------------------------------- Durability / repair
// The game stores the condition of unique items as "Durability" (Inventory.Get/SetDurability).
static float GetDur(Il2CppObject* item) {
    const MethodInfo* m = FindMethodPrefix(A.inventory, "GetDurability", {"Item"});
    if (!m) return -1;
    bool ok; Il2CppObject* r = Call(m, nullptr, {item}, &ok);
    return (ok && r) ? *(float*)il2cpp_object_unbox(r) : -1;
}

// Maximum durability: every item has its own maximum (e.g. 300). We look for
// 1) an attribute like "MaxDurability" on the item or its definition,
// 2) otherwise the durability of a fresh instance (the definition's default item).
static bool AttrNumber(Il2CppObject* v, float& out) {
    if (!v) return false;
    const char* n = il2cpp_class_get_name(il2cpp_object_get_class(v));
    void* d = il2cpp_object_unbox(v);
    if (!strcmp(n, "Single")) { out = *(float*)d; return true; }
    if (!strcmp(n, "Int32")) { out = (float)*(int32_t*)d; return true; }
    if (!strcmp(n, "UInt32")) { out = (float)*(uint32_t*)d; return true; }
    if (!strcmp(n, "Double")) { out = (float)*(double*)d; return true; }
    return false;
}

static std::vector<Il2CppObject*> AttributeList(Il2CppObject* obj) {
    if (!obj) return {};
    const MethodInfo* m = FindMethod(il2cpp_object_get_class(obj), "GetAttributeList", 0);
    bool ok; Il2CppObject* r = m ? Call(m, obj, {}, &ok) : nullptr;
    return ListItems(r);
}


static int g_attrLogged = 0;
static void LogAttributes(Il2CppObject* item, const char* label) {
    std::string out;
    for (Il2CppObject* a : AttributeList(item)) {
        std::string n = Narrow(StrW((Il2CppString*)CallByName(a, "get_Name")));
        bool ok; Il2CppObject* v = CallByName(a, "GetValueAsObject", {}, &ok);
        float f; std::string val = AttrNumber(v, f) ? std::to_string(f) :
            (v ? "<" + std::string(il2cpp_class_get_name(il2cpp_object_get_class(v))) + ">" : "null");
        out += n + "=" + val + "; ";
    }
    Log("Attributes %s: %s", label, out.c_str());
}

static float MaxDurFor(Il2CppObject* item, Il2CppObject* def) {
    for (Il2CppObject* src : {item, def}) {
        for (Il2CppObject* a : AttributeList(src)) {
            std::string n = Lower8(Narrow(StrW((Il2CppString*)CallByName(a, "get_Name"))));
            bool isMax = n.find("max") != std::string::npos &&
                         (n.find("durab") != std::string::npos || n.find("health") != std::string::npos);
            if (!isMax) continue;
            bool ok; float f;
            if (AttrNumber(CallByName(a, "GetValueAsObject", {}, &ok), f) && f > 0) return f;
        }
    }
    Il2CppObject* defItem = def ? CallByName(def, "get_DefaultItem") : nullptr;
    float d = defItem ? GetDur(defItem) : -1;
    return d > 0 ? d : -1;
}

static bool RepairItem(Il2CppObject* coll, Il2CppObject* stack) {
    Il2CppObject* item = CallByName(stack, "get_Item");
    Il2CppObject* def = item ? CallByName(item, "get_ItemDefinition") : nullptr;
    if (!def || !IsUniqueDef(def)) return false;
    float cur = GetDur(item), mx = MaxDurFor(item, def);
    if (g_attrLogged < 3) { g_attrLogged++; LogAttributes(item, Narrow(UnityName(def)).c_str()); Log("Durability %g / maximum %g", cur, mx); }
    if (mx <= 0) { g_lastError = "maximum durability of this item is unknown (see SMTrainer.log)"; return false; }
    if (cur < 0 || cur >= mx) return false;
    if (const MethodInfo* m = FindMethodPrefix(A.inventory, "SetDurability", {"Item", "Single"})) {
        bool ok; Call(m, nullptr, {item, &mx}, &ok);
        if (GetDur(item) >= mx - 0.001f) return true;
    }
    // Fallback: write the item's "Durability" attribute directly.
    for (Il2CppObject* a : AttributeList(item)) {
        std::string n = Lower8(Narrow(StrW((Il2CppString*)CallByName(a, "get_Name"))));
        if (n != "durability") continue;
        Il2CppClass* ac = il2cpp_object_get_class(a);
        const MethodInfo* so = FindMethodPrefix(ac, "SetOverrideValue", {"Single"});
        if (!so) so = FindMethodPrefix(ac, "SetValue", {"Single"});
        if (!so) { Log("Repair: no setter on attribute %s", ClassName(ac).c_str()); break; }
        bool ok; CallPrefix(so, a, {&mx}, &ok);
        if (const MethodInfo* rv = FindMethod(il2cpp_object_get_class(item), "ReevaluateAttributes", 0)) Call(rv, item, {});
        break;
    }
    bool done = GetDur(item) >= mx - 0.001f;
    if (!done) { Log("Repair: durability still %g after both attempts", GetDur(item)); g_lastError = "the game did not accept the new durability (see SMTrainer.log)"; }
    return done;
}

static void NotifyCollChanged(Il2CppObject* coll) {
    if (const MethodInfo* m = FindMethod(il2cpp_object_get_class(coll), "CallOnItemCollectionUpdate", 0)) Call(m, coll, {});
}

static std::wstring MT_Repair(Il2CppObject* coll, Il2CppObject* stack) {
    g_lastError.clear();
    if (!StillInGame(coll)) return T(L"This inventory no longer exists. Please click \u201CRefresh\u201D.");
    int n = 0, cand = 0;
    for (Il2CppObject* s : CollectionStacks(coll)) {
        if (stack && s != stack) continue;
        Il2CppObject* item = CallByName(s, "get_Item");
        Il2CppObject* def = item ? CallByName(item, "get_ItemDefinition") : nullptr;
        if (!def || !IsUniqueDef(def)) continue;
        cand++;
        if (RepairItem(coll, s)) n++;
    }
    if (n > 0) NotifyCollChanged(coll);
    if (stack && cand == 0) return T(L"This item has no durability (only tools, weapons and gear do).");
    if (n == 0) return g_lastError.empty() ? std::wstring(T(L"Nothing to repair, everything is already in perfect condition.")) : T(L"Repair failed: ") + W(g_lastError);
    return std::to_wstring(n) + T(L" item(s) repaired.");
}

// ---------------------------------------------------------------- Machine repair
// Every machine part, wall and weak point is a "Structure" with its own Health component.
// Structure.Repair(useMaterials=false) is the game's own repair (networked, like the repair tool).
// World objects of type "Repair" (broken bridges etc. that belong to quests) are skipped.
static float HealthVal(Il2CppObject* health, const char* getter) {
    bool ok; Il2CppObject* r = health ? CallByName(health, getter, {}, &ok) : nullptr;
    return r ? *(float*)il2cpp_object_unbox(r) : -1;
}

static std::wstring MT_RepairMachine() {
    g_lastError.clear();
    Il2CppClass* sc = FindClass("", "Structure");
    if (!sc) return L"Structure class not found.";
    int damaged = 0, repaired = 0;
    for (Il2CppObject* s : FindSceneObjects(sc)) {
        if (!strcmp(il2cpp_class_get_name(il2cpp_object_get_class(s)), "Repair")) continue;
        if (!BoolCall(s, "get_IsPieceBuilt")) continue;
        Il2CppObject* h = CallByName(s, "get_StructureHealth");
        float cur = HealthVal(h, "get_HealthValue"), mx = HealthVal(h, "get_MaxHealthValue");
        if (cur < 0 || mx <= 0 || cur >= mx - 0.01f) continue;
        damaged++;
        if (const MethodInfo* m = FindMethodPrefix(il2cpp_object_get_class(s), "Repair", {"Boolean"})) {
            bool useMaterials = false, ok;
            Call(m, s, {&useMaterials}, &ok);
        }
        if (HealthVal(h, "get_HealthValue") < mx - 0.01f)   // fallback: heal the health component directly
            if (const MethodInfo* hf = FindMethod(il2cpp_object_get_class(h), "HealToFull", 0)) Call(hf, h, {});
        if (HealthVal(h, "get_HealthValue") >= mx - 0.01f) repaired++;
    }
    Log("Machine repair: %d damaged, %d repaired", damaged, repaired);
    if (damaged == 0) return T(L"Nothing to repair, the machine is in perfect condition.");
    return std::to_wstring(repaired) + T(L" of ") + std::to_wstring(damaged) + T(L" damaged parts repaired.") +
           (repaired < damaged ? T(L" (see SMTrainer.log)") : L"");
}

// ---------------------------------------------------------------- Kill all zombies
// Damage is applied through Health.Damage(amount, attacker) with the local player's NetworkObject
// as attacker, so the game credits the kill to the player (kill counters, loot, quests).
static Il2CppObject* LocalPlayerNetworkObject() {
    Il2CppClass* spd = FindClass("", "SavePlayerData");
    if (!spd) return nullptr;
    Il2CppClass* noClass = FindClass("Fusion", "NetworkObject");
    for (Il2CppObject* p : FindSceneObjects(spd)) {
        if (!BoolCall(p, "get_HasInputAuthority")) continue;
        bool ok;
        // Fusion exposes the owning NetworkObject as property or field depending on the version.
        if (Il2CppObject* no = CallByName(p, "get_Object", {}, &ok)) return no;
        if (Il2CppObject* no = FieldObj(p, "Object")) return no;
        // Last resort: the NetworkObject component on the player's GameObject.
        Il2CppObject* go = CallByName(p, "get_gameObject");
        if (go && noClass && A.gameObject)
            if (const MethodInfo* gc = FindMethodPrefix(A.gameObject, "GetComponent", {"Type"}))
                if (il2cpp_method_get_param_count(gc) == 1)
                    if (Il2CppObject* no = Call(gc, go, {TypeObject(noClass)}, &ok)) return no;
    }
    return nullptr;
}

static std::wstring MT_KillAllZombies() {
    g_lastError.clear();
    Il2CppClass* ec = FindClass("", "EnemyController");
    if (!ec) return L"EnemyController class not found.";
    Il2CppObject* attacker = LocalPlayerNetworkObject();
    if (!attacker) Log("Kill all: local player NetworkObject not found, kills will not be credited");
    int alive = 0, killed = 0;
    for (Il2CppObject* e : FindSceneObjects(ec)) {
        if (!BoolCall(e, "get_IsAlive")) continue;
        Il2CppObject* h = FieldObj(e, "myHealth");
        if (!h) continue;
        alive++;
        float hp = HealthVal(h, "get_HealthValue"), sh = HealthVal(h, "get_ShieldValue");
        float amount = (hp > 0 ? hp : 0) + (sh > 0 ? sh : 0);
        amount = amount * 10.0f + 10000.0f;   // generous margin for armor/difficulty modifiers
        bool ok = false;
        if (attacker)
            if (const MethodInfo* m = FindMethodPrefix(il2cpp_object_get_class(h), "Damage", {"Single", "NetworkObject"}))
                if (il2cpp_method_get_param_count(m) == 2) Call(m, h, {&amount, attacker}, &ok);
        if (!BoolCall(h, "IsAlive")) { killed++; continue; }
        // Fallback (not credited to a player): immediate death
        if (const MethodInfo* d = FindMethod(il2cpp_object_get_class(h), "ImmediateDeath", 0)) Call(d, h, {}, &ok);
        if (!BoolCall(h, "IsAlive")) killed++;
    }
    Log("Kill all: %d alive, %d killed, attacker %s", alive, killed, attacker ? "set" : "missing");
    if (alive == 0) return T(L"No living zombies found nearby.");
    return std::to_wstring(killed) + T(L" of ") + std::to_wstring(alive) + T(L" zombies killed") +
           (attacker ? T(L" (credited to you).") : T(L" (could not be credited to you)."));
}

// Returns all collections containing an item of this definition.
static std::vector<std::pair<Il2CppObject*, int>> g_found;
static std::wstring MT_Find(Il2CppObject* def) {
    g_found.clear();
    int total = 0;
    for (auto& c : g_colls) {
        int n = CollAmountOfDef(c.coll, def);
        if (n > 0) { g_found.push_back({c.coll, n}); total += n; }
    }
    if (g_found.empty()) return L"\u201C" + DisplayName(def) + T(L"\u201D is not in any loaded inventory.");
    return L"\u201C" + DisplayName(def) + T(L"\u201D found: ") + std::to_wstring(total) + T(L" pieces in ") +
           std::to_wstring(g_found.size()) + T(L" inventories (left list filtered, \u201CRefresh\u201D clears the filter).");
}

static std::wstring MT_AddNew(Il2CppObject* coll, Il2CppObject* def, int amount) {
    g_lastError.clear();
    if (!StillInGame(coll)) return T(L"This inventory no longer exists. Please click \u201CRefresh\u201D.");
    int added = NetAddNew(coll, def, amount);
    if (added <= 0) return T(L"Adding failed: ") + W(g_lastError.empty() ? "rejected by the game (storage full or item not allowed here?)" : g_lastError);
    return std::to_wstring(added) + L" \u00D7 " + UnityName(def) + T(L" added") + (added < amount ? T(L" (limit reached).") : L".");
}

// ---------------------------------------------------------------- Diagnostics
// Writes the structure and state of relevant game classes to SMTrainer-Diagnostics.txt,
// so that missing features can be implemented against the real signatures.
// Read-only, changes nothing.
static FILE* g_diag;
static void D(const char* fmt, ...) {
    if (!g_diag) return;
    va_list ap; va_start(ap, fmt); vfprintf(g_diag, fmt, ap); va_end(ap);
    fputc('\n', g_diag);
    fflush(g_diag);   // write immediately so a crash shows where it happened
}

static std::string TypeName(const Il2CppType* t) {
    if (!t) return "?";
    char* n = il2cpp_type_get_name(t);
    return n ? n : "?";
}

static bool NameHasAny(const char* n, std::initializer_list<const char*> keys) {
    for (const char* k : keys) if (strstr(n, k)) return true;
    return false;
}

static void DumpClass(Il2CppClass* k) {
    Il2CppClass* p = il2cpp_class_get_parent(k);
    D("\nclass %s : %s", ClassName(k).c_str(), p ? ClassName(p).c_str() : "-");
    void* it = nullptr;
    while (void* f = il2cpp_class_get_fields(k, &it)) {
        int fl = il2cpp_field_get_flags(f);
        D("  field %s%s %s @0x%zx", (fl & 0x10) ? "static " : "", TypeName(il2cpp_field_get_type(f)).c_str(),
          il2cpp_field_get_name(f), (fl & 0x10) ? (size_t)0 : il2cpp_field_get_offset(f));
    }
    it = nullptr;
    while (const MethodInfo* m = il2cpp_class_get_methods(k, &it)) {
        uint32_t iflags = 0, fl = il2cpp_method_get_flags(m, &iflags);
        std::string sig;
        uint32_t pc = il2cpp_method_get_param_count(m);
        for (uint32_t i = 0; i < pc; i++) {
            if (i) sig += ", ";
            const char* pn = il2cpp_method_get_param_name(m, i);
            sig += TypeName(il2cpp_method_get_param(m, i)) + " " + (pn ? pn : "");
        }
        D("  method %s%s%s %s(%s)", (fl & 0x10) ? "static " : "", (fl & 0x40) ? "virtual " : "",
          TypeName(il2cpp_method_get_return_type(m)).c_str(), il2cpp_method_get_name(m), sig.c_str());
    }
}

static int CountStacks(Il2CppObject* coll) { return (int)CollectionStacks(coll).size(); }

// Prints the instance fields of an object with their current values.
// Only real object references are followed (no raw pointers, no structs).
static void DumpFields(Il2CppObject* obj, const char* indent) {
    for (Il2CppClass* k = il2cpp_object_get_class(obj); k; k = il2cpp_class_get_parent(k)) {
        const char* kn = il2cpp_class_get_name(k);
        if (!kn || !strcmp(kn, "Object") || !strcmp(kn, "MonoBehaviour") || !strcmp(kn, "Behaviour") || !strcmp(kn, "Component") ||
            !strcmp(kn, "ScriptableObject") || !strcmp(kn, "NetworkBehaviour") || !strcmp(kn, "SimulationBehaviour")) break;
        void* it = nullptr;
        while (void* f = il2cpp_class_get_fields(k, &it)) {
            if (il2cpp_field_get_flags(f) & 0x10) continue;
            const Il2CppType* t = il2cpp_field_get_type(f);
            int tt = il2cpp_type_get_type(t);
            uint8_t* addr = (uint8_t*)obj + il2cpp_field_get_offset(f);
            std::string tn = TypeName(t);
            const char* fn = il2cpp_field_get_name(f);
            Il2CppClass* fk = il2cpp_class_from_type(t);
            bool isRef = tt == 0x12 || tt == 0x0e || tt == 0x1d || tt == 0x14 || tt == 0x1c ||
                         (tt == 0x15 && fk && !il2cpp_class_is_valuetype(fk));
            if (tt == 0x08) { D("%s%s %s = %d", indent, tn.c_str(), fn, *(int32_t*)addr); continue; }
            if (tt == 0x09) { D("%s%s %s = %u", indent, tn.c_str(), fn, *(uint32_t*)addr); continue; }
            if (tt == 0x02) { D("%s%s %s = %s", indent, tn.c_str(), fn, *(bool*)addr ? "true" : "false"); continue; }
            if (tt == 0x0c) { D("%s%s %s = %g", indent, tn.c_str(), fn, *(float*)addr); continue; }
            if (!isRef) { D("%s%s %s (not read)", indent, tn.c_str(), fn); continue; }
            Il2CppObject* v = *(Il2CppObject**)addr;
            if (!v) { D("%s%s %s = null", indent, tn.c_str(), fn); continue; }
            Il2CppClass* vk = il2cpp_object_get_class(v);
            std::string extra;
            if (tt == 0x0e) extra = " = \"" + Narrow(StrW((Il2CppString*)v)) + "\"";
            else if (A.itemCollection && il2cpp_class_is_assignable_from(A.itemCollection, vk))
                extra = " -> ItemCollection \"" + Narrow(StrW((Il2CppString*)CallByName(v, "get_Name"))) +
                        "\" with " + std::to_string(CountStacks(v)) + " stacks";
            D("%s%s %s = <%s>%s", indent, tn.c_str(), fn, ClassName(vk).c_str(), extra.c_str());
        }
    }
}

static std::wstring MT_Diagnose() {
    std::string err;
    if (!InitApi(err)) return W(err);
    wchar_t path[MAX_PATH]; wcscpy(path, g_logPath);
    wchar_t* slash = wcsrchr(path, L'\\');
    wcscpy(slash ? slash + 1 : path, L"SMTrainer-Diagnostics.txt");
    g_diag = _wfopen(path, L"w");
    if (!g_diag) return T(L"Could not write the diagnostics file.");

    D("\n=== Runtime: machine and enemies ===");
    for (const char* cn : {"WeakPoint", "StructureHealth", "Structure", "WeakPointSystem", "EnemyController",
                           "NetworkHealth", "VehicleHealth", "MachineHealth"}) {
        Il2CppClass* k = FindClass("", cn);
        if (!k) { D("\nCLASS %s: not present", cn); continue; }
        auto objs = FindSceneObjects(k);
        D("\nCLASS %s: %zu active objects", ClassName(k).c_str(), objs.size());
        int shown = 0;
        for (Il2CppObject* o : objs) {
            if (shown++ >= 2) break;
            Il2CppObject* go = CallByName(o, "get_gameObject");
            D("  EXAMPLE on GameObject \"%s\" (%s)", Narrow(UnityName(go)).c_str(), ClassName(il2cpp_object_get_class(o)).c_str());
            if (go && A.gameObject && A.component)
                if (const MethodInfo* gc = FindMethodPrefix(A.gameObject, "GetComponents", {"Type"}))
                    if (il2cpp_method_get_param_count(gc) == 1) {
                        std::string comps;
                        for (Il2CppObject* c : ListItems(Call(gc, go, {TypeObject(A.component)})))
                            comps += ClassName(il2cpp_object_get_class(c)) + ", ";
                        D("    Components: %s", comps.c_str());
                    }
            DumpFields(o, "    ");
        }
    }

    D("\n=== Classes ===");
    size_t count = 0;
    const Il2CppAssembly** asms = il2cpp_domain_get_assemblies(il2cpp_domain_get(), &count);
    for (size_t a = 0; a < count; a++) {
        const Il2CppImage* img = il2cpp_assembly_get_image(asms[a]);
        const char* iname = il2cpp_image_get_name(img);
        if (!iname) continue;
        bool game = strstr(iname, "Assembly-CSharp") != nullptr;
        bool uis = strstr(iname, "UltimateInventorySystem") != nullptr;
        bool ucc = strstr(iname, "Opsive.UltimateCharacterController.dll") != nullptr;
        if (!game && !uis && !ucc) continue;
        if (ucc) {   // only health/damage classes from the character controller
            size_t n2 = il2cpp_image_get_class_count(img);
            D("\n##### %s", iname);
            for (size_t i = 0; i < n2; i++) {
                Il2CppClass* k = il2cpp_image_get_class(img, i);
                const char* kn = il2cpp_class_get_name(k);
                if (!kn || kn[0] == '<' || strchr(kn, '`') || il2cpp_class_is_generic(k)) continue;
                if (!strcmp(kn, "Health") || !strcmp(kn, "CharacterHealth") || !strcmp(kn, "DamageData") ||
                    !strcmp(kn, "IDamageTarget") || !strcmp(kn, "IDamageSource") || !strcmp(kn, "DamageProcessor"))
                    DumpClass(k);
            }
            continue;
        }
        D("\n##### %s", iname);
        size_t n = il2cpp_image_get_class_count(img);
        for (size_t i = 0; i < n; i++) {
            Il2CppClass* k = il2cpp_image_get_class(img, i);
            const char* kn = il2cpp_class_get_name(k);
            if (!kn || kn[0] == '<' || strchr(kn, '`')) continue;   // never touch generic type definitions (crash risk)
            bool want = game && NameHasAny(kn, {"Repair", "WeakPoint", "StructureHealth", "Structure", "EnemyController",
                                        "Zombie", "NetworkHealth", "Damage", "Kill", "Death", "EnemySpawner",
                                        "WaveManager", "Achievement", "PlayerStat", "Statistic", "Vehicle"});
            if (uis) want = want && NameHasAny(kn, {"Inventory", "ItemCollection", "ItemStack", "ItemDefinition", "Localiz", "InventorySystemManager"});
            if (!strcmp(kn, "InventorySystemManager")) want = true;
            // Nested classes inside generic definitions are generic too: skip them.
            bool generic = false;
            for (Il2CppClass* o = k; o && !generic; o = il2cpp_class_get_declaring_type(o))
                generic = il2cpp_class_is_generic(o) || strchr(il2cpp_class_get_name(o), '`');
            if (want && !generic) DumpClass(k);
        }
    }

    fclose(g_diag); g_diag = nullptr;
    Log("Diagnostics written");
    return T(L"Diagnostics saved: SMTrainer-Diagnostics.txt (next to SMTrainerCore.dll).");
}

// ---------------------------------------------------------------- Main-thread dispatch
// The loader (SMTrainerLoader.dll) hooks the game window and runs our functions
// on the game's main thread.
static LoaderApi* g_api;

static void RunTrampoline(void* ctx) { (*(std::function<void()>*)ctx)(); }

static bool RunOnMain(std::function<void()> fn, UINT timeoutMs = 15000) {
    return g_api->RunOnMain(RunTrampoline, &fn, timeoutMs);
}

// ---------------------------------------------------------------- UI
enum {
    ID_COLLS = 100, ID_ITEMS, ID_REFRESH, ID_AMOUNT, ID_SETAMOUNT, ID_DELETE,
    ID_SEARCH, ID_DEFS, ID_ADDAMOUNT, ID_ADD, ID_STATUS, ID_COLLSEARCH, ID_DIAG, ID_RELOAD, ID_FIND, ID_REPAIR, ID_REPAIRALL, ID_LANG, ID_MACHINE, ID_KILLALL
};
static HWND g_wnd, hColls, hCollSearch, hItems, hAmount, hSearch, hDefs, hAddAmount, hStatus;
static std::vector<int> g_defView;    // indices into g_defs shown by the filter
static std::vector<int> g_collView;   // indices into g_colls shown by the filter
static bool g_findActive = false;     // left list restricted to the locations of an item
static HFONT g_font;
static const UINT WM_TRAINER_STOP = WM_APP + 0x3B0;

static void ApplyUiLanguage(bool force = false);
static void SetStatus(const std::wstring& s) { SetWindowTextW(hStatus, s.c_str()); }

static std::wstring Lower(std::wstring s) { for (auto& ch : s) ch = towlower(ch); return s; }

static std::wstring SearchText(HWND edit) {
    wchar_t q[128]; GetWindowTextW(edit, q, 128);
    return Lower(q);
}

static void FillColls() {
    std::wstring q = SearchText(hCollSearch);
    SendMessageW(hColls, LB_RESETCONTENT, 0, 0);
    g_collView.clear();
    for (size_t i = 0; i < g_colls.size(); i++) {
        if (!q.empty() && Lower(g_colls[i].label).find(q) == std::wstring::npos) continue;
        if (g_findActive && std::none_of(g_found.begin(), g_found.end(), [&](auto& f) { return f.first == g_colls[i].coll; })) continue;
        g_collView.push_back((int)i);
        SendMessageW(hColls, LB_ADDSTRING, 0, (LPARAM)g_colls[i].label.c_str());
    }
}

static void FillItems() {
    ListView_DeleteAllItems(hItems);
    for (size_t i = 0; i < g_stacks.size(); i++) {
        LVITEMW it{}; it.mask = LVIF_TEXT; it.iItem = (int)i;
        const std::wstring& shown = g_stacks[i].name.empty() ? g_stacks[i].id : g_stacks[i].name;
        it.pszText = (LPWSTR)shown.c_str();
        ListView_InsertItem(hItems, &it);
        ListView_SetItemText(hItems, (int)i, 1, (LPWSTR)g_stacks[i].id.c_str());
        std::wstring a = std::to_wstring(g_stacks[i].amount);
        ListView_SetItemText(hItems, (int)i, 2, (LPWSTR)a.c_str());
        std::wstring z;
        if (g_stacks[i].dur >= 0 && g_stacks[i].maxDur > 0)
            z = std::to_wstring((int)(g_stacks[i].dur / g_stacks[i].maxDur * 100.0f + 0.5f)) + L" %  (" +
                std::to_wstring((int)(g_stacks[i].dur + 0.5f)) + L"/" + std::to_wstring((int)(g_stacks[i].maxDur + 0.5f)) + L")";
        else if (g_stacks[i].dur >= 0)
            z = std::to_wstring((int)(g_stacks[i].dur + 0.5f));
        ListView_SetItemText(hItems, (int)i, 3, (LPWSTR)z.c_str());
    }
}

static std::wstring DefLabel(const DefEntry& d) {
    return d.name.empty() ? d.id : d.name + L"  (" + d.id + L")";
}

static void FillDefs() {
    std::wstring q = SearchText(hSearch);
    SendMessageW(hDefs, LB_RESETCONTENT, 0, 0);
    g_defView.clear();
    for (size_t i = 0; i < g_defs.size(); i++) {
        std::wstring label = DefLabel(g_defs[i]);
        if (!q.empty() && Lower(label).find(q) == std::wstring::npos) continue;
        g_defView.push_back((int)i);
        SendMessageW(hDefs, LB_ADDSTRING, 0, (LPARAM)label.c_str());
    }
}

static int SelColl() {
    int i = (int)SendMessageW(hColls, LB_GETCURSEL, 0, 0);
    return (i >= 0 && i < (int)g_collView.size()) ? g_collView[i] : -1;
}
static int SelStack() {
    int i = ListView_GetNextItem(hItems, -1, LVNI_SELECTED);
    return (i >= 0 && i < (int)g_stacks.size()) ? i : -1;
}

static int ReadInt(HWND edit, bool& ok) {
    wchar_t b[32]; GetWindowTextW(edit, b, 32);
    wchar_t* end = nullptr;
    long v = wcstol(b, &end, 10);
    ok = end != b && *end == 0 && v >= 0 && v <= 1000000;
    return (int)v;
}

static void Refresh() {
    g_findActive = false;
    std::wstring msg;
    if (!RunOnMain([&] { msg = MT_LoadInventories(); })) msg = T(L"Game not responding (is it loading?).");
    ApplyUiLanguage();
    FillColls(); FillDefs();
    g_stacks.clear(); FillItems();
    SetStatus(msg);
}

static void ReloadStacks(int keepSel = -1) {
    int c = SelColl();
    if (c < 0) { g_stacks.clear(); FillItems(); return; }
    std::wstring msg;
    Il2CppObject* coll = g_colls[c].coll;
    if (!RunOnMain([&] { msg = MT_LoadStacks(coll); })) msg = T(L"Game not responding.");
    FillItems();
    if (keepSel >= 0 && keepSel < (int)g_stacks.size())
        ListView_SetItemState(hItems, keepSel, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
    (void)msg;
}

// ---------------------------------------------------------------- Auto refresh
// A timer reloads the item list every 2 s and the inventory list every 6 s.
// Selection and scroll position are kept; nothing is redrawn if nothing changed.
static const UINT_PTR AUTO_TIMER = 1;
static const UINT AUTO_INTERVAL_MS = 2000;
static bool g_busy = false;          // a user action (or its message box) is in progress
static bool g_programmatic = false;  // list is being refilled by code, ignore selection events
static int g_autoTick = 0;

static bool SameStacks(const std::vector<StackEntry>& a, const std::vector<StackEntry>& b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); i++)
        if (a[i].stack != b[i].stack || a[i].amount != b[i].amount || a[i].name != b[i].name ||
            (int)a[i].dur != (int)b[i].dur || (int)a[i].maxDur != (int)b[i].maxDur) return false;
    return true;
}

static void RefillItemsKeepState(Il2CppObject* selStack) {
    int top = ListView_GetTopIndex(hItems);
    g_programmatic = true;
    SendMessageW(hItems, WM_SETREDRAW, FALSE, 0);
    FillItems();
    for (size_t i = 0; i < g_stacks.size(); i++)
        if (g_stacks[i].stack == selStack)
            ListView_SetItemState(hItems, (int)i, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
    if (top > 0 && !g_stacks.empty()) {
        RECT rc{}; ListView_GetItemRect(hItems, 0, &rc, LVIR_BOUNDS);
        ListView_Scroll(hItems, 0, top * (rc.bottom - rc.top));
    }
    SendMessageW(hItems, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(hItems, nullptr, TRUE);
    g_programmatic = false;
}

static void AutoRefresh() {
    if (g_busy || !IsWindowVisible(g_wnd) || IsIconic(g_wnd)) return;
    g_busy = true;
    // Inventory list (every 3rd tick)
    if (++g_autoTick % 3 == 0) {
        int c = SelColl();
        Il2CppObject* selColl = c >= 0 ? g_colls[c].coll : nullptr;
        std::vector<std::wstring> before;
        for (auto& e : g_colls) before.push_back(e.label);
        if (RunOnMain([&] { MT_LoadInventories(true); }, 3000)) {
            ApplyUiLanguage();
            std::vector<std::wstring> after;
            for (auto& e : g_colls) after.push_back(e.label);
            if (before != after) {
                int top = (int)SendMessageW(hColls, LB_GETTOPINDEX, 0, 0);
                g_programmatic = true;
                SendMessageW(hColls, WM_SETREDRAW, FALSE, 0);
                FillColls();
                for (size_t i = 0; i < g_collView.size(); i++)
                    if (g_colls[g_collView[i]].coll == selColl) { SendMessageW(hColls, LB_SETCURSEL, i, 0); break; }
                SendMessageW(hColls, LB_SETTOPINDEX, top, 0);
                SendMessageW(hColls, WM_SETREDRAW, TRUE, 0);
                InvalidateRect(hColls, nullptr, TRUE);
                g_programmatic = false;
            }
        }
    }
    // Item list of the selected inventory (every tick)
    int c = SelColl();
    if (c >= 0) {
        int s = SelStack();
        Il2CppObject* selStack = s >= 0 ? g_stacks[s].stack : nullptr;
        Il2CppObject* coll = g_colls[c].coll;
        std::vector<StackEntry> before = g_stacks;
        if (RunOnMain([&] { MT_LoadStacks(coll); }, 3000) && !SameStacks(before, g_stacks))
            RefillItemsKeepState(selStack);
    }
    g_busy = false;
}

// Controls with a translatable caption (English source text) for switching the UI language.
static std::vector<std::pair<HWND, const wchar_t*>> g_captions;
static bool g_appliedDe = false;
static const wchar_t* kTitle = L"Survival Machine \u2013 Inventory Editor (v0.13.0)";

static HWND MakeCtl(const wchar_t* cls, const wchar_t* text, DWORD style, int x, int y, int w, int h, int id, DWORD ex = 0) {
    HWND c = CreateWindowExW(ex, cls, T(text), WS_CHILD | WS_VISIBLE | style, x, y, w, h, g_wnd, (HMENU)(INT_PTR)id, g_self, nullptr);
    if (text && *text && wcscmp(cls, L"EDIT") != 0) g_captions.push_back({c, text});
    SendMessageW(c, WM_SETFONT, (WPARAM)g_font, TRUE);
    return c;
}

static void ApplyUiLanguage(bool force) {
    if (!force && g_appliedDe == g_uiDe) return;
    g_appliedDe = g_uiDe;
    for (auto& c : g_captions) SetWindowTextW(c.first, T(c.second));
    SetWindowTextW(g_wnd, T(kTitle));
    const wchar_t* cols[] = {L"Name", L"ID", L"Amount", L"Durability"};
    for (int i = 0; i < 4; i++) {
        LVCOLUMNW col{}; col.mask = LVCF_TEXT; col.pszText = (LPWSTR)T(cols[i]);
        ListView_SetColumn(hItems, i, &col);
    }
    if (HWND cb = GetDlgItem(g_wnd, ID_LANG)) {
        int sel = (int)SendMessageW(cb, CB_GETCURSEL, 0, 0);
        SendMessageW(cb, CB_RESETCONTENT, 0, 0);
        for (const wchar_t* t : {L"As in game", L"German", L"English"}) SendMessageW(cb, CB_ADDSTRING, 0, (LPARAM)T(t));
        SendMessageW(cb, CB_SETCURSEL, sel < 0 ? 0 : sel, 0);
    }
    InvalidateRect(g_wnd, nullptr, TRUE);
}

static LRESULT CALLBACK TrainerProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_CREATE: {
        g_wnd = h;
        MakeCtl(L"STATIC", L"Inventories and storage (search):", 0, 10, 10, 300, 18, 0);
        hCollSearch = MakeCtl(L"EDIT", L"", WS_BORDER | ES_AUTOHSCROLL | WS_TABSTOP, 10, 30, 300, 24, ID_COLLSEARCH);
        hColls = MakeCtl(L"LISTBOX", L"", WS_BORDER | WS_VSCROLL | WS_HSCROLL | LBS_NOTIFY | LBS_NOINTEGRALHEIGHT | WS_TABSTOP, 10, 60, 300, 400, ID_COLLS);
        SendMessageW(hColls, LB_SETHORIZONTALEXTENT, 700, 0);
        MakeCtl(L"BUTTON", L"Refresh", BS_PUSHBUTTON | WS_TABSTOP, 10, 468, 100, 28, ID_REFRESH);
        MakeCtl(L"BUTTON", L"Diagnostics", BS_PUSHBUTTON | WS_TABSTOP, 114, 468, 84, 28, ID_DIAG);
        MakeCtl(L"BUTTON", L"Reload", BS_PUSHBUTTON | WS_TABSTOP, 202, 468, 90, 28, ID_RELOAD);

        MakeCtl(L"STATIC", L"Items:", 0, 320, 10, 200, 18, 0);
        MakeCtl(L"STATIC", L"Names:", 0, 580, 10, 50, 18, 0);
        {
            HWND cb = MakeCtl(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, 630, 5, 130, 200, ID_LANG);
            SendMessageW(cb, CB_ADDSTRING, 0, (LPARAM)T(L"As in game"));
            SendMessageW(cb, CB_ADDSTRING, 0, (LPARAM)T(L"German"));
            SendMessageW(cb, CB_ADDSTRING, 0, (LPARAM)T(L"English"));
            SendMessageW(cb, CB_SETCURSEL, 0, 0);
        }
        hItems = MakeCtl(WC_LISTVIEWW, L"", WS_BORDER | LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS | WS_TABSTOP, 320, 30, 440, 358, ID_ITEMS);
        ListView_SetExtendedListViewStyle(hItems, LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES);
        LVCOLUMNW col{}; col.mask = LVCF_TEXT | LVCF_WIDTH;
        col.pszText = (LPWSTR)T(L"Name"); col.cx = 150; ListView_InsertColumn(hItems, 0, &col);
        col.pszText = (LPWSTR)T(L"ID"); col.cx = 105; ListView_InsertColumn(hItems, 1, &col);
        col.pszText = (LPWSTR)T(L"Amount"); col.cx = 52; ListView_InsertColumn(hItems, 2, &col);
        col.pszText = (LPWSTR)T(L"Durability"); col.cx = 110; ListView_InsertColumn(hItems, 3, &col);
        MakeCtl(L"BUTTON", L"Repair", BS_PUSHBUTTON | WS_TABSTOP, 320, 394, 140, 28, ID_REPAIR);
        MakeCtl(L"BUTTON", L"Repair all in this inventory", BS_PUSHBUTTON | WS_TABSTOP, 466, 394, 294, 28, ID_REPAIRALL);
        MakeCtl(L"STATIC", L"New amount:", 0, 320, 432, 80, 18, 0);
        hAmount = MakeCtl(L"EDIT", L"", WS_BORDER | ES_NUMBER | WS_TABSTOP, 400, 428, 80, 24, ID_AMOUNT);
        MakeCtl(L"BUTTON", L"Set amount", BS_PUSHBUTTON | WS_TABSTOP, 488, 426, 120, 28, ID_SETAMOUNT);
        MakeCtl(L"BUTTON", L"Delete", BS_PUSHBUTTON | WS_TABSTOP, 616, 426, 144, 28, ID_DELETE);

        MakeCtl(L"STATIC", L"Add item (search name or ID):", 0, 770, 10, 250, 18, 0);
        hSearch = MakeCtl(L"EDIT", L"", WS_BORDER | ES_AUTOHSCROLL | WS_TABSTOP, 770, 30, 250, 24, ID_SEARCH);
        hDefs = MakeCtl(L"LISTBOX", L"", WS_BORDER | WS_VSCROLL | WS_HSCROLL | LBS_NOTIFY | LBS_NOINTEGRALHEIGHT | WS_TABSTOP, 770, 60, 250, 360, ID_DEFS);
        SendMessageW(hDefs, LB_SETHORIZONTALEXTENT, 600, 0);
        MakeCtl(L"STATIC", L"Amount:", 0, 770, 432, 46, 18, 0);
        hAddAmount = MakeCtl(L"EDIT", L"1", WS_BORDER | ES_NUMBER | WS_TABSTOP, 816, 428, 56, 24, ID_ADDAMOUNT);
        MakeCtl(L"BUTTON", L"Add", BS_PUSHBUTTON | WS_TABSTOP, 878, 426, 82, 28, ID_ADD);
        MakeCtl(L"BUTTON", L"Find", BS_PUSHBUTTON | WS_TABSTOP, 964, 426, 56, 28, ID_FIND);

        MakeCtl(L"BUTTON", L"Repair machine", BS_PUSHBUTTON | WS_TABSTOP, 10, 506, 140, 28, ID_MACHINE);
        MakeCtl(L"BUTTON", L"Kill all zombies", BS_PUSHBUTTON | WS_TABSTOP, 156, 506, 136, 28, ID_KILLALL);
        hStatus = MakeCtl(L"STATIC", L"", SS_LEFT, 302, 474, 718, 60, ID_STATUS);
        PostMessageW(h, WM_COMMAND, ID_REFRESH, 0);
        SetTimer(h, AUTO_TIMER, AUTO_INTERVAL_MS, nullptr);
        return 0;
    }
    case WM_TIMER:
        if (wp == AUTO_TIMER) AutoRefresh();
        return 0;
    case WM_NOTIFY: {
        NMHDR* n = (NMHDR*)lp;
        if (n->idFrom == ID_ITEMS && n->code == LVN_ITEMCHANGED && !g_programmatic) {
            int s = SelStack();
            if (s >= 0) SetWindowTextW(hAmount, std::to_wstring(g_stacks[s].amount).c_str());
        }
        return 0;
    }
    case WM_COMMAND: {
        if (g_programmatic) return 0;
        struct BusyGuard { bool prev; BusyGuard() : prev(g_busy) { g_busy = true; } ~BusyGuard() { g_busy = prev; } } busyGuard;
        int id = LOWORD(wp), code = HIWORD(wp);
        if (id == ID_REFRESH) { Refresh(); return 0; }
        if (id == ID_RELOAD) { SetStatus(T(L"Reloading editor \u2026")); g_api->RequestReload(); return 0; }
        if (id == ID_DIAG) {
            SetStatus(T(L"Running diagnostics \u2026"));
            std::wstring res;
            if (!RunOnMain([&] { res = MT_Diagnose(); }, 120000)) res = T(L"Game not responding.");
            SetStatus(res);
            return 0;
        }
        if (id == ID_COLLS && code == LBN_SELCHANGE) { SetWindowTextW(hAmount, L""); ReloadStacks(); SetStatus(L""); return 0; }
        if (id == ID_COLLSEARCH && code == EN_CHANGE) { FillColls(); g_stacks.clear(); FillItems(); return 0; }
        if (id == ID_SEARCH && code == EN_CHANGE) { FillDefs(); return 0; }
        if (id == ID_SETAMOUNT || id == ID_DELETE) {
            int c = SelColl(), s = SelStack();
            if (c < 0 || s < 0) { SetStatus(T(L"Please select an inventory and an item first.")); return 0; }
            Il2CppObject* coll = g_colls[c].coll; Il2CppObject* st = g_stacks[s].stack;
            std::wstring res;
            if (id == ID_SETAMOUNT) {
                bool ok; int v = ReadInt(hAmount, ok);
                if (!ok) { SetStatus(T(L"Please enter a number between 0 and 1,000,000.")); return 0; }
                if (!RunOnMain([&] { res = (v == 0) ? MT_Delete(coll, st) : MT_SetAmount(coll, st, v); })) res = T(L"Game not responding.");
            } else {
                const std::wstring& nm = g_stacks[s].name.empty() ? g_stacks[s].id : g_stacks[s].name;
                std::wstring q = T(L"Really delete \u201C") + nm + T(L"\u201D from this inventory?");
                if (MessageBoxW(h, q.c_str(), T(L"Delete item"), MB_YESNO | MB_ICONQUESTION) != IDYES) return 0;
                if (!RunOnMain([&] { res = MT_Delete(coll, st); })) res = T(L"Game not responding.");
            }
            ReloadStacks(s);
            SetStatus(res);
            return 0;
        }
        if (id == ID_LANG && code == CBN_SELCHANGE) {
            int lang = (int)SendMessageW((HWND)lp, CB_GETCURSEL, 0, 0);
            SetStatus(T(L"Loading names \u2026"));
            std::wstring res;
            if (!RunOnMain([&] { res = MT_SetLanguage(lang); }, 60000)) res = T(L"Game not responding.");
            g_findActive = false;
            ApplyUiLanguage();
            FillColls(); FillDefs(); g_stacks.clear(); FillItems();
            SetStatus(res);
            return 0;
        }
        if (id == ID_MACHINE || id == ID_KILLALL) {
            std::wstring res;
            bool ok = id == ID_MACHINE ? RunOnMain([&] { res = MT_RepairMachine(); }, 30000)
                                       : RunOnMain([&] { res = MT_KillAllZombies(); }, 30000);
            if (!ok) res = T(L"Game not responding.");
            SetStatus(res);
            return 0;
        }
        if (id == ID_REPAIR || id == ID_REPAIRALL) {
            int c = SelColl(), st = SelStack();
            if (c < 0) { SetStatus(T(L"Please select an inventory first.")); return 0; }
            if (id == ID_REPAIR && st < 0) { SetStatus(T(L"Please select an item.")); return 0; }
            Il2CppObject* coll = g_colls[c].coll;
            Il2CppObject* stack = id == ID_REPAIR ? g_stacks[st].stack : nullptr;
            std::wstring res;
            if (!RunOnMain([&] { res = MT_Repair(coll, stack); })) res = T(L"Game not responding.");
            ReloadStacks(st);
            SetStatus(res);
            return 0;
        }
        if (id == ID_FIND) {
            int d = (int)SendMessageW(hDefs, LB_GETCURSEL, 0, 0);
            if (d < 0 || d >= (int)g_defView.size()) { SetStatus(T(L"Please select an item on the right.")); return 0; }
            Il2CppObject* def = g_defs[g_defView[d]].def;
            std::wstring res;
            if (!RunOnMain([&] { res = MT_Find(def); }, 60000)) res = T(L"Game not responding.");
            g_findActive = !g_found.empty();
            SetWindowTextW(hCollSearch, L"");
            FillColls(); g_stacks.clear(); FillItems();
            SetStatus(res);
            return 0;
        }
        if (id == ID_ADD) {
            int c = SelColl();
            int d = (int)SendMessageW(hDefs, LB_GETCURSEL, 0, 0);
            if (c < 0 || d < 0 || d >= (int)g_defView.size()) { SetStatus(T(L"Please select an inventory on the left and an item on the right.")); return 0; }
            bool ok; int v = ReadInt(hAddAmount, ok);
            if (!ok || v == 0) { SetStatus(T(L"Please enter an amount between 1 and 1,000,000.")); return 0; }
            Il2CppObject* coll = g_colls[c].coll; Il2CppObject* def = g_defs[g_defView[d]].def;
            std::wstring res;
            if (!RunOnMain([&] { res = MT_AddNew(coll, def, v); })) res = T(L"Game not responding.");
            ReloadStacks();
            SetStatus(res);
            return 0;
        }
        break;
    }
    case WM_TRAINER_STOP: {
        RECT wr; if (GetWindowRect(h, &wr)) { g_api->winX = wr.left; g_api->winY = wr.top; }
        DestroyWindow(h);
        return 0;
    }
    case WM_DESTROY:
        KillTimer(h, AUTO_TIMER);
        PostQuitMessage(0);
        return 0;
    case WM_CLOSE:
        ShowWindow(h, SW_HIDE);   // Trainer stays loaded; starting SMTrainer.exe again shows the window.
        return 0;
    }
    return DefWindowProcW(h, msg, wp, lp);
}

static HANDLE g_uiThread;
static DWORD g_uiThreadId;

static DWORD WINAPI UiThread(LPVOID ready) {
    INITCOMMONCONTROLSEX icc{sizeof(icc), ICC_LISTVIEW_CLASSES};
    InitCommonControlsEx(&icc);
    NONCLIENTMETRICSW ncm{}; ncm.cbSize = sizeof(ncm);
    SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0);
    g_font = CreateFontIndirectW(&ncm.lfMessageFont);

    WNDCLASSW wc{};
    wc.lpfnWndProc = TrainerProc; wc.hInstance = g_self; wc.lpszClassName = L"SMTrainerWnd";
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW); wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
    RegisterClassW(&wc);
    RECT r{0, 0, 1030, 548};
    AdjustWindowRect(&r, WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX, FALSE);
    HWND w = CreateWindowExW(0, L"SMTrainerWnd", T(kTitle),
                             WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX,
                             g_api->winX, g_api->winY, r.right - r.left, r.bottom - r.top, nullptr, nullptr, g_self, nullptr);
    ShowWindow(w, SW_SHOW);
    SetForegroundWindow(w);
    SetEvent((HANDLE)ready);
    MSG m;
    while (GetMessageW(&m, nullptr, 0, 0) > 0) {
        if (!IsDialogMessageW(w, &m)) { TranslateMessage(&m); DispatchMessageW(&m); }
    }
    UnregisterClassW(L"SMTrainerWnd", g_self);
    DeleteObject(g_font);
    return 0;
}

extern "C" __declspec(dllexport) bool CoreStart(LoaderApi* api) {
    if (!api || api->version != SMTRAINER_LOADER_API_VERSION) return false;
    g_api = api;
    swprintf(g_logPath, MAX_PATH, L"%lsSMTrainer.log", api->dir);
    Log("Editor v0.13.0 started");
    HMODULE ga = GetModuleHandleW(L"GameAssembly.dll");
    char missing[1024];
    if (!ga || !il2cpp_load_api(ga, missing, sizeof(missing))) {
        Log("Missing exports: %s", ga ? missing : "GameAssembly.dll");
        MessageBoxW(nullptr, L"This game version is not supported (see SMTrainer.log).", L"SM Trainer", MB_ICONERROR | MB_TOPMOST);
        return false;
    }
    HANDLE ready = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    g_uiThread = CreateThread(nullptr, 0, UiThread, ready, 0, &g_uiThreadId);
    WaitForSingleObject(ready, 10000);
    CloseHandle(ready);
    return g_uiThread != nullptr;
}

extern "C" __declspec(dllexport) bool CoreStop() {
    if (!g_uiThread) return true;
    PostMessageW(g_wnd, WM_TRAINER_STOP, 0, 0);
    if (WaitForSingleObject(g_uiThread, 30000) != WAIT_OBJECT_0) {
        Log("Editor not responding, old version stays in memory");
        return false;
    }
    CloseHandle(g_uiThread);
    g_uiThread = nullptr;
    Log("Editor unloaded");
    return true;
}

BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        g_self = inst;
        DisableThreadLibraryCalls(inst);
    }
    return TRUE;
}
