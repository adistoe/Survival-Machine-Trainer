// SMTrainerCore.dll - inventory editor for Survival Machine.
// Loaded into the running game. Does not modify any game files.
// All access to game objects runs on the game's main thread
// (via a window message to the Unity window, see SMTrainerLoader.dll).

#include <windows.h>
#include <commctrl.h>
#include <tlhelp32.h>
#include <string>
#include <vector>
#include <set>
#include <map>
#include <cmath>
#include <random>
#include <functional>
#include <algorithm>
#include <unordered_map>
#include <cstdio>
#include <cstdarg>
#include <cwctype>
#include "il2cpp_api.h"
#include "loader/loader_api.h"
#include "ui_strings.h"

static const wchar_t* VERSION = L"v1.1.0";

// UI language: true = German texts from ui_strings.h, false = English.
static bool g_uiDe = false;

static const wchar_t* T(const wchar_t* en) {
    if (!g_uiDe || !en)
        return en;
    for (const UiString& u : kUiStrings)
        if (!wcscmp(u.en, en))
            return u.de;
    return en;
}

// ---------------------------------------------------------------- API loading
#define IL2CPP_DEF(ret, name, args) name##_t name = nullptr;
IL2CPP_FUNCS(IL2CPP_DEF)
#undef IL2CPP_DEF

bool il2cpp_load_api(HMODULE ga, char* missing, size_t len) {
    bool ok = true;
    missing[0] = 0;
#define IL2CPP_LOAD(ret, name, args)                                                                                   \
    name = (name##_t)GetProcAddress(ga, #name);                                                                        \
    if (!name) {                                                                                                       \
        ok = false;                                                                                                    \
        strncat(missing, #name " ", len - strlen(missing) - 1);                                                        \
    }
    IL2CPP_FUNCS(IL2CPP_LOAD)
#undef IL2CPP_LOAD
    return ok;
}

// ---------------------------------------------------------------- Logging
static wchar_t g_logPath[MAX_PATH];
static HMODULE g_self;

static void Log(const char* fmt, ...) {
    FILE* f = _wfopen(g_logPath, L"a");
    if (!f)
        return;
    SYSTEMTIME st;
    GetLocalTime(&st);
    fprintf(f, "[%02d:%02d:%02d] ", st.wHour, st.wMinute, st.wSecond);
    va_list ap;
    va_start(ap, fmt);
    vfprintf(f, fmt, ap);
    va_end(ap);
    fputc('\n', f);
    fclose(f);
}

static std::string Narrow(const std::wstring& w) {
    if (w.empty())
        return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), nullptr, 0, nullptr, nullptr);
    std::string s(n, 0);
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), &s[0], n, nullptr, nullptr);
    return s;
}

// ---------------------------------------------------------------- IL2CPP helpers
static std::wstring StrW(Il2CppString* s) {
    if (!s)
        return L"";
    int32_t n = il2cpp_string_length(s);
    const uint16_t* c = il2cpp_string_chars(s);
    if (!c || n <= 0)
        return L"";
    return std::wstring((const wchar_t*)c, (size_t)n);
}

static std::string ClassName(Il2CppClass* k) {
    if (!k)
        return "?";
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
            if (!kn || strcmp(kn, name) != 0)
                continue;
            const char* ns = il2cpp_class_get_namespace(k);
            if (!nsPrefix || !*nsPrefix)
                return k;
            if (ns && strncmp(ns, nsPrefix, strlen(nsPrefix)) == 0) {
                if (strcmp(ns, nsPrefix) == 0)
                    return k;
                if (!fallback)
                    fallback = k;
            }
        }
    }
    return fallback;
}

static std::string ParamClassName(const MethodInfo* m, uint32_t i) {
    const Il2CppType* t = il2cpp_method_get_param(m, i);
    if (!t)
        return "";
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
                                    std::vector<const char*> paramTypes = {}, bool suffixMatch = false) {
    for (Il2CppClass* c = k; c; c = il2cpp_class_get_parent(c)) {
        void* iter = nullptr;
        while (const MethodInfo* m = il2cpp_class_get_methods(c, &iter)) {
            const char* mn = il2cpp_method_get_name(m);
            if (!mn)
                continue;
            bool nameOk = suffixMatch ? EndsWith(mn, name) : strcmp(mn, name) == 0;
            if (!nameOk)
                continue;
            if (argc >= 0 && (int)il2cpp_method_get_param_count(m) != argc)
                continue;
            bool typesOk = true;
            for (size_t i = 0; i < paramTypes.size(); i++) {
                if (!paramTypes[i])
                    continue;
                if (ParamClassName(m, (uint32_t)i) != paramTypes[i]) {
                    typesOk = false;
                    break;
                }
            }
            if (typesOk)
                return m;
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
            if (!mn || strcmp(mn, name) != 0)
                continue;
            uint32_t pc = il2cpp_method_get_param_count(m);
            if (pc < prefixTypes.size())
                continue;
            bool ok = true;
            for (size_t i = 0; i < prefixTypes.size(); i++)
                if (ParamClassName(m, (uint32_t)i) != prefixTypes[i]) {
                    ok = false;
                    break;
                }
            if (ok && pc < bestCount) {
                best = m;
                bestCount = pc;
            }
        }
        if (best)
            return best;  // most derived class wins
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
    if (!exc)
        return "";
    std::string s = ClassName(il2cpp_object_get_class(exc));
    const MethodInfo* gm = FindMethod(il2cpp_object_get_class(exc), "get_Message", 0);
    if (gm) {
        Il2CppObject* e2 = nullptr;
        Il2CppObject* msg = il2cpp_runtime_invoke(gm, exc, nullptr, &e2);
        if (!e2 && msg)
            s += ": " + Narrow(StrW((Il2CppString*)msg));
    }
    return s;
}

// Invokes a method. Errors (managed exceptions from the game) end up in g_lastError.
static Il2CppObject* Call(const MethodInfo* m, void* obj, std::vector<void*> args, bool* ok = nullptr) {
    if (ok)
        *ok = false;
    if (!m) {
        g_lastError = "method not found";
        return nullptr;
    }
    Il2CppObject* exc = nullptr;
    Il2CppObject* r = il2cpp_runtime_invoke(m, obj, args.empty() ? nullptr : args.data(), &exc);
    if (exc) {
        g_lastError = std::string(il2cpp_method_get_name(m)) + " -> " + ExceptionText(exc);
        Log("Exception: %s", g_lastError.c_str());
        return nullptr;
    }
    if (ok)
        *ok = true;
    return r;
}

// Invokes an instance method by name on the object's runtime class.
static Il2CppObject* CallByName(Il2CppObject* obj, const char* name, std::vector<void*> args = {}, bool* ok = nullptr) {
    if (ok)
        *ok = false;
    if (!obj) {
        g_lastError = std::string(name) + ": object is null";
        return nullptr;
    }
    const MethodInfo* m = FindMethod(il2cpp_object_get_class(obj), name, (int)args.size());
    if (!m) {
        g_lastError = std::string("missing method: ") + name + " on " + ClassName(il2cpp_object_get_class(obj));
        return nullptr;
    }
    return Call(m, obj, args, ok);
}

static int UnboxInt(Il2CppObject* boxed, int def = 0) {
    return boxed ? *(int32_t*)il2cpp_object_unbox(boxed) : def;
}

// Reads an IReadOnlyList / List / ResizableArray / array into a vector.
static std::vector<Il2CppObject*> ListItems(Il2CppObject* list) {
    std::vector<Il2CppObject*> out;
    if (!list)
        return out;
    Il2CppClass* k = il2cpp_object_get_class(list);
    const char* kn = il2cpp_class_get_name(k);
    if (kn && strstr(kn, "[]")) {
        uint32_t n = il2cpp_array_length((Il2CppArray*)list);
        Il2CppObject** data = (Il2CppObject**)((uint8_t*)list + 0x20);
        for (uint32_t i = 0; i < n; i++)
            if (data[i])
                out.push_back(data[i]);
        return out;
    }
    const MethodInfo* cnt = FindMethod(k, "get_Count", 0, {}, true);
    const MethodInfo* itm = FindMethod(k, "get_Item", 1, {}, true);
    if (!cnt || !itm) {
        // Last resort: ToArray()
        const MethodInfo* ta = FindMethod(k, "ToArray", 0);
        if (ta)
            return ListItems(Call(ta, list, {}));
        Log("ListItems: unknown list type %s", ClassName(k).c_str());
        return out;
    }
    int n = UnboxInt(Call(cnt, list, {}));
    for (int i = 0; i < n && i < 100000; i++) {
        int32_t idx = i;
        Il2CppObject* o = Call(itm, list, {&idx});
        if (o)
            out.push_back(o);
    }
    return out;
}

// ---------------------------------------------------------------- Game model
struct Api {
    bool ready = false;
    Il2CppClass* inventory = nullptr;  // Opsive ... Inventory
    Il2CppClass* itemCollection = nullptr;
    Il2CppClass* itemInfo = nullptr;    // struct
    Il2CppClass* itemAmount = nullptr;  // struct
    Il2CppClass* itemDefinition = nullptr;
    Il2CppClass* manager = nullptr;  // InventorySystemManager
    Il2CppClass* unityObject = nullptr;
    Il2CppClass* component = nullptr;
    Il2CppClass* resources = nullptr;
    Il2CppClass* gameObject = nullptr;
} A;

static const char* UIS = "Opsive.UltimateInventorySystem";

static bool InitApi(std::string& err) {
    if (A.ready)
        return true;
    A.inventory = FindClass("Opsive.UltimateInventorySystem.Core.InventoryCollections", "Inventory");
    if (!A.inventory)
        A.inventory = FindClass(UIS, "Inventory");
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
    auto has = [](Il2CppClass* k, const char* n, std::vector<const char*> p) {
        return k && FindMethodPrefix(k, n, p) ? "yes" : "NO";
    };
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
    if (!obj)
        return L"";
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
        bool ok;
        Il2CppObject* r = Call(m, nullptr, {t, &none}, &ok);
        if (ok)
            return ListItems(r);
    }
    if (const MethodInfo* m = FindMethod(A.unityObject, "FindObjectsOfType", 1, {"Type"})) {
        bool ok;
        Il2CppObject* r = Call(m, nullptr, {t}, &ok);
        if (ok)
            return ListItems(r);
    }
    if (const MethodInfo* m = FindMethod(A.unityObject, "FindObjectsOfType", 2, {"Type", "Boolean"})) {
        bool inc = false;
        bool ok;
        Il2CppObject* r = Call(m, nullptr, {t, &inc}, &ok);
        if (ok)
            return ListItems(r);
    }
    // Fallback: all loaded objects, keeping only those active in the scene.
    std::vector<Il2CppObject*> out;
    if (A.resources) {
        if (const MethodInfo* m = FindMethod(A.resources, "FindObjectsOfTypeAll", 1, {"Type"})) {
            for (Il2CppObject* o : ListItems(Call(m, nullptr, {t}))) {
                Il2CppObject* go = CallByName(o, "get_gameObject");
                bool ok;
                Il2CppObject* act = go ? CallByName(go, "get_activeInHierarchy", {}, &ok) : nullptr;
                if (act && *(bool*)il2cpp_object_unbox(act))
                    out.push_back(o);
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
            bool ok;
            Il2CppObject* r = Call(m, nullptr, {t}, &ok);
            if (ok)
                return ListItems(r);
        }
    }
    return FindSceneObjects(A.itemDefinition);
}

// Builds an ItemInfo(item, amount) in the buffer buf.
static bool MakeItemInfo(Il2CppObject* item, int amount, std::vector<uint8_t>& buf) {
    uint32_t align = 0;
    int32_t size = il2cpp_class_value_size(A.itemInfo, &align);
    if (size <= 0 || size > 4096) {
        g_lastError = "unknown ItemInfo size";
        return false;
    }
    buf.assign((size_t)size, 0);
    int32_t amt = amount;
    if (const MethodInfo* c = FindMethodPrefix(A.itemInfo, ".ctor", {"Item", "Int32"})) {
        bool ok;
        CallPrefix(c, buf.data(), {item, &amt}, &ok);
        return ok;
    }
    if (const MethodInfo* c = FindMethodPrefix(A.itemInfo, ".ctor", {"Int32", "Item"})) {
        bool ok;
        CallPrefix(c, buf.data(), {&amt, item}, &ok);
        return ok;
    }
    if (A.itemAmount) {
        int32_t asz = il2cpp_class_value_size(A.itemAmount, &align);
        std::vector<uint8_t> ia((size_t)std::max(asz, 16), 0);
        const MethodInfo* ac = FindMethodPrefix(A.itemAmount, ".ctor", {"Item", "Int32"});
        bool ok = false;
        if (ac)
            CallPrefix(ac, ia.data(), {item, &amt}, &ok);
        else if ((ac = FindMethodPrefix(A.itemAmount, ".ctor", {"Int32", "Item"})))
            CallPrefix(ac, ia.data(), {&amt, item}, &ok);
        if (ok) {
            if (const MethodInfo* c = FindMethodPrefix(A.itemInfo, ".ctor", {"ItemAmount"})) {
                CallPrefix(c, buf.data(), {ia.data()}, &ok);
                return ok;
            }
        }
    }
    g_lastError = "no matching ItemInfo constructor found";
    return false;
}

static int ItemInfoAmount(Il2CppObject* boxedInfo) {
    if (!boxedInfo)
        return 0;
    void* data = il2cpp_object_unbox(boxedInfo);
    const MethodInfo* m = FindMethod(A.itemInfo, "get_Amount", 0);
    return m ? UnboxInt(Call(m, data, {})) : 0;
}

static int StackAmount(Il2CppObject* stack) {
    return UnboxInt(CallByName(stack, "get_Amount"));
}

static std::vector<Il2CppObject*> CollectionStacks(Il2CppObject* coll) {
    return ListItems(CallByName(coll, "GetAllItemStacks"));
}

// ---------------------------------------------------------------- Data for the UI
struct CollEntry {
    Il2CppObject* coll;
    std::wstring label;
    std::wstring inventory;
    std::wstring section;
    int count;
};

struct StackEntry {
    Il2CppObject* stack;
    std::wstring name;
    std::wstring id;
    int amount;
    float dur = -1, maxDur = 0;
};

struct DefEntry {
    Il2CppObject* def;
    std::wstring name;
    std::wstring id;
};

static std::vector<CollEntry> g_colls;
static std::vector<StackEntry> g_stacks;
static std::vector<DefEntry> g_defs;

static std::wstring W(const std::string& s) {
    if (s.empty())
        return L"";
    int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), nullptr, 0);
    std::wstring w(n, 0);
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), &w[0], n);
    return w;
}

static bool StillInGame(Il2CppObject* coll) {
    // Checks that the collection still belongs to an active inventory (guards against stale pointers).
    for (Il2CppObject* inv : FindSceneObjects(A.inventory))
        for (Il2CppObject* c : ListItems(CallByName(inv, "get_ItemCollectionsReadOnly")))
            if (c == coll)
                return true;
    return false;
}

static bool StackInColl(Il2CppObject* coll, Il2CppObject* stack) {
    for (Il2CppObject* s : CollectionStacks(coll))
        if (s == stack)
            return true;
    return false;
}

// ---------------------------------------------------------------- Networked inventory functions
// Survival Machine synchronizes inventories via Photon Fusion. The standard functions
// (AddItem/RemoveItem) were replaced by the game with "...Networked" variants that
// distribute the change to all players. Those are used for shared/remote inventories.

static int CollAmountOfDef(Il2CppObject* coll, Il2CppObject* def) {
    const MethodInfo* m =
        FindMethodPrefix(il2cpp_object_get_class(coll), "GetItemAmount", {"ItemDefinition", "Boolean", "Boolean"});
    if (!m)
        return -1;
    bool f1 = false, f2 = false;
    bool ok;
    Il2CppObject* r = Call(m, coll, {def, &f1, &f2}, &ok);
    return ok ? UnboxInt(r) : -1;
}

static bool IsUniqueDef(Il2CppObject* def) {
    bool ok;
    Il2CppObject* r = CallByName(def, "get_IsUnique", {}, &ok);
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
    if (!m) {
        g_lastError = "CreateItem not found";
        return nullptr;
    }
    bool ok;
    return CallPrefix(m, nullptr, {def}, &ok);
}

static bool LocalAdd(Il2CppObject* coll, Il2CppObject* item, int amount) {
    const MethodInfo* m = FindMethodPrefix(il2cpp_object_get_class(coll), "AddItemLocally", {"Item", "Int32"});
    if (!m) {
        g_lastError = "AddItemLocally(Item, Int32) not found";
        return false;
    }
    int32_t a = amount;
    bool ok;
    Call(m, coll, {item, &a}, &ok);
    return ok;
}

// Increases the amount of an existing item. Returns the amount actually added.
static int NetAddItem(Il2CppObject* coll, Il2CppObject* item, int amount) {
    Il2CppObject* def = CallByName(item, "get_ItemDefinition");
    int before = def ? CollAmountOfDef(coll, def) : -1;
    Il2CppClass* k = il2cpp_object_get_class(coll);
    bool ok = false;
    if (IsLocalColl(coll))
        ok = LocalAdd(coll, item, amount);
    else if (const MethodInfo* m = FindMethodPrefix(k, "AddItemNetworked", {"Item", "Int32"})) {
        int32_t a = amount;
        Call(m, coll, {item, &a}, &ok);
    } else {
        g_lastError = "AddItemNetworked(Item, Int32) not found";
        return 0;
    }
    if (!ok)
        return 0;
    int after = def ? CollAmountOfDef(coll, def) : -1;
    return (before >= 0 && after >= 0) ? after - before : amount;
}

static int NetRemoveItem(Il2CppObject* coll, Il2CppObject* item, int amount) {
    Il2CppClass* k = il2cpp_object_get_class(coll);
    const char* fn = IsLocalColl(coll) ? "RemoveItemLocally" : "RemoveItemNetworked";
    const MethodInfo* m = FindMethodPrefix(k, fn, {"Item", "Int32"});
    if (!m) {
        g_lastError = std::string(fn) + "(Item, Int32) not found";
        return 0;
    }
    int32_t a = amount;
    bool ok;
    Il2CppObject* r = Call(m, coll, {item, &a}, &ok);
    return ok ? ItemInfoAmount(r) : 0;
}

static float DefaultDurability(Il2CppObject* def) {
    Il2CppObject* defItem = CallByName(def, "get_DefaultItem");
    const MethodInfo* gd = defItem ? FindMethodPrefix(A.inventory, "GetDurability", {"Item"}) : nullptr;
    if (gd) {
        bool ok;
        Il2CppObject* r = Call(gd, nullptr, {defItem}, &ok);
        if (ok && r) {
            float f = *(float*)il2cpp_object_unbox(r);
            if (f > 0)
                return f;
        }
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
            if (!item || !LocalAdd(coll, item, unique ? 1 : amount))
                break;
        }
        int after = CollAmountOfDef(coll, def);
        return (before >= 0 && after >= 0) ? std::max(0, after - before) : 0;
    }
    if (!IsUniqueDef(def)) {
        if (const MethodInfo* m = FindMethodPrefix(k, "AddItemNetworked", {"ItemDefinition", "Int32"})) {
            int32_t a = amount;
            bool ok;
            Call(m, coll, {def, &a}, &ok);
            int after = CollAmountOfDef(coll, def);
            if (ok && before >= 0 && after > before)
                return after - before;
        }
        if (const MethodInfo* m =
                FindMethodPrefix(k, "CreateNewStackItemNetworked", {"ItemDefinition", "Int32", "Boolean"})) {
            int32_t a = amount;
            bool notify = true, ok;
            Call(m, coll, {def, &a, &notify}, &ok);
            int after = CollAmountOfDef(coll, def);
            if (ok && before >= 0)
                return std::max(0, after - before);
        }
        if (g_lastError.empty())
            g_lastError = "rejected by the game (storage full?)";
        return 0;
    }
    // Create unique items (tools, weapons ...) one by one.
    const MethodInfo* m = FindMethodPrefix(k, "CreateNewUniqueItemNetworked", {"ItemDefinition", "Single", "Boolean"});
    if (!m) {
        g_lastError = "CreateNewUniqueItemNetworked not found";
        return 0;
    }
    float dur = DefaultDurability(def);
    int n = std::min(amount, 200);
    for (int i = 0; i < n; i++) {
        bool notify = (i == n - 1), ok;
        Call(m, coll, {def, &dur, &notify}, &ok);
        if (!ok)
            break;
    }
    int after = CollAmountOfDef(coll, def);
    return (before >= 0 && after >= 0) ? after - before : n;
}

static bool BoolCall(Il2CppObject* obj, const char* m);

static std::string Lower8(std::string s) {
    for (auto& c : s)
        c = (char)tolower((unsigned char)c);
    return s;
}

static float GetDur(Il2CppObject* item);
static float MaxDurFor(Il2CppObject* item, Il2CppObject* def);

// ---------------------------------------------------------------- Display names
// The game translates item names via Unity Localization (LocalizeItemView). We read
// the same settings (attribute name, key format, table) from one of the game's item views
// and query the translation the same way. If that fails, the ID is made readable instead.
struct LocInfo {
    bool tried = false, ok = false;
    std::vector<uint8_t> tableRef;  // TableReference (struct)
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
    if (L.tried)
        return;
    L.tried = true;
    Il2CppClass* liv = FindClass("Opsive.UltimateInventorySystem.Integrations.UnityLocalization", "LocalizeItemView");
    L.entryRefClass = FindClass("UnityEngine.Localization.Tables", "TableEntryReference");
    L.locStringClass = FindClass("UnityEngine.Localization", "LocalizedString");
    if (!liv || !L.entryRefClass || !L.locStringClass || !A.resources) {
        Log("Localization: classes missing");
        return;
    }
    L.entryFromString = FindMethodPrefix(L.entryRefClass, "op_Implicit", {"String"});
    L.lsCtor = FindMethodPrefix(L.locStringClass, ".ctor", {"TableReference", "TableEntryReference"});
    L.lsGet = FindMethod(L.locStringClass, "GetLocalizedString", 0);
    if (!L.entryFromString || !L.lsCtor || !L.lsGet) {
        Log("Localization: methods missing");
        return;
    }
    const MethodInfo* fa = FindMethod(A.resources, "FindObjectsOfTypeAll", 1, {"Type"});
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
        L.tableRef.assign((uint8_t*)il2cpp_object_unbox(tr), (uint8_t*)il2cpp_object_unbox(tr) + sz);
        L.attrName = StrW((Il2CppString*)CallByName(o, "get_AttributeName"));
        L.keyFormat = StrW((Il2CppString*)CallByName(o, "get_KeyFormat"));
        L.underscores = BoolCall(o, "get_ReplaceWhiteSpaceWithUnderscores");
        const MethodInfo* gtn = FindMethod(il2cpp_object_get_class(tr), "get_TableCollectionName", 0);
        Il2CppObject* tname =
            gtn ? Call(gtn, il2cpp_object_unbox(tr), {}) : nullptr;  // struct: call with the unboxed pointer
        Log("Localization: table=\"%s\" attribute=\"%s\" format=\"%s\" underscores=%d",
            Narrow(StrW((Il2CppString*)tname)).c_str(), Narrow(L.attrName).c_str(), Narrow(L.keyFormat).c_str(),
            (int)L.underscores);
        L.ok = true;
        break;
    }
    if (!L.ok)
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
    if (L.logged++ < 1) {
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

// Language of the names: 0 = as in game, 1 = German, 2 = English
static int g_lang = 0;
static Il2CppObject* g_localeOverride = nullptr;
static bool g_localeLogged = false;

static Il2CppObject* FindLocale(const char* prefix) {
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

static std::wstring Translate(Il2CppObject* def, const std::wstring& id) {
    InitLocalization();
    if (!L.ok)
        return L"";
    std::wstring value = L.attrName.empty() ? id : AttributeValue(def, L.attrName);
    if (value.empty())
        value = id;
    std::wstring key = L.keyFormat;
    size_t p = key.find(L"{0}");
    if (key.empty())
        key = value;
    else if (p != std::wstring::npos)
        key.replace(p, 3, value);
    if (L.underscores)
        for (auto& ch : key)
            if (ch == L' ')
                ch = L'_';
    bool ok;
    Il2CppObject* entry = Call(L.entryFromString, nullptr, {il2cpp_string_new(Narrow(key).c_str())}, &ok);
    if (!ok || !entry) {
        if (++L.fails > 15 && L.hits == 0)
            L.ok = false;
        return L"";
    }
    Il2CppObject* ls = il2cpp_object_new(L.locStringClass);
    std::vector<uint8_t> tr = L.tableRef;
    Call(L.lsCtor, ls, {tr.data(), il2cpp_object_unbox(entry)}, &ok);
    if (!ok) {
        if (++L.fails > 15 && L.hits == 0)
            L.ok = false;
        return L"";
    }
    if (g_lang != 0 && g_localeOverride)
        if (const MethodInfo* so = FindMethodPrefix(L.locStringClass, "set_LocaleOverride", {"Locale"}))
            Call(so, ls, {g_localeOverride});
    Il2CppObject* s = Call(L.lsGet, ls, {}, &ok);
    std::wstring res = ok ? StrW((Il2CppString*)s) : L"";
    if (!ok && ++L.fails > 15 && L.hits == 0) {
        L.ok = false;
        Log("Localization disabled (only errors)");
    }
    if (res.rfind(L"No translation found", 0) == 0 || res == key)
        res.clear();
    if (!res.empty())
        L.hits++;
    if (L.logged < 4 && !res.empty()) {
        L.logged++;
        Log("Localization: %s -> %s", Narrow(key).c_str(), Narrow(res).c_str());
    }
    return res;
}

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

// ---------------------------------------------------------------- Translation via string tables
// No item view with a localization setup exists while playing, so we read Unity Localization's
// loaded StringTables directly: for the wanted language, every entry is indexed by a normalized
// key (lowercase letters and digits only) and item IDs are looked up with the same normalization.
static std::unordered_map<std::wstring, std::wstring> g_tableNames;  // normalized key -> text (all tables)
static std::unordered_map<std::wstring, std::wstring> g_itemNames;   // same, item definition tables only
static std::string g_tableLocale;                                    // locale the map was built for
static bool g_tablesTried = false;

static std::wstring NormKey(const std::wstring& s) {
    std::wstring o;
    for (wchar_t c : s)
        if (iswalnum(c))
            o += (wchar_t)towlower(c);
    return o;
}

static std::string LocaleCode(Il2CppObject* identBoxed) {
    if (!identBoxed)
        return "";
    const MethodInfo* gc = FindMethod(il2cpp_object_get_class(identBoxed), "get_Code", 0);
    return gc ? Narrow(StrW((Il2CppString*)Call(gc, il2cpp_object_unbox(identBoxed), {}))) : "";
}

// Locale code the game currently uses (e.g. "de" or "en").
static std::string GameLocaleCode() {
    Il2CppClass* lsc = FindClass("UnityEngine.Localization.Settings", "LocalizationSettings");
    const MethodInfo* gs = lsc ? FindMethod(lsc, "get_SelectedLocale", 0) : nullptr;
    bool ok;
    Il2CppObject* loc = gs ? Call(gs, nullptr, {}, &ok) : nullptr;
    return loc ? Lower8(LocaleCode(CallByName(loc, "get_Identifier", {}, &ok))) : "";
}

static void BuildTableNames(const std::string& wanted) {
    g_tableNames.clear();
    g_itemNames.clear();
    g_tableLocale = wanted;
    Il2CppClass* st = FindClass("UnityEngine.Localization.Tables", "StringTable");
    const MethodInfo* fa = A.resources ? FindMethod(A.resources, "FindObjectsOfTypeAll", 1, {"Type"}) : nullptr;
    if (!st || !fa) {
        Log("Tables: StringTable class or FindObjectsOfTypeAll missing");
        return;
    }
    bool ok;
    auto tables = ListItems(Call(fa, nullptr, {TypeObject(st)}, &ok));
    bool logTables = !g_tablesTried;
    g_tablesTried = true;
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
            g_tableNames.emplace(nk, text);
            if (tname.find("ItemDefinition") != std::string::npos)
                g_itemNames.emplace(nk, text);
        }
    }
    Log("Tables: %zu texts indexed for locale \"%s\"", g_tableNames.size(), wanted.c_str());
}

static int g_tableHitsLogged = 0;

static std::wstring TableName(const std::wstring& id) {
    std::string wanted = g_lang == 1 ? "de" : g_lang == 2 ? "en" : GameLocaleCode();
    if (!g_tablesTried || wanted != g_tableLocale)
        BuildTableNames(wanted);
    if (g_tableNames.empty())
        return L"";
    std::wstring n = NormKey(id);
    const std::wstring cands[] = {n, n + L"name", n + L"title", L"item" + n, L"itemname" + n, n + L"itemname"};
    // 1) exact key in the item definition table
    for (const std::wstring& k : cands) {
        auto it = g_itemNames.find(k);
        if (it != g_itemNames.end())
            return it->second;
    }
    // 2) fuzzy: an item table key that starts or ends with the ID (shortest wins, no descriptions)
    const std::wstring* best = nullptr;
    size_t bestLen = (size_t)-1;
    if (n.size() >= 4)
        for (auto& kv : g_itemNames) {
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
        if (g_tableHitsLogged++ < 5)
            Log("Tables (fuzzy): %s -> %s", Narrow(id).c_str(), Narrow(*best).c_str());
        return *best;
    }
    // 3) exact key in any other table
    for (const std::wstring& k : cands) {
        auto it = g_tableNames.find(k);
        if (it != g_tableNames.end())
            return it->second;
    }
    return L"";
}

static std::unordered_map<Il2CppObject*, std::wstring> g_nameCache;

static std::wstring DisplayName(Il2CppObject* def) {
    if (!def)
        return L"";
    auto it = g_nameCache.find(def);
    if (it != g_nameCache.end())
        return it->second;
    std::wstring id = UnityName(def);
    std::wstring res = TableName(id);
    if (res.empty())
        res = Translate(def, id);
    if (res.empty())
        res = Prettify(id);
    g_nameCache[def] = res;
    return res;
}

static void ItemNames(Il2CppObject* item, std::wstring& name, std::wstring& id) {
    Il2CppObject* def = CallByName(item, "get_ItemDefinition");
    id = UnityName(def);
    name = DisplayName(def);
    if (id.empty())
        id = T(L"(unknown)");
}

// Reads a reference field of an object by name.
static Il2CppObject* FieldObj(Il2CppObject* obj, const char* name) {
    if (!obj)
        return nullptr;
    for (Il2CppClass* k = il2cpp_object_get_class(obj); k; k = il2cpp_class_get_parent(k)) {
        void* f = il2cpp_class_get_field_from_name(k, name);
        if (f)
            return *(Il2CppObject**)((uint8_t*)obj + il2cpp_field_get_offset(f));
    }
    return nullptr;
}

static bool BoolCall(Il2CppObject* obj, const char* m) {
    bool ok;
    Il2CppObject* r = CallByName(obj, m, {}, &ok);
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
                if (!roles.count(inv))
                    roles[inv] = {4, T(L"Storage")};
    }
    return roles;
}

// The MT_* functions below run on the game's main thread.
static std::wstring MT_LoadInventories(bool quiet = false) {
    std::string err;
    if (!InitApi(err))
        return W(err);
    g_colls.clear();
    {
        std::string code = g_lang == 1 ? "de" : g_lang == 2 ? "en" : GameLocaleCode();
        g_uiDe = code.rfind("de", 0) == 0;
    }
    auto roles = CollectRoles();
    g_localInvs.clear();
    for (auto& r : roles)
        if (r.second.first <= 1)
            g_localInvs.insert(r.first);

    struct Tmp {
        int prio;
        CollEntry e;
    };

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
            std::wstring label = prefix + owner + L"  \u203A  " + (cname.empty() ? T(L"(no name)") : cname) + L"  (" +
                                 std::to_wstring(n) + L")";
            std::wstring shown = it != roles.end() ? L"\u2605 " + it->second.second + L" \u00B7 " + owner : owner;
            tmp.push_back({prio, {c, label, shown, cname.empty() ? T(L"(no name)") : cname, (int)n}});
        }
    }
    std::sort(tmp.begin(), tmp.end(),
              [](const Tmp& a, const Tmp& b) { return a.prio != b.prio ? a.prio < b.prio : a.e.label < b.e.label; });
    for (auto& t : tmp)
        g_colls.push_back(t.e);
    if (g_defs.empty()) {
        // Every definition exists twice (registered + uninitialized copy).
        // We use the version registered with the InventorySystemManager.
        const MethodInfo* byId = A.manager ? FindMethodPrefix(A.manager, "GetItemDefinition", {"UInt32"}) : nullptr;
        std::unordered_map<uint32_t, Il2CppObject*> seen;
        for (Il2CppObject* d : FindAllDefinitions()) {
            bool ok;
            Il2CppObject* idb = CallByName(d, "get_ID", {}, &ok);
            if (!ok || !idb)
                continue;
            uint32_t idv = *(uint32_t*)il2cpp_object_unbox(idb);
            if (seen.count(idv))
                continue;
            Il2CppObject* reg = nullptr;
            if (byId) {
                uint32_t v = idv;
                reg = Call(byId, nullptr, {&v}, &ok);
                if (!ok)
                    reg = nullptr;
            }
            if (!reg) {
                if (!BoolCall(d, "get_IsInitialized"))
                    continue;
                reg = d;
            }
            seen[idv] = reg;
        }
        for (auto& kv : seen) {
            std::wstring id = UnityName(kv.second);
            if (!id.empty())
                g_defs.push_back({kv.second, DisplayName(kv.second), id});
        }
        std::sort(g_defs.begin(), g_defs.end(), [](const DefEntry& a, const DefEntry& b) {
            const std::wstring& x = a.name.empty() ? a.id : a.name;
            const std::wstring& y = b.name.empty() ? b.id : b.name;
            return _wcsicmp(x.c_str(), y.c_str()) < 0;
        });
    }
    if (!quiet)
        Log("%zu collections (%zu with role), %zu item definitions", g_colls.size(), roles.size(), g_defs.size());
    if (g_colls.empty())
        return T(L"No inventories found. Load a save first, then click \u201CRefresh\u201D.");
    return std::to_wstring(g_colls.size()) + T(L" inventories/storages and ") + std::to_wstring(g_defs.size()) +
           T(L" item types found. \u2605 = players and storage.");
}

static std::wstring MT_SetLanguage(int lang) {
    g_lang = lang;
    g_localeOverride = lang == 1 ? FindLocale("de") : lang == 2 ? FindLocale("en") : nullptr;
    g_nameCache.clear();
    g_defs.clear();
    g_tableLocale = "\x01";  // force rebuilding the name table
    std::wstring r = MT_LoadInventories();
    if (g_tableNames.empty() && !L.ok)
        return T(
            L"No texts found for this language (it may not be loaded in the game). Names are derived from the ID.");
    return r;
}

static std::wstring MT_LoadStacks(Il2CppObject* coll) {
    g_stacks.clear();
    if (!StillInGame(coll))
        return T(L"This inventory no longer exists. Please click \u201CRefresh\u201D.");
    for (Il2CppObject* s : CollectionStacks(coll)) {
        Il2CppObject* item = CallByName(s, "get_Item");
        if (!item)
            continue;
        StackEntry e{s, L"", L"", StackAmount(s)};
        ItemNames(item, e.name, e.id);
        Il2CppObject* def = CallByName(item, "get_ItemDefinition");
        if (def && IsUniqueDef(def)) {
            e.dur = GetDur(item);
            e.maxDur = MaxDurFor(item, def);
        }
        g_stacks.push_back(e);
    }
    std::sort(g_stacks.begin(), g_stacks.end(), [](const StackEntry& a, const StackEntry& b) {
        const std::wstring& x = a.name.empty() ? a.id : a.name;
        const std::wstring& y = b.name.empty() ? b.id : b.name;
        return _wcsicmp(x.c_str(), y.c_str()) < 0;
    });
    return std::to_wstring(g_stacks.size()) + T(L" entries.");
}

static std::wstring MT_SetAmount(Il2CppObject* coll, Il2CppObject* stack, int target) {
    g_lastError.clear();
    if (!StillInGame(coll) || !StackInColl(coll, stack))
        return T(L"Entry no longer exists. The list was reloaded.");
    Il2CppObject* item = CallByName(stack, "get_Item");
    int cur = StackAmount(stack);
    if (target == cur)
        return T(L"Amount unchanged.");
    if (target > cur) {
        int want = target - cur;
        Il2CppObject* def = CallByName(item, "get_ItemDefinition");
        int added = (def && IsUniqueDef(def)) ? NetAddNew(coll, def, want) : NetAddItem(coll, item, want);
        if (added <= 0)
            return T(L"Adding failed: ") +
                   W(g_lastError.empty() ? "rejected by the game (storage full or stack limit?)" : g_lastError);
        return std::to_wstring(added) + T(L" added") + (added < want ? T(L" (limit reached).") : L".");
    }
    int removed = NetRemoveItem(coll, item, cur - target);
    if (removed <= 0)
        return T(L"Removing failed: ") + W(g_lastError.empty() ? "rejected by the game" : g_lastError);
    return std::to_wstring(removed) + T(L" removed.");
}

static std::wstring MT_Delete(Il2CppObject* coll, Il2CppObject* stack) {
    g_lastError.clear();
    if (!StillInGame(coll) || !StackInColl(coll, stack))
        return T(L"Entry no longer exists. The list was reloaded.");
    Il2CppObject* item = CallByName(stack, "get_Item");
    int removed = NetRemoveItem(coll, item, StackAmount(stack));
    if (removed <= 0)
        return T(L"Deleting failed: ") + W(g_lastError.empty() ? "rejected by the game" : g_lastError);
    return T(L"Deleted (") + std::to_wstring(removed) + L").";
}

// ---------------------------------------------------------------- Durability / repair
// The game stores the condition of unique items as "Durability" (Inventory.Get/SetDurability).
static float GetDur(Il2CppObject* item) {
    const MethodInfo* m = FindMethodPrefix(A.inventory, "GetDurability", {"Item"});
    if (!m)
        return -1;
    bool ok;
    Il2CppObject* r = Call(m, nullptr, {item}, &ok);
    return (ok && r) ? *(float*)il2cpp_object_unbox(r) : -1;
}

// Maximum durability: every item has its own maximum (e.g. 300). We look for
// 1) an attribute like "MaxDurability" on the item or its definition,
// 2) otherwise the durability of a fresh instance (the definition's default item).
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

static float MaxDurFor(Il2CppObject* item, Il2CppObject* def) {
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
    if (const MethodInfo* m = FindMethodPrefix(A.inventory, "SetDurability", {"Item", "Single"})) {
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

static void NotifyCollChanged(Il2CppObject* coll) {
    if (const MethodInfo* m = FindMethod(il2cpp_object_get_class(coll), "CallOnItemCollectionUpdate", 0))
        Call(m, coll, {});
}

static std::wstring MT_Repair(Il2CppObject* coll, Il2CppObject* stack) {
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

// ---------------------------------------------------------------- Machine repair
// Every machine part, wall and weak point is a "Structure" with its own Health component.
// Structure.Repair(useMaterials=false) is the game's own repair (networked, like the repair tool).
// World objects of type "Repair" (broken bridges etc. that belong to quests) are skipped.
static float HealthVal(Il2CppObject* health, const char* getter) {
    bool ok;
    Il2CppObject* r = health ? CallByName(health, getter, {}, &ok) : nullptr;
    return r ? *(float*)il2cpp_object_unbox(r) : -1;
}

static std::wstring MT_RepairMachine() {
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

// ---------------------------------------------------------------- Kill all zombies
// Damage is applied through Health.Damage(amount, attacker) with the local player's NetworkObject
// as attacker, so the game credits the kill to the player (kill counters, loot, quests).
static Il2CppObject* LocalPlayerNetworkObject() {
    Il2CppClass* spd = FindClass("", "SavePlayerData");
    if (!spd)
        return nullptr;
    Il2CppClass* noClass = FindClass("Fusion", "NetworkObject");
    for (Il2CppObject* p : FindSceneObjects(spd)) {
        if (!BoolCall(p, "get_HasInputAuthority"))
            continue;
        bool ok;
        // Fusion exposes the owning NetworkObject as property or field depending on the version.
        if (Il2CppObject* no = CallByName(p, "get_Object", {}, &ok))
            return no;
        if (Il2CppObject* no = FieldObj(p, "Object"))
            return no;
        // Last resort: the NetworkObject component on the player's GameObject.
        Il2CppObject* go = CallByName(p, "get_gameObject");
        if (go && noClass && A.gameObject)
            if (const MethodInfo* gc = FindMethodPrefix(A.gameObject, "GetComponent", {"Type"}))
                if (il2cpp_method_get_param_count(gc) == 1)
                    if (Il2CppObject* no = Call(gc, go, {TypeObject(noClass)}, &ok))
                        return no;
    }
    return nullptr;
}

enum { HIT_HEADSHOT = 11 };  // value of SFXUse in the game, the type of a hit

static std::wstring MT_KillAllZombies(bool headshots) {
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

// Returns all collections containing an item of this definition.
static std::vector<std::pair<Il2CppObject*, int>> g_found;

static std::wstring MT_Find(Il2CppObject* def) {
    g_found.clear();
    int total = 0;
    for (auto& c : g_colls) {
        int n = CollAmountOfDef(c.coll, def);
        if (n > 0) {
            g_found.push_back({c.coll, n});
            total += n;
        }
    }
    if (g_found.empty())
        return L"\u201C" + DisplayName(def) + T(L"\u201D is not in any loaded inventory.");
    return L"\u201C" + DisplayName(def) + T(L"\u201D found: ") + std::to_wstring(total) + T(L" pieces in ") +
           std::to_wstring(g_found.size()) +
           T(L" inventories (left list filtered, \u201CRefresh\u201D clears the filter).");
}

static std::wstring MT_AddNew(Il2CppObject* coll, Il2CppObject* def, int amount) {
    g_lastError.clear();
    if (!StillInGame(coll))
        return T(L"This inventory no longer exists. Please click \u201CRefresh\u201D.");
    int added = NetAddNew(coll, def, amount);
    if (added <= 0)
        return T(L"Adding failed: ") +
               W(g_lastError.empty() ? "rejected by the game (storage full or item not allowed here?)" : g_lastError);
    return std::to_wstring(added) + L" \u00D7 " + UnityName(def) + T(L" added") +
           (added < amount ? T(L" (limit reached).") : L".");
}

// ---------------------------------------------------------------- Diagnostics
// Writes the structure and state of relevant game classes to SMTrainer-Diagnostics.txt,
// so that missing features can be implemented against the real signatures.
// Read-only, changes nothing.
static FILE* g_diag;

static void D(const char* fmt, ...) {
    if (!g_diag)
        return;
    va_list ap;
    va_start(ap, fmt);
    vfprintf(g_diag, fmt, ap);
    va_end(ap);
    fputc('\n', g_diag);
    fflush(g_diag);  // write immediately so a crash shows where it happened
}

static std::string TypeName(const Il2CppType* t) {
    if (!t)
        return "?";
    char* n = il2cpp_type_get_name(t);
    return n ? n : "?";
}

static bool NameHasAny(const char* n, std::initializer_list<const char*> keys) {
    for (const char* k : keys)
        if (strstr(n, k))
            return true;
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
            if (i)
                sig += ", ";
            const char* pn = il2cpp_method_get_param_name(m, i);
            sig += TypeName(il2cpp_method_get_param(m, i)) + " " + (pn ? pn : "");
        }
        D("  method %s%s%s %s(%s)", (fl & 0x10) ? "static " : "", (fl & 0x40) ? "virtual " : "",
          TypeName(il2cpp_method_get_return_type(m)).c_str(), il2cpp_method_get_name(m), sig.c_str());
    }
}

static int CountStacks(Il2CppObject* coll) {
    return (int)CollectionStacks(coll).size();
}

// Prints the instance fields of an object with their current values.
// Only real object references are followed (no raw pointers, no structs).
static void DumpFields(Il2CppObject* obj, const char* indent) {
    for (Il2CppClass* k = il2cpp_object_get_class(obj); k; k = il2cpp_class_get_parent(k)) {
        const char* kn = il2cpp_class_get_name(k);
        if (!kn || !strcmp(kn, "Object") || !strcmp(kn, "MonoBehaviour") || !strcmp(kn, "Behaviour") ||
            !strcmp(kn, "Component") || !strcmp(kn, "ScriptableObject") || !strcmp(kn, "NetworkBehaviour") ||
            !strcmp(kn, "SimulationBehaviour"))
            break;
        void* it = nullptr;
        while (void* f = il2cpp_class_get_fields(k, &it)) {
            if (il2cpp_field_get_flags(f) & 0x10)
                continue;
            const Il2CppType* t = il2cpp_field_get_type(f);
            int tt = il2cpp_type_get_type(t);
            uint8_t* addr = (uint8_t*)obj + il2cpp_field_get_offset(f);
            std::string tn = TypeName(t);
            const char* fn = il2cpp_field_get_name(f);
            Il2CppClass* fk = il2cpp_class_from_type(t);
            bool isRef = tt == 0x12 || tt == 0x0e || tt == 0x1d || tt == 0x14 || tt == 0x1c ||
                         (tt == 0x15 && fk && !il2cpp_class_is_valuetype(fk));
            if (tt == 0x08) {
                D("%s%s %s = %d", indent, tn.c_str(), fn, *(int32_t*)addr);
                continue;
            }
            if (tt == 0x09) {
                D("%s%s %s = %u", indent, tn.c_str(), fn, *(uint32_t*)addr);
                continue;
            }
            if (tt == 0x02) {
                D("%s%s %s = %s", indent, tn.c_str(), fn, *(bool*)addr ? "true" : "false");
                continue;
            }
            if (tt == 0x0c) {
                D("%s%s %s = %g", indent, tn.c_str(), fn, *(float*)addr);
                continue;
            }
            if (!isRef) {
                D("%s%s %s (not read)", indent, tn.c_str(), fn);
                continue;
            }
            Il2CppObject* v = *(Il2CppObject**)addr;
            if (!v) {
                D("%s%s %s = null", indent, tn.c_str(), fn);
                continue;
            }
            Il2CppClass* vk = il2cpp_object_get_class(v);
            std::string extra;
            if (tt == 0x0e)
                extra = " = \"" + Narrow(StrW((Il2CppString*)v)) + "\"";
            else if (A.itemCollection && il2cpp_class_is_assignable_from(A.itemCollection, vk))
                extra = " -> ItemCollection \"" + Narrow(StrW((Il2CppString*)CallByName(v, "get_Name"))) + "\" with " +
                        std::to_string(CountStacks(v)) + " stacks";
            D("%s%s %s = <%s>%s", indent, tn.c_str(), fn, ClassName(vk).c_str(), extra.c_str());
        }
    }
}

static std::wstring MT_Diagnose() {
    std::string err;
    if (!InitApi(err))
        return W(err);
    wchar_t path[MAX_PATH];
    wcscpy(path, g_logPath);
    wchar_t* slash = wcsrchr(path, L'\\');
    wcscpy(slash ? slash + 1 : path, L"SMTrainer-Diagnostics.txt");
    g_diag = _wfopen(path, L"w");
    if (!g_diag)
        return T(L"Could not write the diagnostics file.");

    D("\n=== Runtime: machine and enemies ===");
    for (const char* cn : {"WeakPoint", "StructureHealth", "Structure", "WeakPointSystem", "EnemyController",
                           "NetworkHealth", "VehicleHealth", "MachineHealth"}) {
        Il2CppClass* k = FindClass("", cn);
        if (!k) {
            D("\nCLASS %s: not present", cn);
            continue;
        }
        auto objs = FindSceneObjects(k);
        D("\nCLASS %s: %zu active objects", ClassName(k).c_str(), objs.size());
        int shown = 0;
        for (Il2CppObject* o : objs) {
            if (shown++ >= 2)
                break;
            Il2CppObject* go = CallByName(o, "get_gameObject");
            D("  EXAMPLE on GameObject \"%s\" (%s)", Narrow(UnityName(go)).c_str(),
              ClassName(il2cpp_object_get_class(o)).c_str());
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
        if (!iname)
            continue;
        bool game = strstr(iname, "Assembly-CSharp") != nullptr;
        bool uis = strstr(iname, "UltimateInventorySystem") != nullptr;
        bool ucc = strstr(iname, "Opsive.UltimateCharacterController.dll") != nullptr;
        if (!game && !uis && !ucc)
            continue;
        if (ucc) {  // only health/damage classes from the character controller
            size_t n2 = il2cpp_image_get_class_count(img);
            D("\n##### %s", iname);
            for (size_t i = 0; i < n2; i++) {
                Il2CppClass* k = il2cpp_image_get_class(img, i);
                const char* kn = il2cpp_class_get_name(k);
                if (!kn || kn[0] == '<' || strchr(kn, '`') || il2cpp_class_is_generic(k))
                    continue;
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
            if (!kn || kn[0] == '<' || strchr(kn, '`'))
                continue;  // never touch generic type definitions (crash risk)
            bool want =
                game && NameHasAny(kn, {"Repair", "WeakPoint", "StructureHealth", "Structure", "EnemyController",
                                        "Zombie", "NetworkHealth", "Damage", "Kill", "Death", "EnemySpawner",
                                        "WaveManager", "Achievement", "PlayerStat", "Statistic", "Vehicle"});
            if (uis)
                want = want && NameHasAny(kn, {"Inventory", "ItemCollection", "ItemStack", "ItemDefinition", "Localiz",
                                               "InventorySystemManager"});
            if (!strcmp(kn, "InventorySystemManager"))
                want = true;
            // Nested classes inside generic definitions are generic too: skip them.
            bool generic = false;
            for (Il2CppClass* o = k; o && !generic; o = il2cpp_class_get_declaring_type(o))
                generic = il2cpp_class_is_generic(o) || strchr(il2cpp_class_get_name(o), '`');
            if (want && !generic)
                DumpClass(k);
        }
    }

    fclose(g_diag);
    g_diag = nullptr;
    Log("Diagnostics written");
    return T(L"Diagnostics saved: SMTrainer-Diagnostics.txt (next to SMTrainerCore.dll).");
}

// ---------------------------------------------------------------- Player and world options
// All options work at runtime only: nothing is written to the save, and MT_ExtrasOff() puts everything back.
enum {
    O_GOD,
    O_INVISIBLE,
    O_NOWEAR,
    O_INSTANT,
    O_STAMINA,
    O_HEADSHOT,
    O_JUMP,
    O_JUMPS,
    O_SPEED,
    O_GLIDE,
    O_DEAL,
    O_TAKE,
    O_RELOAD,
    O_MACHINE,
    O_WEAR,
    O_GEAR1,
    O_GEAR2,
    O_GEAR3,
    O_TIME,
    O_CALM,
    O_WEATHER,
    O_FUEL,
    O_HEAT,
    OPTIONS
};

static const double kOff[OPTIONS] = {
    0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 1, 100, 1, 0, 0, 1, 1, 1, 0, 0, 0, 100, 1,
};

struct Extras {
    double v[OPTIONS];

    bool On(int o) const { return v[o] != kOff[o]; }

    bool guest = false;
};

static void* FieldPtr(Il2CppObject* obj, const char* name) {
    for (Il2CppClass* k = obj ? il2cpp_object_get_class(obj) : nullptr; k; k = il2cpp_class_get_parent(k))
        if (void* f = il2cpp_class_get_field_from_name(k, name))
            return (uint8_t*)obj + il2cpp_field_get_offset(f);
    return nullptr;
}

static bool IsKind(Il2CppObject* obj, const char* name) {
    for (Il2CppClass* k = obj ? il2cpp_object_get_class(obj) : nullptr; k; k = il2cpp_class_get_parent(k))
        if (!strcmp(il2cpp_class_get_name(k), name))
            return true;
    return false;
}

static void LogOnce(const std::string& s) {
    static std::set<std::string> done;
    if (done.insert(s).second)
        Log("Options: %s", s.c_str());
}

// Game objects kept between two updates. A handle stops the garbage collector from reusing their memory,
// and m_CachedPtr becomes null as soon as Unity destroys the object.
static uintptr_t (*pHandleNew)(Il2CppObject*, bool);
static void (*pHandleFree)(uintptr_t);

struct Held {
    std::vector<Il2CppObject*> objects;
    std::vector<uintptr_t> handles;
    DWORD at = 0;

    void Clear() {
        if (pHandleFree)
            for (uintptr_t h : handles)
                pHandleFree(h);
        handles.clear();
        objects.clear();
        at = 0;
    }

    void Set(const std::vector<Il2CppObject*>& list) {
        std::vector<uintptr_t> fresh;
        if (pHandleNew)
            for (Il2CppObject* o : list)
                if (o)
                    fresh.push_back(pHandleNew(o, false));
        Clear();
        handles = fresh;
        objects = list;
        at = GetTickCount() | 1;
    }

    bool Old(DWORD ms) const { return !at || !pHandleNew || GetTickCount() - at >= ms; }
};

static bool Alive(Il2CppObject* o) {
    void** p = (void**)FieldPtr(o, "m_CachedPtr");
    return p && *p;
}

static std::vector<Il2CppObject*> HeldObjects(Held& held, const char* className, DWORD ms) {
    if (held.Old(ms)) {
        Il2CppClass* k = FindClass("", className);
        if (!k) {
            LogOnce(std::string("class not found: ") + className);
            return {};
        }
        held.Set(FindSceneObjects(k));
    }
    std::vector<Il2CppObject*> r;
    for (Il2CppObject* o : held.objects)
        if (Alive(o))
            r.push_back(o);
    return r;
}

// Components of the local player
enum { P_SAVE, P_HEALTH, P_MOVE, P_SCALING, P_SKIN, P_STAMINA, P_EFFECTS, P_COUNT };

static Held g_player;

static Il2CppObject* Component(Il2CppObject* go, const char* ns, const char* className) {
    Il2CppClass* k = FindClass(ns, className);
    if (!go || !k || !A.gameObject)
        return nullptr;
    for (const char* get : {"GetComponent", "GetComponentInChildren", "GetComponentInParent"}) {
        const MethodInfo* m = FindMethodPrefix(A.gameObject, get, {"Type"});
        if (!m || il2cpp_method_get_param_count(m) != 1)
            continue;
        bool ok;
        Il2CppObject* c = Call(m, go, {TypeObject(k)}, &ok);
        if (ok && c && Alive(c))
            return c;
    }
    LogOnce(std::string("component not found on the player: ") + className);
    return nullptr;
}

static Il2CppObject* Player(int part) {
    bool lost = g_player.objects.size() != P_COUNT || !Alive(g_player.objects[P_SAVE]);
    static DWORD searched;
    if (lost ? GetTickCount() - searched > 500 : g_player.Old(5000)) {
        searched = GetTickCount();
        std::vector<Il2CppObject*> parts(P_COUNT, nullptr);
        if (Il2CppClass* k = FindClass("", "SavePlayerData"))
            for (Il2CppObject* p : FindSceneObjects(k))
                if (BoolCall(p, "get_HasInputAuthority")) {
                    parts[P_SAVE] = p;
                    break;
                }
        if (Il2CppObject* p = parts[P_SAVE]) {
            Il2CppObject* go = CallByName(p, "get_gameObject");
            parts[P_HEALTH] = FieldObj(p, "playerHealth");
            if (!parts[P_HEALTH])
                parts[P_HEALTH] = Component(go, "", "CharacterHealth");
            parts[P_MOVE] = Component(go, "Opsive", "UltimateCharacterLocomotion");
            parts[P_SCALING] = Component(go, "", "LocalCombatScaling");
            parts[P_SKIN] = Component(go, "", "SkinManager");
            parts[P_STAMINA] = Component(go, "", "StaminaController");
            parts[P_EFFECTS] = Component(go, "GrapePickers", "EffectsController");
            g_player.Set(parts);
        } else
            g_player.Clear();
    }
    Il2CppObject* o = g_player.objects.size() == P_COUNT ? g_player.objects[part] : nullptr;
    return o && Alive(o) ? o : nullptr;
}

static Il2CppObject* Ability(const char* name) {
    Il2CppObject* move = Player(P_MOVE);
    if (!move)
        return nullptr;
    for (const char* list : {"get_Abilities", "get_ItemAbilities"})
        for (Il2CppObject* a : ListItems(CallByName(move, list)))
            if (a && IsKind(a, name))
                return a;
    LogOnce(std::string("ability not found: ") + name);
    return nullptr;
}

// Changed fields with their original value. If the game changes a field in the meantime, its new value becomes the
// original.
struct Tweak {
    double original, set;
};

static std::map<std::pair<Il2CppObject*, std::string>, Tweak> g_tweaks;

template <class V>
static double Original(Il2CppObject* o, const char* field) {
    V* p = (V*)FieldPtr(o, field);
    if (!p) {
        LogOnce(std::string("field not found: ") + field);
        return 0;
    }
    auto it = g_tweaks.find({o, field});
    return it != g_tweaks.end() && (V)it->second.set == *p ? it->second.original : (double)*p;
}

template <class V>
static bool Changed(Il2CppObject* o, const char* field) {
    V* p = (V*)FieldPtr(o, field);
    auto it = g_tweaks.find({o, field});
    return p && it != g_tweaks.end() && (V)it->second.set != *p;
}

template <class V>
static void SetField(Il2CppObject* o, const char* field, double value) {
    V* p = (V*)FieldPtr(o, field);
    if (!p)
        return;
    double original = Original<V>(o, field);
    if ((V)value == (V)original)
        g_tweaks.erase({o, field});
    else
        g_tweaks[{o, field}] = {original, value};
    if (*p != (V)value)
        *p = (V)value;
}

static bool g_godOn, g_invisibleOn;

static void SetBool(Il2CppObject* o, const char* setter, bool on) {
    if (const MethodInfo* m = FindMethod(il2cpp_object_get_class(o), setter, 1))
        Call(m, o, {&on});
    else
        LogOnce(std::string("method not found: ") + setter);
}

// The host decides about hits and what enemies see. A guest therefore uses the effects of the game's potions, which the
// game passes on to the host.
enum { POTION_GOD, POTION_INVISIBLE, POTIONS };

struct Potion {
    const char *data, *active;     // class of the effect, getter on the player's health
    Held container;                // the effect with the fewest side effects
    Il2CppObject* user = nullptr;  // the player that has it from us
    DWORD at = 0, renew = 0;       // start and time until it is renewed, 0 = lasts
};

static Potion g_potion[POTIONS] = {{"InvincibilityData", "get_Invincible"}, {"InvisibilityData", "get_Invisible"}};

static Il2CppObject* PotionContainer(Potion& p) {
    if (!p.container.objects.empty() && Alive(p.container.objects[0]))
        return p.container.objects[0];
    if (!p.container.Old(10000))
        return nullptr;
    std::vector<Il2CppObject*> best;
    size_t fewest = 0;
    Il2CppClass* k = FindClass("GrapePickers.Effects", "EffectContainer");
    const MethodInfo* all = k && A.resources ? FindMethod(A.resources, "FindObjectsOfTypeAll", 1, {"Type"}) : nullptr;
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

// Which of them the game offers, one bit each.
static int MT_Potions() {
    int found = 0;
    for (int i = 0; i < POTIONS; i++)
        if (PotionContainer(g_potion[i]))
            found |= 1 << i;
    return found;
}

static void UpdatePotion(Potion& p, bool on) {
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
    const DWORD age = GetTickCount() - p.at;
    if (p.user && age < 1000)
        return;
    if (p.user && BoolCall(h, p.active) && (!p.renew || age < p.renew))
        return;
    if (HealthVal(h, "get_HealthValue") <= 0)
        return;
    if (p.user)
        Call(remove, user, {c});  // no old timer may end the new effect
    bool ok;
    Call(add, user, {c, user}, &ok);
    p.user = user;
    p.at = GetTickCount();
    p.renew = 0;
    if (!ok)
        return;
    for (Il2CppObject* e : ListItems(FieldObj(c, "allEffects"))) {
        Il2CppObject* d = FieldObj(e, "data");
        if (!d || !IsKind(d, p.data))
            continue;
        Il2CppObject* t = CallByName(e, "GetDuration", {user, c});
        float seconds = t ? *(float*)il2cpp_object_unbox(t) : 0;
        if (seconds > 0 && seconds < 86400)
            p.renew = (DWORD)(seconds * 500);  // after half of the time
    }
}

static void UpdateHealth(Extras x) {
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
        g_godOn = true;
        float cur = HealthVal(h, "get_HealthValue"), mx = HealthVal(h, "get_MaxHealthValue");
        if (cur > 0 && mx > 0 && cur < mx * 0.99f)
            CallByName(h, "HealToFull");  // hunger and similar effects
    } else if (g_godOn) {
        SetBool(h, "set_Invincible", false);
        g_godOn = false;
    }

    if (x.On(O_INVISIBLE) ? !BoolCall(h, "get_Invisible") : g_invisibleOn) {
        SetBool(h, "set_Invisible", x.On(O_INVISIBLE));  // enemies ignore the player
        if (Il2CppObject* s = Player(P_SKIN))
            SetBool(s, "SetInvisible", x.On(O_INVISIBLE));  // look of the potion
    }
    g_invisibleOn = x.On(O_INVISIBLE);
}

// Stamina is refilled faster than sprinting or fighting can use it up.
static void UpdateStamina() {
    Il2CppObject* s = Player(P_STAMINA);
    float cur = HealthVal(s, "get_Value"), mx = HealthVal(s, "get_MaxValue");
    if (!s || mx <= 0 || cur >= mx)
        return;
    if (const MethodInfo* m = FindMethod(il2cpp_object_get_class(s), "set_Value", 1))
        Call(m, s, {&mx});
    else
        LogOnce("method not found: set_Value");
}

static void UpdateJump(const Extras& x) {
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

static void UpdateSpeed(const Extras& x) {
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
static bool g_glideOn;

static void UpdateGlider(const Extras& x) {
    if (!x.On(O_GLIDE) && !g_glideOn)
        return;
    Il2CppObject* g = Ability("GliderAbility");
    if (!g)
        return;
    for (const char* f : {"basicSpeed", "maxSpeed"})
        SetField<float>(g, f, Original<float>(g, f) * x.v[O_GLIDE]);
    g_glideOn = x.On(O_GLIDE);
}

// The game adds up all modifiers of a character (buffs, equipment). One more entry of our own changes damage and wear
// for the local player only. Values of StatType in the game:
enum { STAT_DAMAGE = 0, STAT_DURABILITY = 6, STAT_DAMAGE_REDUCTION = 13 };

static std::map<int, Il2CppObject*> g_modifiers;  // only used if the game's list still contains it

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
    Il2CppObject* mine = g_modifiers.count(stat) ? g_modifiers[stat] : nullptr;
    bool present = mine && std::find(items.begin(), items.end(), mine) != items.end();
    Il2CppClass* k = il2cpp_object_get_class(s);
    if (!on) {
        if (present)
            Call(FindMethodPrefix(k, "RemoveModifier", {"StatType", "ModifierData"}), s, {&stat, mine});
        g_modifiers.erase(stat);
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
        g_modifiers[stat] = mine;
    }
    *(float*)FieldPtr(mine, "Value") = value;
}

static void UpdateModifiers(const Extras& x) {
    SetModifier(STAT_DAMAGE, x.On(O_DEAL), (float)(x.v[O_DEAL] - 1));
    SetModifier(STAT_DAMAGE_REDUCTION, x.On(O_TAKE), (float)(1 - x.v[O_TAKE] / 100));
    SetModifier(STAT_DURABILITY, x.On(O_NOWEAR), 1e6f);  // the game divides the wear by this
}

// Kills count as headshots: the last hit decides, and its type comes from the weapon. A random critical hit would
// replace that type, so there are none meanwhile. Arrows and the like carry a type of their own, new ones copy it from
// their prefab.
static Held g_weapons;
static std::map<std::wstring, int32_t> g_projectiles;  // name of the prefab, its own type

static void SetHeadshot(Il2CppObject* weapon, bool on) {
    SetField<int32_t>(weapon, "m_DamageType", on ? HIT_HEADSHOT : Original<int32_t>(weapon, "m_DamageType"));
    SetField<float>(weapon, "m_CriticalHitChance", on ? -1e6 : Original<float>(weapon, "m_CriticalHitChance"));
}

static void SetProjectiles(bool on) {
    Il2CppClass* k = FindClass("Opsive", "TrajectoryObject");
    const MethodInfo* all = k && A.resources ? FindMethod(A.resources, "FindObjectsOfTypeAll", 1, {"Type"}) : nullptr;
    if (!all) {
        LogOnce("projectiles not found");
        return;
    }
    for (Il2CppObject* o : ListItems(Call(all, nullptr, {TypeObject(k)}))) {
        std::wstring name = UnityName(o);
        auto it = g_projectiles.find(name.substr(0, name.find(L"(Clone)")));
        int32_t* type = (int32_t*)FieldPtr(o, "m_DamageType");
        if (type && it != g_projectiles.end())
            *type = on ? HIT_HEADSHOT : it->second;
    }
}

static void UpdateHeadshots(bool on) {
    if (!on) {
        for (Il2CppObject* w : g_weapons.objects)
            if (Alive(w))
                SetHeadshot(w, false);
        if (!g_projectiles.empty())
            SetProjectiles(false);
        g_projectiles.clear();
        g_weapons.Clear();
        return;
    }
    Il2CppObject* move = Player(P_MOVE);
    if (!move)
        return;
    const bool search = g_weapons.Old(2000);
    if (search) {
        Il2CppObject* go = CallByName(move, "get_gameObject");
        const MethodInfo* get =
            A.gameObject ? FindMethod(A.gameObject, "GetComponentsInChildren", 2, {"Type", "Boolean"}) : nullptr;
        if (!go || !get) {
            LogOnce("weapons not found");
            return;
        }
        std::vector<Il2CppObject*> mine;
        bool inactive = true;  // weapons that are not in the hand
        for (const char* kind : {"ShootableWeapon", "MeleeWeapon"})
            if (Il2CppClass* k = FindClass("Opsive", kind))
                for (Il2CppObject* w : ListItems(Call(get, go, {TypeObject(k), &inactive})))
                    mine.push_back(w);
        for (Il2CppObject* w : g_weapons.objects)  // no longer ours
            if (Alive(w) && std::find(mine.begin(), mine.end(), w) == mine.end())
                SetHeadshot(w, false);
        g_weapons.Set(mine);
    }
    bool fresh = false;
    for (Il2CppObject* w : g_weapons.objects) {
        if (!Alive(w))
            continue;
        SetHeadshot(w, true);
        Il2CppObject* prefab = search ? FieldObj(w, "m_Projectile") : nullptr;
        if (!prefab || !Alive(prefab))
            continue;
        Il2CppObject* p = Component(prefab, "Opsive", "TrajectoryObject");
        int32_t* type = (int32_t*)FieldPtr(p, "m_DamageType");
        if (!type || *type == HIT_HEADSHOT)
            continue;
        g_projectiles.insert({UnityName(prefab), *type});
        fresh = true;
    }
    if (fresh)
        SetProjectiles(true);
}

// Finishes a running reload early, with the same calls that the animation makes at its end.
static void UpdateReload(const Extras& x) {
    static DWORD since;
    Il2CppObject* r = Ability("Reload");
    if (!r || !BoolCall(r, "get_IsActive")) {
        since = 0;
        return;
    }
    DWORD now = GetTickCount() | 1;
    if (!since)
        since = now;
    bool* started = (bool*)FieldPtr(r, "_animationStarted");
    float* duration = (float*)FieldPtr(r, "_reloadDuration");
    if (!started || !duration) {
        LogOnce("reload fields not found");
        return;
    }
    if (!x.On(O_INSTANT) && (!*started || now - since < *duration * 1000 / x.v[O_RELOAD]))
        return;
    for (const char* step : {"OnItemReload", "OnItemReloadComplete"})
        for (const char* slot : {"", "FirstSlot", "SecondSlot", "ThirdSlot"})
            if (BoolCall(r, "get_IsActive"))
                CallByName(r, (std::string(step) + slot).c_str());
    since = 0;
}

// Attacks and wear are separate: every player's game wears out the core components on its own, without any damage.
// So the host stops its own wear and sends the health of the components to the others.
static Held g_structures;
static std::set<Il2CppObject*> g_protected;  // parts that were not invincible before
static bool g_wearOff;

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

static void UpdateMachine(bool protect, bool noWear) {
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

// Gives back a share of the fuel energy used since the last update. The consumption itself stays unchanged,
// because the game divides by it and would stop the engine at zero.
static Held g_engine, g_burners, g_heaters;
static std::map<Il2CppObject*, float> g_energy;

static void UpdateFuel(double share) {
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

static void UpdateHeaters(double times) {
    for (Il2CppObject* h : HeldObjects(g_heaters, "Heater", 2000))
        SetField<float>(h, "range", (Original<float>(h, "range") + 3) * times - 3);  // the game adds 3 m itself
}

// Speed of the machine, separately for its three gears. Only the host moves it.
static Held g_drive;

static void UpdateGears(const Extras& x) {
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

// Keeps the time of day. The time itself is set back, as the machine stops when the clock of the game has no speed.
static Held g_clock;

static struct {
    Il2CppObject* clock;
    uint64_t time;
    int32_t stage;
} g_frozen;

static void UpdateTime() {
    std::vector<Il2CppObject*> clocks = HeldObjects(g_clock, "DayAndNightTimeMenager", 2000);
    if (clocks.empty()) {
        g_frozen = {};
        return;
    }
    Il2CppObject* c = clocks[0];
    uint64_t* time = (uint64_t*)FieldPtr(c, "currentTime");  // DateTime: 100 ns steps, the upper two bits are flags
    int32_t* stage = (int32_t*)FieldPtr(c, "_currentDayStage");
    if (!time || !stage) {
        LogOnce("clock of the game not found");
        return;
    }
    if (!BoolCall(c, "get_HasStateAuthority"))
        return;
    const uint64_t ticks = ~0ULL >> 2, now = *time & ticks, kept = g_frozen.time & ticks, tenMinutes = 6000000000ULL;
    // Jumps made by the game count, and day or night that has just begun is kept instead of starting again and again
    if (g_frozen.clock != c || g_frozen.stage != *stage || (now > kept ? now - kept : kept - now) > tenMinutes)
        g_frozen = {c, *time, *stage};
    else
        *time = g_frozen.time;
}

// No new zombies: the game activates its areas only near a player, so without that distance they stay empty,
// and a night of the zombies is a normal one for a machine without weak points.
static Held g_areas, g_nights, g_weakPoints;  // g_weakPoints: clock of the game, its weak points
static void (*pFieldSet)(Il2CppObject*, void*, void*);

static void SetWeakPoints(Il2CppObject* clock, Il2CppObject* points) {
    Il2CppObject** p = (Il2CppObject**)FieldPtr(clock, "_weakPoints");
    void* f = nullptr;
    for (Il2CppClass* k = il2cpp_object_get_class(clock); k && !f; k = il2cpp_class_get_parent(k))
        f = il2cpp_class_get_field_from_name(k, "_weakPoints");
    if (pFieldSet && f)
        pFieldSet(clock, f, points);
    else if (p)
        *p = points;
}

static void UpdateCalm(bool on) {
    for (Il2CppObject* a : HeldObjects(g_areas, "ChaseAreaActivator", 2000))
        SetField<float>(a, "distanceToActivateArea", on ? 0 : Original<float>(a, "distanceToActivateArea"));
    if (!on) {
        if (g_weakPoints.objects.size() == 2 && Alive(g_weakPoints.objects[0]) &&
            !FieldObj(g_weakPoints.objects[0], "_weakPoints"))
            SetWeakPoints(g_weakPoints.objects[0], g_weakPoints.objects[1]);
        g_weakPoints.Clear();
        g_areas.Clear();
        g_nights.Clear();
        return;
    }
    for (Il2CppObject* c : HeldObjects(g_clock, "DayAndNightTimeMenager", 2000)) {
        if (!FieldPtr(c, "_weakPoints")) {
            LogOnce("weak points not found");
            continue;
        }
        if (!BoolCall(c, "get_HasStateAuthority"))
            return;
        if (Il2CppObject* points = FieldObj(c, "_weakPoints")) {
            g_weakPoints.Set({c, points});
            SetWeakPoints(c, nullptr);
        }
    }
    for (Il2CppObject* n : HeldObjects(g_nights, "VehicleCombatManager", 2000)) {
        int32_t* wave = (int32_t*)FieldPtr(n, "currentWaveStatus");  // 3 = waiting for the night, 4 = over
        if (wave && *wave < 3)
            CallByName(n, "StopNight");  // an attack is going on: no more waves
    }
}

// Weather that stays. Rain has a switch of its own, the blizzard follows its times, which the game shares with all
// players.
enum { WEATHER_GAME, WEATHER_CLEAR, WEATHER_RAIN, WEATHER_BLIZZARD };

struct Storm {
    float start, end;
    int32_t forced;

    bool operator==(const Storm& s) const {
        return std::fabs(start - s.start) < 0.1f && std::fabs(end - s.end) < 0.1f && !forced == !s.forced;
    }
};

static Held g_weather;
static bool g_stormOn;
static int g_weatherNow;
static Storm g_stormSet, g_stormOriginal;

static void SetStorm(Il2CppObject* w, Storm s) {
    Il2CppClass* k = il2cpp_object_get_class(w);
    const MethodInfo *start = FindMethod(k, "set_stormStartMinute", 1), *end = FindMethod(k, "set_stormEndMinute", 1),
                     *forced = FindMethod(k, "set__isForced", 1);
    if (!start || !end || !forced) {
        LogOnce("blizzard not found");
        return;
    }
    Call(start, w, {&s.start});
    Call(end, w, {&s.end});
    Call(forced, w, {&s.forced});
}

// The game blends slowly between two kinds of weather, with fog or darkness in between. This ends the blending.
static void FinishWeatherChange(Il2CppObject* w) {
    Il2CppObject* sky = FieldObj(w, "weatherController");
    uint8_t* changing = (uint8_t*)FieldPtr(sky, "m_isWeatherChanging");
    float* start = (float*)FieldPtr(sky, "m_weatherTransitionStart");
    if (!changing || !start) {
        LogOnce("change of the weather not found");
        return;
    }
    if (*changing)
        *start = -1e9f;
}

static void UpdateWeather(int weather) {
    for (Il2CppObject* w : HeldObjects(g_weather, "WeatherManager", 2000)) {
        uint8_t *rain = (uint8_t*)FieldPtr(w, "_rainActive"), *keep = (uint8_t*)FieldPtr(w, "_rainForced"),
                *blizzard = (uint8_t*)FieldPtr(w, "_blizzardActive");
        if (!rain || !keep || !blizzard) {
            LogOnce("weather not found");
            continue;
        }
        bool changed = weather != g_weatherNow;
        if (BoolCall(w, "get_HasStateAuthority")) {
            Il2CppObject* f = CallByName(w, "get__isForced");
            Storm now{HealthVal(w, "get_stormStartMinute"), HealthVal(w, "get_stormEndMinute"),
                      f ? *(int32_t*)il2cpp_object_unbox(f) : 0};
            bool ours = g_stormOn && now == g_stormSet;
            if (weather == WEATHER_GAME) {
                if (ours)
                    SetStorm(w, g_stormOriginal);
            } else {
                if (!ours) {  // also the new times that the game picks every day
                    if (g_stormOn && !now.forced == !g_stormSet.forced)
                        now.forced = g_stormOriginal.forced;
                    g_stormOriginal = now;
                }
                const Storm set = weather == WEATHER_BLIZZARD ? Storm{0, 10000, 1} : Storm{-1, -1, 0};
                if (!ours || !(g_stormSet == set)) {
                    SetStorm(w, set);
                    changed = true;
                }
                g_stormSet = set;
                g_stormOn = true;
            }
        }
        *keep = weather != WEATHER_GAME;
        if (weather != WEATHER_RAIN && *rain)
            CallByName(w, "DisableRain");
        if (changed)
            CallByName(
                w, "UpdateWeatherForCurrentTime");  // starts or ends a blizzard, and goes back to the rain of the game
        if (weather == WEATHER_RAIN && !*rain && !*blizzard)
            CallByName(w, "EnableRain");
        FinishWeatherChange(w);
    }
    g_weatherNow = weather;
    if (weather == WEATHER_GAME) {
        g_stormOn = false;
        g_weather.Clear();
    }
}

static void MT_Extras(const Extras& x) {
    std::string err;
    if (!InitApi(err))
        return;
    static DWORD slowAt;
    bool slow = GetTickCount() - slowAt >= 1000;
    if (slow)
        slowAt = GetTickCount();
    UpdateHealth(x);
    if (x.On(O_STAMINA))
        UpdateStamina();
    if (slow)
        UpdateJump(x);
    if (slow)
        UpdateSpeed(x);
    if (slow)
        UpdateGlider(x);
    if (slow)
        UpdateModifiers(x);
    if (x.On(O_INSTANT) || x.On(O_RELOAD))
        UpdateReload(x);
    if (slow && (x.On(O_HEADSHOT) || g_weapons.at))
        UpdateHeadshots(x.On(O_HEADSHOT));
    if (slow && (x.On(O_MACHINE) || x.On(O_WEAR) || !g_protected.empty() || g_wearOff))
        UpdateMachine(x.On(O_MACHINE), x.On(O_WEAR));
    if (x.On(O_FUEL))
        UpdateFuel(x.v[O_FUEL] / 100);
    else
        g_energy.clear();
    if (slow && (x.On(O_HEAT) || g_heaters.at))
        UpdateHeaters(x.v[O_HEAT]);
    if (slow && (x.On(O_GEAR1) || x.On(O_GEAR2) || x.On(O_GEAR3) || g_drive.at))
        UpdateGears(x);
    if (x.On(O_TIME))
        UpdateTime();
    else
        g_frozen = {};
    if (slow && (x.On(O_CALM) || g_areas.at))
        UpdateCalm(x.On(O_CALM));
    if ((slow || x.v[O_WEATHER] != g_weatherNow) && (x.On(O_WEATHER) || g_weather.at))
        UpdateWeather((int)x.v[O_WEATHER]);
}

// Puts everything back to the values of the game.
static void MT_ExtrasOff() {
    std::string err;
    if (!InitApi(err))
        return;
    Extras x;
    for (int i = 0; i < OPTIONS; i++)
        x.v[i] = kOff[i];
    UpdateHealth(x);
    if (!g_tweaks.empty())
        UpdateJump(x);
    UpdateSpeed(x);
    UpdateGlider(x);
    if (!g_modifiers.empty())
        UpdateModifiers(x);
    if (g_weapons.at)
        UpdateHeadshots(false);
    if (!g_protected.empty() || g_wearOff)
        UpdateMachine(false, false);
    if (g_heaters.at)
        UpdateHeaters(1);
    if (g_drive.at)
        UpdateGears(x);
    if (g_areas.at)
        UpdateCalm(false);
    if (g_weather.at)
        UpdateWeather(WEATHER_GAME);
    g_energy.clear();
    g_engine.Clear();
    g_burners.Clear();
    g_heaters.Clear();
    g_drive.Clear();
    g_clock.Clear();
    g_frozen = {};
    g_tweaks.clear();
    g_player.Clear();
}

// Moves the clock to the day, the dusk or the night: shortly after its beginning or to its middle. As in the game
// itself, time only goes forward.
enum { TIME_DAY, TIME_DUSK, TIME_NIGHT };

static std::wstring MT_SetTime(int to, bool middle) {
    std::string err;
    if (!InitApi(err))
        return W(err);
    std::vector<Il2CppObject*> clocks = HeldObjects(g_clock, "DayAndNightTimeMenager", 0);
    if (clocks.empty())
        return T(L"Player not found. Load a save first.");
    Il2CppObject* c = clocks[0];
    if (!BoolCall(c, "get_HasStateAuthority"))
        return T(L"Only the host can change the time of day.");
    uint64_t* time = (uint64_t*)FieldPtr(c, "currentTime");
    int32_t* stage = (int32_t*)FieldPtr(c, "_currentDayStage");  // 1 = day, 2 = night, 3 = dusk
    int64_t *day = (int64_t*)FieldPtr(c, "dayTime"), *dusk = (int64_t*)FieldPtr(c, "eveningTime"),
            *night = (int64_t*)FieldPtr(c, "nightTime");
    const int64_t hour = 36000000000LL, full = 24 * hour;
    if (!time || !stage || !day || !dusk || !night || *day <= 0 || *dusk <= *day || *night <= *dusk || *night >= full) {
        LogOnce("times of the day not found");
        return T(L"The time of day cannot be changed right now.");
    }
    const uint64_t ticks = ~0ULL >> 2;
    int64_t now = (int64_t)(*time & ticks), clock = now % full;
    int64_t begin = to == TIME_DAY ? *day : to == TIME_DUSK ? *dusk : *night;
    int64_t length = (to == TIME_DAY ? *dusk : to == TIME_DUSK ? *night : *day + full) - begin;
    int64_t target = now - clock + begin + (middle ? length / 2 : std::min(hour, length / 4));
    // Still the same day or night
    if (*stage == (to == TIME_DAY ? 1 : to == TIME_DUSK ? 3 : 2)) {
        if (to == TIME_NIGHT && clock < *day)
            target -= full;
    } else if (target <= now)
        target += full;
    *time = (*time & ~ticks) | (uint64_t)target;
    g_frozen = {};  // a frozen clock stays at the new time
    return T(L"The time of day was changed.");
}

// Whether the player has joined the game of someone else. Without a loaded save nobody counts as a client.
static bool MT_IsClient() {
    std::string err;
    if (!InitApi(err))
        return false;
    Il2CppClass *players = FindClass("", "SavePlayerData"), *clocks = FindClass("", "DayAndNightTimeMenager");
    if (!players || !clocks)
        return false;
    std::vector<Il2CppObject*> all = FindSceneObjects(players), clock = FindSceneObjects(clocks);
    if (clock.empty() ||
        std::none_of(all.begin(), all.end(), [](Il2CppObject* p) { return BoolCall(p, "get_HasInputAuthority"); }))
        return false;
    return !BoolCall(clock[0], "get_HasStateAuthority");
}

// Spawning zombies, the same way as the quests of the game do it. Values of EnemyType in the game:
struct ZombieType {
    int type;
    const wchar_t* key;
    const wchar_t* label;
};

static const ZombieType kZombies[] = {
    {0, L"Basic", L"Normal"},         {1, L"Armored", L"Armored"},          {2, L"Range", L"Ranged"},
    {3, L"Bomber", L"Sticky bomber"}, {4, L"GraveDigger", L"Grave digger"}, {5, L"Stinker", L"Stinker"},
    {8, L"Healer", L"Healer"}};
static const int ZOMBIES = sizeof(kZombies) / sizeof(*kZombies), MAX_SPAWN = 100, SPAWN_DEFAULT = 5;

// Spawns up to count zombies of random types out of the given ones around the player. Returns how many appeared.
static int MT_SpawnZombies(int count, const std::vector<int>& types, std::wstring& problem) {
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

// The "unstuck" teleport of the game: it takes the player to the machine after a countdown of 5 seconds.
static std::wstring MT_Teleport() {
    Il2CppObject* a = Ability("ToFarAbility");
    if (!a)
        return T(L"Player not found. Load a save first.");
    bool notify = false, ok = false;
    Call(FindMethodPrefix(il2cpp_object_get_class(a), "ForceTeleportation", {"Boolean"}), a, {&notify}, &ok);
    return ok ? T(L"Teleporting to the machine in 5 seconds \u2026")
              : T(L"The teleport did not work (see SMTrainer.log).");
}

// Adds all recipes to the unlocked ones, which the host shares with all players and which are part of the save.
// This is silent, a message per blueprint would flood the screen. Only quests waiting for a blueprint get the message
// of the game.
static std::wstring MT_UnlockBlueprints() {
    std::string err;
    if (!InitApi(err))
        return W(err);
    Il2CppClass* k = FindClass("", "NetworkedResearchManager");
    Il2CppClass* inv = FindClass("Opsive.UltimateInventorySystem.Core", "InventorySystemManager");
    std::vector<Il2CppObject*> managers;
    if (k)
        managers = FindSceneObjects(k);
    const MethodInfo* get = inv ? FindMethod(inv, "GetAllCraftingrecipies", 0) : nullptr;
    if (managers.empty() || !get)
        return T(L"No blueprints found. Load a save first.");
    Il2CppObject* research = managers[0];
    if (!BoolCall(research, "get_HasStateAuthority"))
        return T(L"Only the host can unlock blueprints.");

    auto is = [&](const char* name, Il2CppObject* recipe, bool def) {
        bool ok;
        Il2CppObject* r = CallByName(research, name, {recipe}, &ok);
        return ok && r ? *(bool*)il2cpp_object_unbox(r) : def;
    };
    const int CAPACITY = 2000;  // of the shared list
    int used = UnboxInt(CallByName(CallByName(research, "GetSaveData"), "get_Count"), CAPACITY), added = 0;
    std::vector<Il2CppObject*> recipes;
    bool failed = false;
    for (Il2CppObject* r : ListItems(Call(get, nullptr, {}))) {
        if (!UnboxInt(CallByName(r, "get_ID")) || is("IsBasic", r, true))
            continue;
        recipes.push_back(r);
        if (failed || is("IsRecipeUnlocked", r, true))
            continue;
        bool ok = false;
        if (used + added < CAPACITY)
            CallByName(research, "UnlockDebug", {r}, &ok);
        if (ok && is("IsRecipeUnlocked", r, false))
            added++;
        else
            failed = true;
    }
    if (recipes.empty())
        return T(L"No blueprints found. Load a save first.");

    // Quests that are already running only react to the message
    std::set<Il2CppObject*> tell;
    auto running = [](const char* name) {
        std::vector<Il2CppObject*> out;
        Il2CppClass* q = FindClass("", name);
        const MethodInfo* m = q && A.resources ? FindMethod(A.resources, "FindObjectsOfTypeAll", 1, {"Type"}) : nullptr;
        if (m)
            for (Il2CppObject* o : ListItems(Call(m, nullptr, {TypeObject(q)}))) {
                int* state = (int*)FieldPtr(o, "_subtaskState");
                if (state && (*state == 1 || *state == 2))
                    out.push_back(o);  // active or visible
            }
        return out;
    };
    auto known = [&](Il2CppObject* r) {
        return r && std::find(recipes.begin(), recipes.end(), r) != recipes.end() && is("IsRecipeUnlocked", r, false);
    };
    for (Il2CppObject* q : running("SubTaskFindOrCreateUnlocker"))
        if (Il2CppObject* r = FieldObj(q, "itemRecipe"))
            if (known(r))
                tell.insert(r);
    for (Il2CppObject* q : running("SubTaskFindData")) {
        int* what = (int*)FieldPtr(q, "searchFor");
        if (!what || *what < 2)
            continue;  // places
        Il2CppObject *recipe = FieldObj(q, "craftingRecipe"), *category = FieldObj(q, "craftingCategory");
        for (Il2CppObject* r : recipes) {
            bool fits = *what == 2;  // any blueprint
            if (*what == 3)
                fits = r == recipe;
            if (*what == 4) {
                Il2CppObject* c = CallByName(r, "get_Category");
                fits = c && c == category;
                if (c && !fits)
                    for (Il2CppObject* p : ListItems(CallByName(c, "get_Parents")))
                        fits |= p == category;
            }
            if (fits && known(r)) {
                tell.insert(r);
                break;
            }
        }
    }
    for (Il2CppObject* r : tell) {
        int id = UnboxInt(CallByName(r, "get_ID"));
        bool randomized = false;
        CallByName(research, "NotifyOfUnlockedRecipeRPC", {&id, &randomized});
    }
    Log("Blueprints: %d recipes, %d unlocked before, %d added, %d quests informed%s", (int)recipes.size(), used, added,
        (int)tell.size(), failed ? ", stopped" : "");
    if (failed)
        return std::to_wstring(added) + T(L" blueprints unlocked, then the game refused (see SMTrainer.log).");
    return added ? std::to_wstring(added) + T(L" blueprints unlocked for all players.")
                 : T(L"All blueprints are already unlocked.");
}

// ---------------------------------------------------------------- Main-thread dispatch
// The loader (SMTrainerLoader.dll) hooks the game window and runs our functions
// on the game's main thread.
static LoaderApi* g_api;

static void RunTrampoline(void* ctx) {
    (*(std::function<void()>*)ctx)();
}

static bool RunOnMain(std::function<void()> fn, UINT timeoutMs = 15000) {
    return g_api->RunOnMain(RunTrampoline, &fn, timeoutMs);
}

// ---------------------------------------------------------------- UI
enum {
    ID_COLLS = 100,
    ID_ITEMS,
    ID_REFRESH,
    ID_AMOUNT,
    ID_SETAMOUNT,
    ID_DELETE,
    ID_SEARCH,
    ID_DEFS,
    ID_ADDAMOUNT,
    ID_ADD,
    ID_COLLSEARCH,
    ID_DIAG,
    ID_RELOAD,
    ID_FIND,
    ID_REPAIR,
    ID_REPAIRALL,
    ID_LANG,
    ID_MACHINE,
    ID_KILLALL,
    ID_TELEPORT,
    ID_BLUEPRINTS,
    ID_RESET,
    ID_MIDDLE,
    ID_DAY,
    ID_DUSK,
    ID_NIGHT,
    ID_SPAWN,
    ID_SPAWNCOUNT,
    ID_ZOMBIE,
    ID_SECTION = ID_ZOMBIE + 20,
    ID_OPTION = ID_SECTION + 10
};

static const UINT WM_TRAINER_STOP = WM_APP + 0x3B0, WM_CHECK_SELECTION = WM_APP + 0x3B1;
static HWND g_wnd, g_content, g_bar, hColls, hCollSearch, hItems, hAmount, hSearch, hDefs, hAddAmount, hStatus, hLang,
    hSection[2];
static HWND hTitle, hSub, hNames, hCollsTitle, hItemsTitle, hItemsOf, hDefsTitle, hAmountLabel, hAddLabel, hMachineHead,
    hMachineHint, hZombieHead, hZombieHint, hTeleport, hBlueprints, hSpawnLabel, hSpawnCount, hZombie[ZOMBIES],
    hTimeLabel, hMiddle, hNotice;
static bool g_findActive = false;    // inventory table restricted to the locations of an item
static bool g_busy = false;          // a user action (or its message box) is in progress
static bool g_programmatic = false;  // a table is being refilled by code, ignore selection events

// Look: Windows 11 colors; sizes in pixels at 100 % display scaling, see S()
static int g_dpi = 96;

static int S(int v) {
    return MulDiv(v, g_dpi, 96);
}

static const COLORREF C_BG = RGB(243, 244, 246), C_CARD = RGB(255, 255, 255), C_LINE = RGB(223, 226, 231),
                      C_TEXT = RGB(31, 35, 40), C_MUTED = RGB(98, 106, 116), C_ACCENT = RGB(0, 103, 192),
                      C_ACCENT_DOWN = RGB(0, 78, 148), C_DOWN = RGB(217, 230, 244), C_ACCENT_HOT = RGB(26, 124, 212),
                      C_HOT = RGB(236, 243, 251), C_ROW = RGB(248, 249, 251), C_DISABLED = RGB(160, 166, 174),
                      C_NOTICE = RGB(255, 244, 206);
static HBRUSH g_bgBrush, g_cardBrush, g_noticeBrush;
static HFONT g_font, g_fontBold, g_fontSec, g_fontTitle;
static std::set<HWND> g_onBg, g_muted;  // controls on the window background / texts in grey
static bool g_open[2] = {true, true};   // which sections below the tables are unfolded
static int g_scroll, g_contentH;

// White area; head: height of its title row; line: x of a divider or 0, down to lineEnd
struct Card {
    RECT r;
    int head, line, lineEnd;
    bool notice = false;
};

static std::vector<Card> g_cards;
static BOOL(WINAPI* pSetWindowSubclass)(HWND, SUBCLASSPROC, UINT_PTR, DWORD_PTR);
static BOOL(WINAPI* pRemoveWindowSubclass)(HWND, SUBCLASSPROC, UINT_PTR);
static LRESULT(WINAPI* pDefSubclassProc)(HWND, UINT, WPARAM, LPARAM);
static HRESULT(WINAPI* pSetWindowTheme)(HWND, LPCWSTR, LPCWSTR);

// ---------------------------------------------------------------- Settings (SMTrainer.ini)
static wchar_t g_iniPath[MAX_PATH + 32];

static std::wstring IniStr(const std::wstring& key) {
    wchar_t b[128];
    GetPrivateProfileStringW(L"Settings", key.c_str(), L"", b, 128, g_iniPath);
    return b;
}

static int IniInt(const std::wstring& key, int def) {
    std::wstring v = IniStr(key);
    return v.empty() ? def : _wtoi(v.c_str());
}

static void IniSet(const std::wstring& key, const std::wstring& v) {
    WritePrivateProfileStringW(L"Settings", key.c_str(), v.c_str(), g_iniPath);
}

static void IniSet(const std::wstring& key, int v) {
    IniSet(key, std::to_wstring(v));
}

static void ApplyUiLanguage(bool force = false);
static void UpdateClient();

static void SetStatus(const std::wstring& s) {
    SetWindowTextW(hStatus, s.c_str());
}

static std::wstring Lower(std::wstring s) {
    for (auto& ch : s)
        ch = towlower(ch);
    return s;
}

static std::wstring SearchText(HWND edit) {
    wchar_t q[128];
    GetWindowTextW(edit, q, 128);
    return Lower(q);
}

// ---------------------------------------------------------------- Tables
struct Table {
    const wchar_t* key;  // name in the settings
    std::vector<const wchar_t*> titles;
    std::vector<double> share;  // width of each column as a share of the table width
    HWND h = nullptr;
    std::vector<int> view;  // entry shown in each row
    std::vector<int> px;    // column widths set by the last layout
    int sort = -1;          // sorted column, -1 = usual order
    bool down = false;
};

static Table g_tColls{L"Inventories", {L"Inventory", L"Section", L"Items"}, {0.60, 0.27, 0.12}};
static Table g_tItems{L"Items", {L"Name", L"ID", L"Amount", L"Durability"}, {0.35, 0.23, 0.17, 0.24}};
static Table g_tDefs{L"AddItems", {L"Name", L"ID"}, {0.47, 0.52}};

static std::wstring CellText(const Table& t, int i, int col) {
    if (&t == &g_tColls) {
        const CollEntry& e = g_colls[i];
        return col == 0 ? e.inventory : col == 1 ? e.section : std::to_wstring(e.count);
    }
    if (&t == &g_tDefs) {
        const DefEntry& d = g_defs[i];
        return col == 1 || d.name.empty() ? d.id : d.name;
    }
    const StackEntry& s = g_stacks[i];
    if (col == 0)
        return s.name.empty() ? s.id : s.name;
    if (col == 1)
        return s.id;
    if (col == 2)
        return std::to_wstring(s.amount);
    if (s.dur < 0)
        return L"";
    if (s.maxDur <= 0)
        return std::to_wstring((int)(s.dur + 0.5f));
    return std::to_wstring((int)(s.dur / s.maxDur * 100.0f + 0.5f)) + L" %  (" + std::to_wstring((int)(s.dur + 0.5f)) +
           L"/" + std::to_wstring((int)(s.maxDur + 0.5f)) + L")";
}

// Sorts the rows by the chosen column. Items without durability always come last.
static double SortNumber(const Table& t, int i, int col) {
    if (&t == &g_tColls && col == 2)
        return g_colls[i].count;
    if (&t == &g_tItems && col == 2)
        return g_stacks[i].amount;
    if (&t == &g_tItems && col == 3) {
        const StackEntry& s = g_stacks[i];
        return s.dur < 0 ? -1 : s.maxDur > 0 ? s.dur / s.maxDur : s.dur;
    }
    return 0;
}

static void SortView(Table& t) {
    if (t.sort < 0)
        return;

    struct Key {
        double n;
        std::wstring s;
        int i;
    };

    std::vector<Key> keys;
    bool dur = &t == &g_tItems && t.sort == 3, number = dur || (&t != &g_tDefs && t.sort == 2);
    for (int i : t.view)
        keys.push_back({SortNumber(t, i, t.sort), number ? L"" : CellText(t, i, t.sort), i});
    std::stable_sort(keys.begin(), keys.end(), [&](const Key& a, const Key& b) {
        if (dur && (a.n < 0) != (b.n < 0))
            return b.n < 0;
        if (a.n != b.n)
            return t.down ? a.n > b.n : a.n < b.n;
        int c = CompareStringW(LOCALE_USER_DEFAULT, NORM_IGNORECASE | SORT_DIGITSASNUMBERS, a.s.c_str(), -1,
                               b.s.c_str(), -1) -
                CSTR_EQUAL;
        return t.down ? c > 0 : c < 0;
    });
    for (size_t k = 0; k < keys.size(); k++)
        t.view[k] = keys[k].i;
}

static void SetHeaders(Table& t) {
    for (int i = 0; i < (int)t.titles.size(); i++) {
        std::wstring s = T(t.titles[i]);
        if (i == t.sort)
            s = (t.down ? L"\u2193 " : L"\u2191 ") + s;
        LVCOLUMNW c{};
        c.mask = LVCF_TEXT;
        c.pszText = (LPWSTR)s.c_str();
        ListView_SetColumn(t.h, i, &c);
    }
    RedrawWindow(t.h, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_FRAME | RDW_ALLCHILDREN);
}

static int SelRow(const Table& t) {
    return ListView_GetNextItem(t.h, -1, LVNI_SELECTED);
}

static int SelEntry(const Table& t) {
    int r = SelRow(t);
    return r >= 0 && r < (int)t.view.size() ? t.view[r] : -1;
}

static void SelectRow(const Table& t, int row) {
    if (row >= 0 && row < (int)t.view.size())
        ListView_SetItemState(t.h, row, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
}

// Shows the entries of t.view and selects the given one without reporting it as a click. Only rows that differ are
// changed, so the table stays where it is while it refreshes; toTop scrolls up because other entries are shown.
static void ShowRows(Table& t, int entry = -1, bool toTop = false) {
    SortView(t);
    bool before = g_programmatic;
    g_programmatic = true;
    int n = (int)t.view.size(), have = ListView_GetItemCount(t.h), select = -1;
    bool many = std::abs(n - have) > 50;
    if (many)
        SendMessageW(t.h, WM_SETREDRAW, FALSE, 0);
    while (have > n)
        ListView_DeleteItem(t.h, --have);
    for (int r = 0; r < n; r++) {
        if (r >= have) {
            LVITEMW it{};
            it.mask = LVIF_TEXT;
            it.iItem = r;
            it.pszText = (LPWSTR)L"";
            ListView_InsertItem(t.h, &it);
        }
        for (int c = 0; c < (int)t.titles.size(); c++) {
            std::wstring s = CellText(t, t.view[r], c);
            wchar_t old[256] = L"";
            ListView_GetItemText(t.h, r, c, old, 256);
            if (s != old)
                ListView_SetItemText(t.h, r, c, (LPWSTR)s.c_str());
        }
        if (t.view[r] == entry)
            select = r;
    }
    if (many) {
        SendMessageW(t.h, WM_SETREDRAW, TRUE, 0);
        InvalidateRect(t.h, nullptr, TRUE);
    }
    if (SelRow(t) != select) {
        ListView_SetItemState(t.h, -1, 0, LVIS_SELECTED | LVIS_FOCUSED);
        SelectRow(t, select);
    }
    if (toTop && n)
        ListView_EnsureVisible(t.h, 0, FALSE);
    g_programmatic = before;
}

static int SelColl() {
    return SelEntry(g_tColls);
}

static int SelStack() {
    return SelEntry(g_tItems);
}

static void ShowItemsOf() {
    int c = SelColl();
    SetWindowTextW(hItemsOf, c < 0 ? T(L"Select an inventory on the left.")
                                   : (g_colls[c].inventory + L" \u203A " + g_colls[c].section).c_str());
}

static void FillColls(Il2CppObject* select = nullptr, bool toTop = false) {
    std::wstring q = SearchText(hCollSearch);
    int entry = -1;
    g_tColls.view.clear();
    for (size_t i = 0; i < g_colls.size(); i++) {
        if (!q.empty() && Lower(g_colls[i].label).find(q) == std::wstring::npos)
            continue;
        if (g_findActive &&
            std::none_of(g_found.begin(), g_found.end(), [&](auto& f) { return f.first == g_colls[i].coll; }))
            continue;
        g_tColls.view.push_back((int)i);
        if (select && g_colls[i].coll == select)
            entry = (int)i;
    }
    ShowRows(g_tColls, entry, toTop);
    ShowItemsOf();
}

static void FillItems(Il2CppObject* select = nullptr, bool toTop = false) {
    int entry = -1;
    g_tItems.view.clear();
    for (size_t i = 0; i < g_stacks.size(); i++) {
        g_tItems.view.push_back((int)i);
        if (select && g_stacks[i].stack == select)
            entry = (int)i;
    }
    ShowRows(g_tItems, entry, toTop);
}

static void FillDefs(bool toTop = false) {
    std::wstring q = SearchText(hSearch);
    int old = SelEntry(g_tDefs), entry = -1;
    std::wstring id = old >= 0 && old < (int)g_defs.size() ? g_defs[old].id : L"";
    g_tDefs.view.clear();
    for (size_t i = 0; i < g_defs.size(); i++)
        if (q.empty() || Lower(g_defs[i].name + L"  (" + g_defs[i].id + L")").find(q) != std::wstring::npos) {
            g_tDefs.view.push_back((int)i);
            if (!id.empty() && g_defs[i].id == id)
                entry = (int)i;
        }
    ShowRows(g_tDefs, entry, toTop);
}

static void SortBy(Table& t, int column) {
    if (column < 0 || column >= (int)t.titles.size())
        return;
    int entry = SelEntry(t);
    if (t.sort != column) {
        t.sort = column;
        t.down = false;
    } else if (!t.down)
        t.down = true;
    else {
        t.sort = -1;
        std::sort(t.view.begin(), t.view.end());
    }
    IniSet(std::wstring(t.key) + L"SortBy", t.sort);
    IniSet(std::wstring(t.key) + L"SortDown", t.down);
    SetHeaders(t);
    ShowRows(t, entry, true);
}

static int ReadInt(HWND edit, bool& ok) {
    wchar_t b[32];
    GetWindowTextW(edit, b, 32);
    wchar_t* end = nullptr;
    long v = wcstol(b, &end, 10);
    ok = end != b && *end == 0 && v >= 0 && v <= 1000000;
    return (int)v;
}

static void ShowAmount() {
    int s = SelStack();
    SetWindowTextW(hAmount, s >= 0 ? std::to_wstring(g_stacks[s].amount).c_str() : L"");
}

// Loads the items of the selected inventory. Keeps the selected item; if it is gone, the one that took its row is
// selected.
static void ReloadStacks(bool keep = false) {
    int c = SelColl(), s = SelStack(), row = SelRow(g_tItems);
    Il2CppObject* stack = keep && s >= 0 ? g_stacks[s].stack : nullptr;
    std::wstring msg;
    if (c < 0)
        g_stacks.clear();
    else {
        Il2CppObject* coll = g_colls[c].coll;
        RunOnMain([&] { msg = MT_LoadStacks(coll); });
    }
    FillItems(stack, !keep);
    if (keep && row >= 0 && SelRow(g_tItems) < 0)
        SelectRow(g_tItems, std::min(row, (int)g_tItems.view.size() - 1));
    ShowAmount();
    ShowItemsOf();
}

static void Refresh() {
    int c = SelColl();
    Il2CppObject* coll = c >= 0 ? g_colls[c].coll : nullptr;
    g_findActive = false;
    std::wstring msg;
    if (!RunOnMain([&] { msg = MT_LoadInventories(); }))
        msg = T(L"Game not responding (is it loading?).");
    int lang = IniInt(L"Names", 0);
    if (lang > 0 && lang < 3 && !g_localeOverride && !g_defs.empty())
        RunOnMain([&] { msg = MT_SetLanguage(lang); }, 60000);
    ApplyUiLanguage();
    UpdateClient();
    FillColls(coll);
    FillDefs();
    ReloadStacks(true);
    SetStatus(msg);
}

// ---------------------------------------------------------------- Auto refresh
// A timer reloads the item table every 2 s and the inventory table every 6 s.
// Selection and scroll position are kept; nothing is redrawn if nothing changed.
static const UINT_PTR AUTO_TIMER = 1, START_TIMER = 2, EXTRAS_TIMER = 3;
static const UINT AUTO_INTERVAL_MS = 2000;
static int g_autoTick = 0;

static bool SameStacks(const std::vector<StackEntry>& a, const std::vector<StackEntry>& b) {
    if (a.size() != b.size())
        return false;
    for (size_t i = 0; i < a.size(); i++)
        if (a[i].stack != b[i].stack || a[i].amount != b[i].amount || a[i].name != b[i].name ||
            (int)a[i].dur != (int)b[i].dur || (int)a[i].maxDur != (int)b[i].maxDur)
            return false;
    return true;
}

static void AutoRefresh() {
    if (g_busy || !IsWindowVisible(g_wnd) || IsIconic(g_wnd))
        return;
    g_busy = true;
    // Inventories (every 3rd tick)
    if (++g_autoTick % 3 == 0) {
        int c = SelColl();
        Il2CppObject* coll = c >= 0 ? g_colls[c].coll : nullptr;
        std::vector<CollEntry> before = g_colls;
        size_t defs = g_defs.size();
        if (RunOnMain([&] { MT_LoadInventories(true); }, 3000)) {
            ApplyUiLanguage();
            if (g_defs.size() != defs)
                FillDefs();
            bool same = before.size() == g_colls.size();
            for (size_t i = 0; same && i < before.size(); i++)
                same = before[i].coll == g_colls[i].coll && before[i].label == g_colls[i].label;
            if (!same) {
                FillColls(coll);
                if (coll && SelColl() < 0)
                    ReloadStacks();
            }
        }
    }
    // Items of the selected inventory (every tick)
    int c = SelColl();
    if (c >= 0) {
        int s = SelStack();
        Il2CppObject* stack = s >= 0 ? g_stacks[s].stack : nullptr;
        Il2CppObject* coll = g_colls[c].coll;
        std::vector<StackEntry> before = g_stacks;
        if (RunOnMain([&] { MT_LoadStacks(coll); }, 3000) && !SameStacks(before, g_stacks))
            FillItems(stack);
    }
    g_busy = false;
}

// ---------------------------------------------------------------- Options
enum { SEC_PLAYER, SEC_WORLD, SECTIONS };

struct Option {
    int id, section;
    const wchar_t* key;  // name in the settings
    const wchar_t* label;
    bool check;  // check box, otherwise a number, or a list if there is no unit
    double min, max;
    const wchar_t* unit;
    HWND h, hLabel, hUnit;

    bool List() const { return !check && !unit; }
};

static Option g_options[] = {
    {O_GOD, SEC_PLAYER, L"GodMode", L"God mode", true},
    {O_INVISIBLE, SEC_PLAYER, L"Invisible", L"Invisible to enemies", true},
    {O_NOWEAR, SEC_PLAYER, L"NoWear", L"Tools and weapons do not wear out", true},
    {O_INSTANT, SEC_PLAYER, L"InstantReload", L"Instant reload", true},
    {O_STAMINA, SEC_PLAYER, L"Stamina", L"Unlimited stamina", true},
    {O_HEADSHOT, SEC_PLAYER, L"Headshots", L"Kills count as headshots", true},
    {O_JUMP, SEC_PLAYER, L"JumpHeight", L"Jump height \u00D7", false, 1, 20, L""},
    {O_JUMPS, SEC_PLAYER, L"Jumps", L"Jumps in a row", false, 1, 99, L""},
    {O_SPEED, SEC_PLAYER, L"MoveSpeed", L"Movement speed \u00D7", false, 1, 10, L""},
    {O_GLIDE, SEC_PLAYER, L"GliderSpeed", L"Glider speed \u00D7", false, 1, 10, L""},
    {O_DEAL, SEC_PLAYER, L"DamageDealt", L"Damage dealt \u00D7", false, 1, 1000, L""},
    {O_TAKE, SEC_PLAYER, L"DamageTaken", L"Damage taken", false, 0, 100, L"%"},
    {O_RELOAD, SEC_PLAYER, L"ReloadSpeed", L"Reload speed \u00D7", false, 1, 20, L""},
    {O_MACHINE, SEC_WORLD, L"ProtectMachine", L"No damage from attacks", true},
    {O_WEAR, SEC_WORLD, L"NoMachineWear", L"Core components do not wear out", true},
    {O_TIME, SEC_WORLD, L"FreezeTime", L"Freeze time", true},
    {O_CALM, SEC_WORLD, L"NoNewZombies", L"No new zombies", true},
    {O_WEATHER, SEC_WORLD, L"Weather", L"Weather:", false, 0, 3, nullptr},
    {O_GEAR1, SEC_WORLD, L"MachineSpeed1", L"Gear 1 speed \u00D7", false, 0.1, 5, L""},
    {O_GEAR2, SEC_WORLD, L"MachineSpeed2", L"Gear 2 speed \u00D7", false, 0.1, 5, L""},
    {O_GEAR3, SEC_WORLD, L"MachineSpeed3", L"Gear 3 speed \u00D7", false, 0.1, 5, L""},
    {O_FUEL, SEC_WORLD, L"FuelConsumption", L"Fuel consumption", false, 0, 100, L"%"},
    {O_HEAT, SEC_WORLD, L"HeaterRadius", L"Heater radius \u00D7", false, 1, 50, L""},
};
static Extras g_extras;  // chosen values
static bool g_client;    // the player is not the host
static int g_potions;    // what a guest can do with the effects of potions, see MT_Potions

static bool HostOnly(int id) {
    switch (id) {
    case O_GOD:
        return !(g_potions & 1 << POTION_GOD);
    case O_INVISIBLE:
        return !(g_potions & 1 << POTION_INVISIBLE);
    case O_TAKE:
    case O_MACHINE:
    case O_WEAR:
    case O_GEAR1:
    case O_GEAR2:
    case O_GEAR3:
    case O_TIME:
    case O_CALM:
    case O_FUEL:
    case O_HEAT:
        return true;
    }
    return false;
}

// Values in use: what only the host can change stays off for others, but keeps its setting.
static Extras ActiveExtras() {
    Extras x = g_extras;
    x.guest = g_client;
    if (!g_client)
        return x;
    for (int i = 0; i < OPTIONS; i++)
        if (HostOnly(i))
            x.v[i] = kOff[i];
    if (x.v[O_WEATHER] == WEATHER_BLIZZARD)
        x.v[O_WEATHER] = WEATHER_GAME;
    return x;
}

static bool g_extrasRun;  // an option is or was active, so the game needs an update
static bool g_filling;    // a field is being set by code

static double OptionValue(const Option& o) {
    if (o.check)
        return SendMessageW(o.h, BM_GETCHECK, 0, 0) == BST_CHECKED;
    if (o.List())
        return std::max(0, (int)SendMessageW(o.h, CB_GETCURSEL, 0, 0));
    wchar_t t[16];
    GetWindowTextW(o.h, t, 16);
    for (wchar_t* c = t; *c; c++)
        if (*c == L',')
            *c = L'.';
    wchar_t* end = nullptr;
    double v = wcstod(t, &end);
    if (end == t)
        return kOff[o.id];
    v = std::min(std::max(v, o.min), o.max);
    return o.id == O_JUMPS ? std::floor(v) : v;
}

static std::wstring NumberText(double v) {
    wchar_t t[32];
    swprintf(t, 32, L"%g", std::round(v * 100) / 100);
    return t;
}

static void ShowOption(const Option& o, double v) {
    g_filling = true;
    if (o.check)
        SendMessageW(o.h, BM_SETCHECK, v != 0 ? BST_CHECKED : BST_UNCHECKED, 0);
    else if (o.List())
        SendMessageW(o.h, CB_SETCURSEL, (WPARAM)v, 0);
    else
        SetWindowTextW(o.h, NumberText(v).c_str());
    g_filling = false;
}

static void ReadOptions() {
    for (auto& o : g_options) {
        g_extras.v[o.id] = OptionValue(o);
        if (g_extras.On(o.id))
            g_extrasRun = true;
    }
}

static void UpdateExtras() {
    if (!g_extrasRun)
        return;
    Extras x = ActiveExtras();
    bool any = false;
    for (int i = 0; i < OPTIONS; i++)
        any = any || x.On(i);
    if (any)
        RunOnMain([&] { MT_Extras(x); }, 1000);
    else if (RunOnMain([] { MT_ExtrasOff(); }, 1000))
        g_extrasRun = false;
}

// ---------------------------------------------------------------- Layout and look
// The window has two panels: the content, which scrolls if the window is too small, and the status bar at the bottom.
// Controls get their places in Arrange(); nothing is placed in CreateControls().
static HDWP g_dwp;

static void Put(HWND h, int x, int y, int w, int ht) {
    if (g_dwp)
        g_dwp = DeferWindowPos(g_dwp, h, nullptr, x, y, w, ht, SWP_NOZORDER | SWP_NOACTIVATE | SWP_SHOWWINDOW);
}

static void Put(int id, int x, int y, int w, int ht) {
    Put(GetDlgItem(g_content, id), x, y, w, ht);
}

static void Hide(HWND h) {
    if (g_dwp)
        g_dwp = DeferWindowPos(g_dwp, h, nullptr, 0, 0, 0, 0,
                               SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOMOVE | SWP_NOSIZE | SWP_HIDEWINDOW);
}

// Returns the height of everything for this width; places the controls only if apply is set.
// tableH is the height of the inventory table; the other tables leave room for their buttons.
static int Arrange(int cw, int tableH, bool apply) {
    HDWP keep = g_dwp;
    if (!apply)
        g_dwp = nullptr;
    std::vector<Card> cards;
    const int M = S(16), P = S(18), G = S(14), HEAD = S(50), ROW = S(34), top = apply ? -g_scroll : 0;
    int y = top;
    // Title bar
    int bx = cw - M;
    for (int id : {(int)ID_RELOAD, (int)ID_DIAG, (int)ID_REFRESH}) {
        bx -= S(110);
        Put(id, bx, y + S(20), S(110), ROW);
        bx -= S(8);
    }
    bx -= S(142);
    Put(hLang, bx, y + S(24), S(136), S(200));
    if (cw >= S(960)) {
        bx -= S(66);
        Put(hNames, bx, y + S(28), S(60), S(20));
    } else
        Hide(hNames);  // no room for the label in a narrow window
    int tw = bx - M - S(12);
    Put(hTitle, M + S(2), y + S(12), tw, S(32));
    Put(hSub, M + S(3), y + S(44), tw, S(18));
    y += S(74);
    if (g_client) {
        cards.push_back({{M, y, cw - M, y + S(40)}, S(40), 0, 0, true});
        Put(hNotice, M + P, y + S(11), cw - 2 * M - 2 * P, S(20));
        y += S(40) + G;
    } else
        Hide(hNotice);
    // Tables: three cards side by side, or the third one below the others in a narrow window
    const bool wide = cw >= S(1080);
    const int iw = cw - 2 * M, w0 = wide ? (iw - 2 * G) * 36 / 100 : (iw - G) / 2, w2 = wide ? iw - 2 * G - 2 * w0 : iw,
              x1 = M + w0 + G;
    const int below = S(108), belowAdd = S(66), h2 = wide ? tableH : S(290);
    cards.push_back({{M, y, M + w0, y + HEAD + tableH}, HEAD, 0, 0});
    Put(hCollsTitle, M + P, y + S(14), S(186), S(24));
    Put(hCollSearch, M + S(210), y + S(13), w0 - S(210) - P, S(24));
    Put(hColls, M + 1, y + HEAD + 1, w0 - 2, tableH - S(8));

    cards.push_back({{x1, y, x1 + w0, y + HEAD + tableH}, HEAD, 0, 0});
    Put(hItemsTitle, x1 + P, y + S(14), S(60), S(24));
    Put(hItemsOf, x1 + P + S(64), y + S(18), w0 - 2 * P - S(64), S(18));
    Put(hItems, x1 + 1, y + HEAD + 1, w0 - 2, tableH - below);
    {
        int x = x1 + P, w = w0 - 2 * P, ry = y + HEAD + tableH - below + S(16), bw = (w - S(182) - S(8)) / 2,
            half = (w - S(8)) / 3;
        Put(hAmountLabel, x, ry + S(8), S(96), S(20));
        Put(hAmount, x + S(98), ry + S(5), S(74), S(24));
        Put(ID_SETAMOUNT, x + S(182), ry, bw, ROW);
        Put(ID_DELETE, x + S(190) + bw, ry, w - S(190) - bw, ROW);
        ry += ROW + S(8);
        Put(ID_REPAIR, x, ry, half, ROW);
        Put(ID_REPAIRALL, x + half + S(8), ry, w - half - S(8), ROW);
    }
    int x2 = wide ? x1 + w0 + G : M, y2 = wide ? y : y + HEAD + tableH + G;
    cards.push_back({{x2, y2, x2 + w2, y2 + HEAD + h2}, HEAD, 0, 0});
    Put(hDefsTitle, x2 + P, y2 + S(14), S(130), S(24));
    {
        int sx = S(wide ? 152 : 210);
        Put(hSearch, x2 + sx, y2 + S(13), w2 - sx - P, S(24));
    }
    Put(hDefs, x2 + 1, y2 + HEAD + 1, w2 - 2, h2 - belowAdd);
    {
        int x = x2 + P, w = std::min(w2 - 2 * P, S(420)), ry = y2 + HEAD + h2 - belowAdd + S(16),
            bw = (w - S(144) - S(8)) / 2;
        Put(hAddLabel, x, ry + S(8), S(60), S(20));
        Put(hAddAmount, x + S(62), ry + S(5), S(72), S(24));
        Put(ID_ADD, x + S(144), ry, bw, ROW);
        Put(ID_FIND, x + S(152) + bw, ry, w - S(152) - bw, ROW);
    }
    y = y2 + HEAD + h2 + G;
    // Foldable sections
    HWND parts[SECTIONS][6] = {{},
                               {hMachineHead, hMachineHint, GetDlgItem(g_content, ID_MACHINE), hZombieHead, hZombieHint,
                                GetDlgItem(g_content, ID_KILLALL)}};
    HWND tele[] = {hTeleport, GetDlgItem(g_content, ID_TELEPORT), hBlueprints, GetDlgItem(g_content, ID_BLUEPRINTS)};
    for (int k = 0; k < SECTIONS; k++) {
        const int head = S(48), x0 = M + P;
        int w = iw - 2 * P;
        Card c{{M, y, cw - M, y + head}, head, 0, 0};
        Put(hSection[k], M + 1, y + 1, iw - 2, head - 2);
        int b = y + head + S(14);
        if (g_open[k]) {
            int spawnEnd = 0;
            if (k == SEC_WORLD) {
                int half = iw / 2;
                c.line = M + half;
                for (int i = 0; i < 2; i++) {
                    int x = x0 + i * half, pw = half - 2 * P;
                    Put(parts[k][3 * i], x, b, pw, S(22));
                    Put(parts[k][3 * i + 1], x, b + S(26), pw, S(20));
                    Put(parts[k][3 * i + 2], x, b + S(54), std::min(S(210), pw), S(36));
                }
                b += S(104);
                // Spawning in the right half: button and number next to the other one if there is room, types below
                int x = x0 + half, pw = half - 2 * P, n = std::max(1, std::min(4, pw / S(145)));
                for (int i = 0; i < ZOMBIES; i++)
                    Put(hZombie[i], x + (i % n) * (pw / n), b + i / n * S(28), pw / n - S(6), S(24));
                spawnEnd = b + (ZOMBIES + n - 1) / n * S(28) + S(6);
                bool beside = pw >= S(560);
                int sx = beside ? x + S(218) : x, sy = beside ? b - S(50) : spawnEnd;
                Put(ID_SPAWN, sx, sy, S(190), S(36));
                Put(hSpawnLabel, sx + S(202), sy + S(9), S(60), S(20));
                Put(hSpawnCount, sx + S(264), sy + S(6), S(54), S(24));
                if (!beside)
                    spawnEnd += S(44);
                for (auto& o : g_options)
                    if (o.id == O_CALM)
                        Put(o.h, x, spawnEnd + S(2), pw, S(24));
                spawnEnd += S(34);
                w = half - 2 * P;
            }
            // Check boxes first, then the numbers, each in as many columns as fit
            const int lw = k == SEC_WORLD ? S(114) : S(132);  // three numbers have to fit into the left half
            for (bool check : {true, false}) {
                int n = std::max(1, std::min(k == SEC_WORLD ? 3 : 5, w / (check ? S(250) : lw + S(74)))), i = 0;
                for (auto& o : g_options) {
                    if (o.section != k || o.check != check || o.id == O_CALM || o.id == O_TIME || o.List())
                        continue;
                    int x = x0 + (i % n) * (w / n), yy = b + i / n * S(check ? 28 : 34);
                    i++;
                    if (check)
                        Put(o.h, x, yy, w / n - S(8), S(24));
                    else {
                        Put(o.hLabel, x, yy + S(6), lw - S(2), S(20));
                        Put(o.h, x + lw, yy + S(2), S(50), S(24));
                        Put(o.hUnit, x + lw + S(54), yy + S(6), S(18), S(20));
                    }
                }
                if (i)
                    b += (i + n - 1) / n * S(check ? 28 : 34) + S(6);
            }
            if (k == SEC_PLAYER)
                for (int i : {0, 2}) {
                    Put(tele[i + 1], x0, b + S(2), S(240), S(36));
                    Put(tele[i], x0 + S(254), b + S(11), w - S(254), S(20));
                    b += S(44);
                }
            b = std::max(b, spawnEnd);
            c.lineEnd = b - S(4);
            if (k == SEC_WORLD) {
                const int half = iw / 2;
                b += S(8);
                Put(hTimeLabel, x0, b + S(8), S(84), S(20));
                int x = x0 + S(86);
                for (int id : {(int)ID_DAY, (int)ID_DUSK, (int)ID_NIGHT}) {
                    Put(id, x, b, S(86), S(34));
                    x += S(92);
                }
                Put(hMiddle, x + S(8), b + S(5), S(112), S(24));
                for (auto& o : g_options)
                    if (o.id == O_TIME)
                        Put(o.h, x + S(122), b + S(5), S(126), S(24));
                bool beside = half - 2 * P >= S(612);  // the weather in the right half if there is room
                x = beside ? x0 + half : x0;
                if (!beside)
                    b += S(42);
                for (auto& o : g_options)
                    if (o.List()) {
                        Put(o.hLabel, x, b + S(8), S(84), S(20));
                        Put(o.h, x + S(86), b + S(5), S(206), S(200));
                    }
                b += S(42);
            }
            c.r.bottom = b + S(8);
        } else {
            for (HWND h : parts[k])
                if (h)
                    Hide(h);
            if (k == SEC_WORLD) {
                for (HWND h : hZombie)
                    Hide(h);
                for (HWND h : {hSpawnLabel, hSpawnCount, hTimeLabel, hMiddle})
                    Hide(h);
                for (int id : {(int)ID_SPAWN, (int)ID_DAY, (int)ID_DUSK, (int)ID_NIGHT})
                    Hide(GetDlgItem(g_content, id));
            }
            for (auto& o : g_options)
                if (o.section == k)
                    for (HWND h : {o.h, o.hLabel, o.hUnit})
                        if (h)
                            Hide(h);
            if (k == SEC_PLAYER)
                for (HWND h : tele)
                    Hide(h);
        }
        cards.push_back(c);
        y = c.r.bottom + S(12);
    }
    int total = y + S(4) - top;
    if (apply)
        g_cards = cards;
    else
        g_dwp = keep;
    return total;
}

// The columns fill the table and keep the proportions the user gave them.
static void ReadColumns(Table& t) {
    int sum = 0;
    for (int p : t.px)
        sum += p;
    if (!sum)
        return;
    double all = 0;
    for (double s : t.share)
        all += s;
    for (size_t i = 0; i < t.px.size(); i++) {
        int w = ListView_GetColumnWidth(t.h, (int)i);
        if (w != t.px[i]) {
            t.share[i] = w * all / sum;
            t.px[i] = w;
        }
    }
}

static void FitColumns(Table& t) {
    RECT rc;
    GetWindowRect(t.h, &rc);
    int w = rc.right - rc.left - GetSystemMetrics(SM_CXVSCROLL) - S(2);
    t.px.assign(t.share.size(), 0);
    for (size_t i = 0; i < t.share.size(); i++) {
        t.px[i] = std::max(S(24), (int)(t.share[i] * w));
        ListView_SetColumnWidth(t.h, (int)i, t.px[i]);
    }
}

static void Layout() {
    static bool inside;
    if (!hSection[SECTIONS - 1] || inside)
        return;
    RECT rc;
    GetClientRect(g_wnd, &rc);
    if (rc.right <= 0 || rc.bottom <= 0)
        return;  // minimized
    inside = true;
    int barH = S(46);
    MoveWindow(g_bar, 0, rc.bottom - barH, rc.right, barH, TRUE);
    MoveWindow(g_content, 0, 0, rc.right, std::max(0, (int)rc.bottom - barH), TRUE);
    MoveWindow(hStatus, S(18), S(14), rc.right - S(240), S(20), TRUE);
    MoveWindow(GetDlgItem(g_bar, ID_RESET), rc.right - S(206), S(8), S(190), S(30), TRUE);
    int tableH = 0;
    for (int pass = 0; pass < 2; pass++) {  // the scroll bar takes width, so measure again once it shows
        RECT cr;
        GetClientRect(g_content, &cr);
        int fixed = Arrange(cr.right, 0, false);
        tableH = std::max(S(230), (int)cr.bottom - fixed);
        g_contentH = fixed + tableH;
        g_scroll = std::max(0, std::min(g_scroll, g_contentH - (int)cr.bottom));
        SCROLLINFO si{};
        si.cbSize = sizeof(si);
        si.fMask = SIF_RANGE | SIF_PAGE | SIF_POS;
        si.nMax = g_contentH - 1;
        si.nPage = (UINT)std::max(1L, cr.bottom);
        si.nPos = g_scroll;
        SetScrollInfo(g_content, SB_VERT, &si, TRUE);
    }
    RECT cr;
    GetClientRect(g_content, &cr);
    for (Table* t : {&g_tColls, &g_tItems, &g_tDefs})
        ReadColumns(*t);
    g_dwp = BeginDeferWindowPos(140);
    Arrange(cr.right, tableH, true);
    if (g_dwp)
        EndDeferWindowPos(g_dwp);
    g_dwp = nullptr;
    for (Table* t : {&g_tColls, &g_tItems, &g_tDefs})
        FitColumns(*t);
    RedrawWindow(g_content, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
    inside = false;
}

static void PaintPanel(HWND h, HDC dc) {
    RECT r;
    GetClientRect(h, &r);
    FillRect(dc, &r, h == g_bar ? g_cardBrush : g_bgBrush);
    HPEN line = CreatePen(PS_SOLID, 1, C_LINE);
    HGDIOBJ op = SelectObject(dc, line);
    if (h == g_bar) {
        MoveToEx(dc, 0, 0, nullptr);
        LineTo(dc, r.right, 0);
    } else {
        HGDIOBJ ob = SelectObject(dc, g_cardBrush);
        for (auto& c : g_cards) {
            SelectObject(dc, c.notice ? g_noticeBrush : g_cardBrush);
            RoundRect(dc, c.r.left, c.r.top, c.r.right, c.r.bottom, S(14), S(14));
            if (c.r.bottom - c.r.top <= c.head + 2)
                continue;
            MoveToEx(dc, c.r.left + 1, c.r.top + c.head, nullptr);
            LineTo(dc, c.r.right - 1, c.r.top + c.head);
            if (c.line) {
                MoveToEx(dc, c.line, c.r.top + c.head + S(18), nullptr);
                LineTo(dc, c.line, c.lineEnd);
            }
        }
        SelectObject(dc, ob);
    }
    SelectObject(dc, op);
    DeleteObject(line);
}

static void Scroll(int to) {
    RECT cr;
    GetClientRect(g_content, &cr);
    int old = g_scroll;
    g_scroll = std::max(0, std::min(to, g_contentH - (int)cr.bottom));
    if (g_scroll != old)
        Layout();
}

static LRESULT CALLBACK PanelProc(HWND h, UINT m, WPARAM wp, LPARAM lp) {
    switch (m) {
    case WM_COMMAND:
    case WM_NOTIFY:
    case WM_DRAWITEM:
        return SendMessageW(g_wnd, m, wp, lp);
    case WM_CTLCOLORSTATIC:
    case WM_CTLCOLORBTN: {
        HWND c = (HWND)lp;
        if (c == hNotice) {
            SetBkColor((HDC)wp, C_NOTICE);
            SetTextColor((HDC)wp, C_TEXT);
            return (LRESULT)g_noticeBrush;
        }
        bool bg = g_onBg.count(c) > 0;
        SetBkColor((HDC)wp, bg ? C_BG : C_CARD);
        SetTextColor((HDC)wp, g_muted.count(c) ? C_MUTED : C_TEXT);
        return (LRESULT)(bg ? g_bgBrush : g_cardBrush);
    }
    case WM_ERASEBKGND:
        return 1;
    case WM_PRINTCLIENT:
        PaintPanel(h, (HDC)wp);
        return 0;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(h, &ps);
        RECT r;
        GetClientRect(h, &r);
        HDC mem = CreateCompatibleDC(dc);
        HBITMAP bmp = CreateCompatibleBitmap(dc, std::max(1L, r.right), std::max(1L, r.bottom));
        HGDIOBJ ob = SelectObject(mem, bmp);
        PaintPanel(h, mem);
        BitBlt(dc, 0, 0, r.right, r.bottom, mem, 0, 0, SRCCOPY);
        SelectObject(mem, ob);
        DeleteObject(bmp);
        DeleteDC(mem);
        EndPaint(h, &ps);
        return 0;
    }
    case WM_VSCROLL: {
        SCROLLINFO si{};
        si.cbSize = sizeof(si);
        si.fMask = SIF_ALL;
        GetScrollInfo(h, SB_VERT, &si);
        int p = g_scroll;
        switch (LOWORD(wp)) {
        case SB_LINEUP:
            p -= S(40);
            break;
        case SB_LINEDOWN:
            p += S(40);
            break;
        case SB_PAGEUP:
            p -= (int)si.nPage;
            break;
        case SB_PAGEDOWN:
            p += (int)si.nPage;
            break;
        case SB_THUMBTRACK:
        case SB_THUMBPOSITION:
            p = si.nTrackPos;
            break;
        case SB_TOP:
            p = 0;
            break;
        case SB_BOTTOM:
            p = si.nMax;
            break;
        }
        Scroll(p);
        return 0;
    }
    case WM_MOUSEWHEEL:
        if (h == g_content) {
            Scroll(g_scroll - GET_WHEEL_DELTA_WPARAM(wp) * S(60) / WHEEL_DELTA);
            return 0;
        }
        break;
    }
    return DefWindowProcW(h, m, wp, lp);
}

static HWND g_hot;  // button under the mouse

static LRESULT CALLBACK ButtonProc(HWND h, UINT m, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR) {
    if (m == WM_MOUSEMOVE && g_hot != h) {
        g_hot = h;
        InvalidateRect(h, nullptr, FALSE);
        TRACKMOUSEEVENT t{};
        t.cbSize = sizeof(t);
        t.dwFlags = TME_LEAVE;
        t.hwndTrack = h;
        TrackMouseEvent(&t);
    }
    if (m == WM_MOUSELEAVE) {
        if (g_hot == h)
            g_hot = nullptr;
        InvalidateRect(h, nullptr, FALSE);
    }
    if (m == WM_ERASEBKGND)
        return 1;
    if (m == WM_NCDESTROY)
        pRemoveWindowSubclass(h, ButtonProc, id);
    return pDefSubclassProc(h, m, wp, lp);
}

static std::wstring SectionSummary(int k) {
    const Extras x = ActiveExtras();
    int n = 0;
    for (auto& o : g_options)
        n += o.section == k && x.On(o.id);
    std::wstring s = g_client ? T(L"Greyed out: only for the host") : L"";
    if (n)
        s += (s.empty() ? L"" : L" \u00B7 ") + std::to_wstring(n) + T(L" active");
    return s;
}

// Rounded buttons: blue for the main actions, white for the rest; the title of the section has an arrow.
static void DrawButton(DRAWITEMSTRUCT* d) {
    int id = (int)d->CtlID;
    HDC dc = d->hDC;
    RECT r = d->rcItem;
    bool down = d->itemState & ODS_SELECTED;
    bool hot = g_hot == d->hwndItem, off = d->itemState & ODS_DISABLED;
    wchar_t text[128] = L"";
    GetWindowTextW(d->hwndItem, text, 128);
    FillRect(dc, &r, g_onBg.count(d->hwndItem) ? g_bgBrush : g_cardBrush);
    SetBkMode(dc, TRANSPARENT);
    if (id >= ID_SECTION && id < ID_SECTION + SECTIONS) {
        int k = id - ID_SECTION;
        if (hot || down) {
            HBRUSH b = CreateSolidBrush(down ? C_DOWN : C_HOT);
            HGDIOBJ ob = SelectObject(dc, b), op = SelectObject(dc, GetStockObject(NULL_PEN));
            RoundRect(dc, r.left + S(4), r.top + S(4), r.right - S(4) + 1, r.bottom - S(4) + 1, S(10), S(10));
            SelectObject(dc, ob);
            SelectObject(dc, op);
            DeleteObject(b);
        }
        int cx = r.left + S(26), cy = (r.top + r.bottom) / 2, a = S(5);
        POINT q[3];
        if (g_open[k]) {
            q[0] = {cx - a, cy - a / 2};
            q[1] = {cx + a, cy - a / 2};
            q[2] = {cx, cy + a / 2 + 1};
        } else {
            q[0] = {cx - a / 2, cy - a};
            q[1] = {cx - a / 2, cy + a};
            q[2] = {cx + a / 2 + 1, cy};
        }
        HBRUSH b = CreateSolidBrush(C_MUTED);
        HPEN n = CreatePen(PS_SOLID, 1, C_MUTED);
        HGDIOBJ ob = SelectObject(dc, b), op = SelectObject(dc, n);
        Polygon(dc, q, 3);
        SelectObject(dc, ob);
        SelectObject(dc, op);
        DeleteObject(b);
        DeleteObject(n);
        RECT t = r;
        t.left += S(44);
        SelectObject(dc, g_fontSec);
        SetTextColor(dc, C_TEXT);
        DrawTextW(dc, text, -1, &t, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        t.right -= S(20);
        SelectObject(dc, g_font);
        SetTextColor(dc, C_MUTED);
        DrawTextW(dc, SectionSummary(k).c_str(), -1, &t, DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    } else {
        bool on = !off && (id == ID_SETAMOUNT || id == ID_ADD || id == ID_TELEPORT || id == ID_BLUEPRINTS ||
                           id == ID_SPAWN || id == ID_MACHINE || id == ID_KILLALL);
        COLORREF fill = off  ? C_BG
                        : on ? (down  ? C_ACCENT_DOWN
                                : hot ? C_ACCENT_HOT
                                      : C_ACCENT)
                             : (down  ? C_DOWN
                                : hot ? C_HOT
                                      : C_CARD);
        HPEN pen = CreatePen(PS_SOLID, 1, off ? C_LINE : on ? fill : hot ? RGB(140, 170, 205) : RGB(200, 205, 212));
        HBRUSH br = CreateSolidBrush(fill);
        HGDIOBJ op = SelectObject(dc, pen), ob = SelectObject(dc, br);
        RoundRect(dc, r.left, r.top, r.right, r.bottom, S(12), S(12));
        SelectObject(dc, op);
        SelectObject(dc, ob);
        DeleteObject(pen);
        DeleteObject(br);
        SelectObject(dc, on ? g_fontBold : g_font);
        SetTextColor(dc, off ? C_DISABLED : on ? RGB(255, 255, 255) : C_TEXT);
        RECT t = r;
        InflateRect(&t, -S(6), 0);
        DrawTextW(dc, text, -1, &t, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
    }
    if ((d->itemState & ODS_FOCUS) && !(d->itemState & ODS_NOFOCUSRECT)) {
        RECT f = r;
        InflateRect(&f, -S(4), -S(4));
        DrawFocusRect(dc, &f);
    }
}

// Controls with a translatable caption (English source text) for switching the UI language.
static std::vector<std::pair<HWND, const wchar_t*>> g_captions;
static bool g_appliedDe = false;

static HWND MakeCtl(const wchar_t* cls, const wchar_t* text, DWORD style, int id = 0, HFONT font = nullptr,
                    DWORD ex = 0, HWND parent = nullptr) {
    HWND c = CreateWindowExW(ex, cls, L"", WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | style, 0, 0, 10, 10,
                             parent ? parent : g_content, (HMENU)(INT_PTR)id, g_self, nullptr);
    if (*text)
        g_captions.push_back({c, text});
    SendMessageW(c, WM_SETFONT, (WPARAM)(font ? font : g_font), TRUE);
    return c;
}

static HWND Label(const wchar_t* text, HFONT font = nullptr, bool muted = false) {
    HWND h = MakeCtl(L"STATIC", text, SS_LEFT | SS_NOPREFIX | SS_ENDELLIPSIS, 0, font);
    if (muted)
        g_muted.insert(h);
    return h;
}

static HWND Edit(int id, DWORD style) {
    return MakeCtl(L"EDIT", L"", style | ES_AUTOHSCROLL | WS_TABSTOP, id, nullptr, WS_EX_CLIENTEDGE);
}

static HWND Button(const wchar_t* text, int id, HWND parent = nullptr) {
    HWND h = MakeCtl(L"BUTTON", text, BS_OWNERDRAW | WS_TABSTOP, id, nullptr, 0, parent);
    pSetWindowSubclass(h, ButtonProc, 1, 0);
    return h;
}

static HWND MakeTable(Table& t, int id) {
    t.h = MakeCtl(WC_LISTVIEWW, L"", LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS | WS_TABSTOP, id);
    if (pSetWindowTheme)
        pSetWindowTheme(t.h, L"Explorer", nullptr);
    ListView_SetExtendedListViewStyle(t.h, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER);
    std::wstring key = t.key;
    t.sort = IniInt(key + L"SortBy", -1);
    t.down = IniInt(key + L"SortDown", 0) != 0;
    if (t.sort >= (int)t.titles.size())
        t.sort = -1;
    for (int i = 0; i < (int)t.titles.size(); i++) {
        t.share[i] =
            std::min(std::max(IniInt(key + L"Column" + std::to_wstring(i), (int)(t.share[i] * 1000)), 20), 3000) /
            1000.0;
        LVCOLUMNW c{};
        c.mask = LVCF_WIDTH | LVCF_TEXT;
        c.cx = 50;
        c.pszText = (LPWSTR)L" ";  // Windows never shows the title of a column created without text
        ListView_InsertColumn(t.h, i, &c);
    }
    return t.h;
}

static void FillWeather(HWND h) {
    int sel = (int)SendMessageW(h, CB_GETCURSEL, 0, 0);
    SendMessageW(h, CB_RESETCONTENT, 0, 0);
    for (const wchar_t* t : {L"As in game", L"Always clear", L"Always rain",
                             g_client ? L"Always blizzard (host only)" : L"Always blizzard"})
        SendMessageW(h, CB_ADDSTRING, 0, (LPARAM)T(t));
    SendMessageW(h, CB_SETCURSEL, std::max(sel, 0), 0);
}

static void CreateControls() {
    hTitle = Label(L"Survival Machine Trainer", g_fontTitle);
    hSub = Label(L"", nullptr, true);
    SetWindowTextW(hSub, (std::wstring(L"Survival Machine \u00B7 ") + VERSION).c_str());
    hNames = MakeCtl(L"STATIC", L"Language:", SS_RIGHT);
    hLang = MakeCtl(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, ID_LANG);
    for (HWND h : {hTitle, hSub, hNames, Button(L"Refresh", ID_REFRESH), Button(L"Diagnostics", ID_DIAG),
                   Button(L"Reload", ID_RELOAD)})
        g_onBg.insert(h);

    hNotice = Label(L"You are not the host of this game. The greyed out options only work for the host.");

    hCollsTitle = Label(L"Inventories and storage", g_fontSec);
    hCollSearch = Edit(ID_COLLSEARCH, 0);
    hColls = MakeTable(g_tColls, ID_COLLS);

    hItemsTitle = Label(L"Items", g_fontSec);
    hItemsOf = Label(L"", nullptr, true);
    hItems = MakeTable(g_tItems, ID_ITEMS);
    hAmountLabel = Label(L"New amount:");
    hAmount = Edit(ID_AMOUNT, ES_NUMBER);
    Button(L"Set amount", ID_SETAMOUNT);
    Button(L"Delete", ID_DELETE);
    Button(L"Repair", ID_REPAIR);
    Button(L"Repair all in this inventory", ID_REPAIRALL);

    hDefsTitle = Label(L"Add items", g_fontSec);
    hSearch = Edit(ID_SEARCH, 0);
    hDefs = MakeTable(g_tDefs, ID_DEFS);
    hAddLabel = Label(L"Amount:");
    hAddAmount = Edit(ID_ADDAMOUNT, ES_NUMBER);
    SetWindowTextW(hAddAmount, L"1");
    Button(L"Add", ID_ADD);
    Button(L"Find", ID_FIND);

    hMachineHead = Label(L"Machine", g_fontBold);
    hMachineHint = Label(L"Repairs all damaged parts without using material.", nullptr, true);
    Button(L"Repair machine", ID_MACHINE);
    hZombieHead = Label(L"Zombies", g_fontBold);
    hZombieHint = Label(L"Kills all zombies nearby and credits them to you.", nullptr, true);
    Button(L"Kill all zombies", ID_KILLALL);
    hStatus = MakeCtl(L"STATIC", L"", SS_LEFT | SS_NOPREFIX | SS_ENDELLIPSIS, 0, nullptr, 0, g_bar);
    Button(L"Reset all options", ID_RESET, g_bar);
    for (int i = 0; i < ZOMBIES; i++) {
        hZombie[i] = MakeCtl(L"BUTTON", kZombies[i].label, BS_AUTOCHECKBOX | WS_TABSTOP, ID_ZOMBIE + i);
        SendMessageW(hZombie[i], BM_SETCHECK,
                     IniInt(std::wstring(L"Spawn") + kZombies[i].key, 1) ? BST_CHECKED : BST_UNCHECKED, 0);
    }
    hSpawnLabel = Label(L"Number:");
    hSpawnCount = Edit(ID_SPAWNCOUNT, ES_NUMBER | ES_CENTER);
    SendMessageW(hSpawnCount, EM_SETLIMITTEXT, 3, 0);
    SetWindowTextW(hSpawnCount,
                   std::to_wstring(std::min(std::max(IniInt(L"SpawnCount", SPAWN_DEFAULT), 1), MAX_SPAWN)).c_str());
    Button(L"Spawn zombies", ID_SPAWN);
    hTimeLabel = Label(L"Time of day:");
    Button(L"Day", ID_DAY);
    Button(L"Dusk", ID_DUSK);
    Button(L"Night", ID_NIGHT);
    hMiddle = MakeCtl(L"BUTTON", L"To the middle", BS_AUTOCHECKBOX | WS_TABSTOP, ID_MIDDLE);
    SendMessageW(hMiddle, BM_SETCHECK, IniInt(L"TimeMiddle", 0) ? BST_CHECKED : BST_UNCHECKED, 0);
    Button(L"Teleport to the machine", ID_TELEPORT);
    hTeleport = Label(L"Works like \u201CUnstuck\u201D in the menu of the game, after 5 seconds.", nullptr, true);
    Button(L"Unlock all blueprints", ID_BLUEPRINTS);
    hBlueprints = Label(L"Permanently and for all players, only as host.", nullptr, true);
    for (auto& o : g_options) {
        int id = ID_OPTION + o.id;
        if (o.check)
            o.h = MakeCtl(L"BUTTON", o.label, BS_AUTOCHECKBOX | WS_TABSTOP, id);
        else if (o.List()) {
            o.hLabel = Label(o.label);
            o.h = MakeCtl(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, id);
            FillWeather(o.h);
        } else {
            o.hLabel = Label(o.label);
            o.h = Edit(id, ES_CENTER);
            o.hUnit = Label(o.unit);
            SendMessageW(o.h, EM_SETLIMITTEXT, 7, 0);
        }
        std::wstring saved = IniStr(o.key);
        ShowOption(o, saved.empty()
                          ? kOff[o.id]
                          : std::min(std::max(_wtof(saved.c_str()), o.check ? 0 : o.min), o.check ? 1 : o.max));
    }
    ReadOptions();
    for (int k = 0; k < SECTIONS; k++) {
        g_open[k] = IniInt(L"SectionOpen" + std::to_wstring(k), 1) != 0;
        hSection[k] = Button(k == SEC_PLAYER ? L"Player and weapons" : L"Machine, zombies and time", ID_SECTION + k);
    }
    ApplyUiLanguage(true);
    {
        int n = IniInt(L"Names", 0);
        SendMessageW(hLang, CB_SETCURSEL, n > 0 && n < 3 ? n : 0, 0);
    }
}

static void ApplyUiLanguage(bool force) {
    if (!force && g_appliedDe == g_uiDe)
        return;
    g_appliedDe = g_uiDe;
    for (auto& c : g_captions)
        SetWindowTextW(c.first, T(c.second));
    SendMessageW(hCollSearch, EM_SETCUEBANNER, TRUE, (LPARAM)T(L"Search \u2026"));
    SendMessageW(hSearch, EM_SETCUEBANNER, TRUE, (LPARAM)T(L"Search name or ID \u2026"));
    for (Table* t : {&g_tColls, &g_tItems, &g_tDefs})
        SetHeaders(*t);
    int sel = (int)SendMessageW(hLang, CB_GETCURSEL, 0, 0);
    SendMessageW(hLang, CB_RESETCONTENT, 0, 0);
    for (const wchar_t* t : {L"As in game", L"German", L"English"})
        SendMessageW(hLang, CB_ADDSTRING, 0, (LPARAM)T(t));
    SendMessageW(hLang, CB_SETCURSEL, sel < 0 ? 0 : sel, 0);
    for (auto& o : g_options)
        if (o.List())
            FillWeather(o.h);
    ShowItemsOf();
    RedrawWindow(g_content, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
}

// Greys out what only the host can do.
static void SetClient(bool client, int potions = 0) {
    if (client == g_client && potions == g_potions)
        return;
    g_client = client;
    g_potions = potions;
    std::vector<HWND> all{hTimeLabel, hMiddle, hSpawnLabel, hSpawnCount};
    for (int id : {(int)ID_BLUEPRINTS, (int)ID_SPAWN, (int)ID_DAY, (int)ID_DUSK, (int)ID_NIGHT})
        all.push_back(GetDlgItem(g_content, id));
    all.insert(all.end(), hZombie, hZombie + ZOMBIES);
    for (auto& o : g_options) {
        for (HWND h : {o.h, o.hLabel, o.hUnit})
            if (h) {
                if (HostOnly(o.id))
                    all.push_back(h);
                else
                    EnableWindow(h, TRUE);
            }
        if (o.List())
            FillWeather(o.h);
    }
    if (client && std::find(all.begin(), all.end(), GetFocus()) != all.end())
        SetFocus(g_wnd);  // a disabled field would keep the keyboard
    for (HWND h : all)
        EnableWindow(h, !client);
    ReadOptions();  // options that were off start again
    Layout();       // shows or hides the notice
    for (HWND s : hSection)
        InvalidateRect(s, nullptr, FALSE);
}

static void UpdateClient() {
    bool client = false;
    int potions = 0;
    if (RunOnMain(
            [&] {
                client = MT_IsClient();
                if (client)
                    potions = MT_Potions();
            },
            1000))
        SetClient(client, potions);
}

static void SaveWindow() {
    for (Table* t : {&g_tColls, &g_tItems, &g_tDefs}) {
        ReadColumns(*t);
        for (size_t i = 0; i < t->share.size(); i++)
            IniSet(std::wstring(t->key) + L"Column" + std::to_wstring(i), (int)(t->share[i] * 1000 + 0.5));
    }
    RECT r;
    if (IsIconic(g_wnd) || IsZoomed(g_wnd) || !GetWindowRect(g_wnd, &r))
        return;
    IniSet(L"WindowX", r.left);
    IniSet(L"WindowY", r.top);
    IniSet(L"WindowW", r.right - r.left);
    IniSet(L"WindowH", r.bottom - r.top);
}

// ---------------------------------------------------------------- Actions
struct BusyGuard {
    bool prev;

    BusyGuard() : prev(g_busy) { g_busy = true; }

    ~BusyGuard() { g_busy = prev; }
};

static void ChangeStack(bool remove) {
    int c = SelColl(), s = SelStack();
    if (c < 0 || s < 0) {
        SetStatus(T(L"Please select an inventory and an item first."));
        return;
    }
    Il2CppObject* coll = g_colls[c].coll;
    Il2CppObject* st = g_stacks[s].stack;
    std::wstring res;
    if (remove) {
        std::wstring q = T(L"Really delete \u201C") + CellText(g_tItems, s, 0) + T(L"\u201D from this inventory?");
        if (MessageBoxW(g_wnd, q.c_str(), T(L"Delete item"), MB_YESNO | MB_ICONQUESTION) != IDYES)
            return;
        if (!RunOnMain([&] { res = MT_Delete(coll, st); }))
            res = T(L"Game not responding.");
    } else {
        bool ok;
        int v = ReadInt(hAmount, ok);
        if (!ok) {
            SetStatus(T(L"Please enter a number between 0 and 1,000,000."));
            return;
        }
        if (!RunOnMain([&] { res = (v == 0) ? MT_Delete(coll, st) : MT_SetAmount(coll, st, v); }))
            res = T(L"Game not responding.");
    }
    ReloadStacks(true);
    SetStatus(res);
}

static void RepairItems(bool all) {
    int c = SelColl(), s = SelStack();
    if (c < 0) {
        SetStatus(T(L"Please select an inventory first."));
        return;
    }
    if (!all && s < 0) {
        SetStatus(T(L"Please select an item."));
        return;
    }
    Il2CppObject* coll = g_colls[c].coll;
    Il2CppObject* stack = all ? nullptr : g_stacks[s].stack;
    std::wstring res;
    if (!RunOnMain([&] { res = MT_Repair(coll, stack); }))
        res = T(L"Game not responding.");
    ReloadStacks(true);
    SetStatus(res);
}

static void AddItem() {
    int c = SelColl(), d = SelEntry(g_tDefs);
    if (c < 0 || d < 0) {
        SetStatus(T(L"Please select an inventory on the left and an item on the right."));
        return;
    }
    bool ok;
    int v = ReadInt(hAddAmount, ok);
    if (!ok || v == 0) {
        SetStatus(T(L"Please enter an amount between 1 and 1,000,000."));
        return;
    }
    Il2CppObject* coll = g_colls[c].coll;
    Il2CppObject* def = g_defs[d].def;
    std::wstring res;
    if (!RunOnMain([&] { res = MT_AddNew(coll, def, v); }))
        res = T(L"Game not responding.");
    ReloadStacks(true);
    SetStatus(res);
}

static void FindItem() {
    int d = SelEntry(g_tDefs);
    if (d < 0) {
        SetStatus(T(L"Please select an item on the right."));
        return;
    }
    Il2CppObject* def = g_defs[d].def;
    std::wstring res;
    if (!RunOnMain([&] { res = MT_Find(def); }, 60000))
        res = T(L"Game not responding.");
    g_findActive = !g_found.empty();
    SetWindowTextW(hCollSearch, L"");
    FillColls(nullptr, true);
    ReloadStacks();
    SetStatus(res);
}

// Zombies appear two at a time, so that the game does not stutter.
static int g_spawnLeft, g_spawned;

static void SpawnZombies() {
    bool ok;
    int n = ReadInt(hSpawnCount, ok);
    if (!ok || n < 1 || n > MAX_SPAWN) {
        SetStatus(T(L"Please enter a number of zombies between 1 and 100."));
        return;
    }
    g_spawnLeft = n;
    g_spawned = 0;
}

static void SpawnStep() {
    if (!g_spawnLeft)
        return;
    std::vector<int> types;
    for (int i = 0; i < ZOMBIES; i++)
        if (SendMessageW(hZombie[i], BM_GETCHECK, 0, 0) == BST_CHECKED)
            types.push_back(kZombies[i].type);
    if (types.empty()) {
        g_spawnLeft = 0;
        SetStatus(T(L"Please tick at least one type of zombie."));
        return;
    }
    int want = std::min(g_spawnLeft, 2), done = 0;
    std::wstring problem;
    if (!RunOnMain([&] { done = MT_SpawnZombies(want, types, problem); }, 5000))
        problem = T(L"Game not responding.");
    g_spawned += done;
    g_spawnLeft = problem.empty() ? g_spawnLeft - want : 0;
    SetStatus((g_spawned || problem.empty() ? std::to_wstring(g_spawned) + T(L" zombies spawned. ") : L"") + problem);
}

// Options and the choice of zombies; the window, its tables and the language stay as they are.
static void ResetOptions() {
    if (MessageBoxW(g_wnd, T(L"Reset all options to their default values?"), T(L"Reset all options"),
                    MB_YESNO | MB_ICONQUESTION) != IDYES)
        return;
    g_spawnLeft = 0;
    for (auto& o : g_options) {
        ShowOption(o, kOff[o.id]);
        IniSet(o.key, NumberText(kOff[o.id]));
    }
    ReadOptions();  // UpdateExtras() then restores the values of the game
    for (int i = 0; i < ZOMBIES; i++) {
        SendMessageW(hZombie[i], BM_SETCHECK, BST_CHECKED, 0);
        IniSet(std::wstring(L"Spawn") + kZombies[i].key, 1);
    }
    SetWindowTextW(hSpawnCount, std::to_wstring(SPAWN_DEFAULT).c_str());
    IniSet(L"SpawnCount", SPAWN_DEFAULT);
    SendMessageW(hMiddle, BM_SETCHECK, BST_UNCHECKED, 0);
    IniSet(L"TimeMiddle", 0);
    for (HWND s : hSection)
        InvalidateRect(s, nullptr, FALSE);
    SetStatus(T(L"All options are back to their default values."));
}

static void ChooseNames() {
    int lang = (int)SendMessageW(hLang, CB_GETCURSEL, 0, 0);
    IniSet(L"Names", lang);
    int c = SelColl();
    Il2CppObject* coll = c >= 0 ? g_colls[c].coll : nullptr;
    SetStatus(T(L"Loading names \u2026"));
    std::wstring res;
    if (!RunOnMain([&] { res = MT_SetLanguage(lang); }, 60000))
        res = T(L"Game not responding.");
    g_findActive = false;
    ApplyUiLanguage();
    FillColls(coll);
    FillDefs();
    ReloadStacks(true);
    SetStatus(res);
}

static LRESULT CALLBACK TrainerProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_CREATE:
        g_wnd = h;
        g_content = CreateWindowExW(WS_EX_CONTROLPARENT, L"SMTrainerPanel", L"",
                                    WS_CHILD | WS_VISIBLE | WS_VSCROLL | WS_CLIPCHILDREN, 0, 0, 10, 10, h, nullptr,
                                    g_self, nullptr);
        g_bar = CreateWindowExW(WS_EX_CONTROLPARENT, L"SMTrainerPanel", L"", WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN, 0,
                                0, 10, 10, h, nullptr, g_self, nullptr);
        CreateControls();
        SetTimer(h, START_TIMER, 100, nullptr);
        SetTimer(h, AUTO_TIMER, AUTO_INTERVAL_MS, nullptr);
        SetTimer(h, EXTRAS_TIMER, 100, nullptr);
        return 0;
    case WM_SIZE:
        Layout();
        return 0;
    case WM_GETMINMAXINFO: {
        MINMAXINFO* mm = (MINMAXINFO*)lp;
        MONITORINFO mi{};
        mi.cbSize = sizeof(mi);
        int w = S(840), ht = S(480);
        if (GetMonitorInfoW(MonitorFromWindow(h, MONITOR_DEFAULTTONEAREST), &mi)) {
            w = std::min(w, (int)(mi.rcWork.right - mi.rcWork.left));
            ht = std::min(ht, (int)(mi.rcWork.bottom - mi.rcWork.top));
        }
        mm->ptMinTrackSize = {w, ht};
        return 0;
    }
    case WM_DRAWITEM:
        DrawButton((DRAWITEMSTRUCT*)lp);
        return TRUE;
    case WM_TIMER:
        if (wp == START_TIMER) {
            KillTimer(h, START_TIMER);
            BusyGuard busy;
            Refresh();
        }
        if (wp == AUTO_TIMER) {
            if (!g_busy) {
                BusyGuard busy;
                UpdateClient();
            }
            AutoRefresh();
        }
        if (wp == EXTRAS_TIMER) {
            UpdateExtras();
            SpawnStep();
        }
        return 0;
    case WM_CHECK_SELECTION:  // a click below the last row removes the selection
        if (SelColl() < 0) {
            ReloadStacks();
            SetStatus(L"");
        }
        return 0;
    case WM_NOTIFY: {
        NMHDR* n = (NMHDR*)lp;
        Table* t = n->hwndFrom == hColls   ? &g_tColls
                   : n->hwndFrom == hItems ? &g_tItems
                   : n->hwndFrom == hDefs  ? &g_tDefs
                                           : nullptr;
        if (!t || !n->hwndFrom)
            break;
        if (n->code == LVN_COLUMNCLICK) {
            SortBy(*t, ((NMLISTVIEW*)lp)->iSubItem);
            return 0;
        }
        if (n->code == LVN_ITEMCHANGED && !g_programmatic) {
            NMLISTVIEW* v = (NMLISTVIEW*)lp;
            bool is = v->uNewState & LVIS_SELECTED, was = v->uOldState & LVIS_SELECTED;
            if (!(v->uChanged & LVIF_STATE) || is == was)
                return 0;
            if (t == &g_tItems)
                ShowAmount();
            if (t == &g_tColls && is) {
                BusyGuard busy;
                ReloadStacks();
                SetStatus(L"");
            }
            if (t == &g_tColls && !is)
                PostMessageW(h, WM_CHECK_SELECTION, 0, 0);
            return 0;
        }
        if (n->code == NM_CUSTOMDRAW) {
            NMLVCUSTOMDRAW* d = (NMLVCUSTOMDRAW*)lp;
            if (d->nmcd.dwDrawStage == CDDS_PREPAINT)
                return CDRF_NOTIFYITEMDRAW;
            if (d->nmcd.dwDrawStage == CDDS_ITEMPREPAINT) {
                d->clrText = C_TEXT;
                d->clrTextBk = d->nmcd.dwItemSpec % 2 ? C_ROW : C_CARD;
            }
            return CDRF_DODEFAULT;
        }
        break;
    }
    case WM_COMMAND: {
        if (g_programmatic || g_filling)
            return 0;
        BusyGuard busy;
        int code = HIWORD(wp);
        for (auto& o : g_options) {
            if (LOWORD(wp) != ID_OPTION + o.id)
                continue;
            if (code != (o.check ? BN_CLICKED : o.List() ? CBN_SELCHANGE : EN_CHANGE) && code != EN_KILLFOCUS)
                return 0;
            if (g_client && o.id == O_WEATHER && OptionValue(o) == WEATHER_BLIZZARD) {
                ShowOption(o, g_extras.v[o.id]);
                SetStatus(T(L"Only the host can start a blizzard."));
                return 0;
            }
            ReadOptions();
            if (code == EN_KILLFOCUS && !o.check)
                ShowOption(o, g_extras.v[o.id]);
            IniSet(o.key, NumberText(g_extras.v[o.id]));  // at once, the game can end at any time
            for (HWND s : hSection)
                InvalidateRect(s, nullptr, FALSE);
            return 0;
        }
        switch (LOWORD(wp)) {
        case ID_REFRESH:
            Refresh();
            break;
        case ID_RELOAD:
            SetStatus(T(L"Reloading editor \u2026"));
            g_api->RequestReload();
            break;
        case ID_DIAG: {
            SetStatus(T(L"Running diagnostics \u2026"));
            std::wstring res;
            if (!RunOnMain([&] { res = MT_Diagnose(); }, 120000))
                res = T(L"Game not responding.");
            SetStatus(res);
            break;
        }
        case ID_COLLSEARCH:
            if (code == EN_CHANGE) {
                FillColls(nullptr, true);
                ReloadStacks();
            }
            break;
        case ID_SEARCH:
            if (code == EN_CHANGE)
                FillDefs(true);
            break;
        case ID_SETAMOUNT:
            ChangeStack(false);
            break;
        case ID_DELETE:
            ChangeStack(true);
            break;
        case ID_REPAIR:
            RepairItems(false);
            break;
        case ID_REPAIRALL:
            RepairItems(true);
            break;
        case ID_ADD:
            AddItem();
            break;
        case ID_FIND:
            FindItem();
            break;
        case ID_LANG:
            if (code == CBN_SELCHANGE)
                ChooseNames();
            break;
        case ID_RESET:
            ResetOptions();
            break;
        case ID_SPAWN:
            SpawnZombies();
            break;
        case ID_MIDDLE:
            if (code == BN_CLICKED)
                IniSet(L"TimeMiddle", SendMessageW(hMiddle, BM_GETCHECK, 0, 0) == BST_CHECKED);
            break;
        case ID_DAY:
        case ID_DUSK:
        case ID_NIGHT: {
            int to = LOWORD(wp) - ID_DAY;
            bool middle = SendMessageW(hMiddle, BM_GETCHECK, 0, 0) == BST_CHECKED;
            std::wstring res;
            if (!RunOnMain([&] { res = MT_SetTime(to, middle); }, 5000))
                res = T(L"Game not responding.");
            SetStatus(res);
            break;
        }
        case ID_SPAWNCOUNT: {
            bool ok;
            int n = ReadInt(hSpawnCount, ok);
            if (code == EN_CHANGE && ok && n >= 1 && n <= MAX_SPAWN)
                IniSet(L"SpawnCount", n);
            break;
        }
        case ID_ZOMBIE ... ID_ZOMBIE + ZOMBIES - 1: {
            int i = LOWORD(wp) - ID_ZOMBIE;
            if (code == BN_CLICKED)
                IniSet(std::wstring(L"Spawn") + kZombies[i].key,
                       SendMessageW(hZombie[i], BM_GETCHECK, 0, 0) == BST_CHECKED);
            break;
        }
        case ID_TELEPORT: {
            std::wstring res;
            SetStatus(RunOnMain([&] { res = MT_Teleport(); }) ? res : T(L"Game not responding."));
            break;
        }
        case ID_BLUEPRINTS: {
            if (MessageBoxW(
                    g_wnd,
                    T(L"Unlock all blueprints for all players?\n\nThis cannot be undone once the game has saved. Make a copy of your save first."),
                    T(L"Unlock all blueprints"), MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) != IDYES)
                break;
            std::wstring res;
            SetStatus(RunOnMain([&] { res = MT_UnlockBlueprints(); }, 30000) ? res : T(L"Game not responding."));
            break;
        }
        case ID_MACHINE:
        case ID_KILLALL: {
            std::wstring res;
            bool ok = LOWORD(wp) == ID_MACHINE
                          ? RunOnMain([&] { res = MT_RepairMachine(); }, 30000)
                          : RunOnMain([&] { res = MT_KillAllZombies(g_extras.On(O_HEADSHOT)); }, 30000);
            SetStatus(ok ? res : T(L"Game not responding."));
            break;
        }
        case ID_SECTION:
        case ID_SECTION + 1: {
            int k = LOWORD(wp) - ID_SECTION;
            g_open[k] = !g_open[k];
            IniSet(L"SectionOpen" + std::to_wstring(k), g_open[k]);
            Layout();
            break;
        }
        case IDOK:  // Enter in an amount field
            if (GetFocus() == hAmount)
                ChangeStack(false);
            else if (GetFocus() == hAddAmount)
                AddItem();
            else if (GetFocus() == hSpawnCount)
                SpawnZombies();
            break;
        case IDCANCEL:  // Esc in a search field
            if (GetFocus() == hSearch || GetFocus() == hCollSearch) {
                SetWindowTextW(GetFocus(), L"");
                if (GetFocus() == hSearch)
                    FillDefs();
                else {
                    FillColls();
                    ReloadStacks();
                }
            }
            break;
        }
        return 0;
    }
    // Closing the window ends the trainer. The loader stays in the game; starting SMTrainer.exe again loads the trainer
    // anew.
    case WM_CLOSE:
        Log("Window closed");
        [[fallthrough]];
    case WM_TRAINER_STOP: {
        SaveWindow();
        for (auto& o : g_options)
            IniSet(o.key, NumberText(g_extras.v[o.id]));
        if (g_extrasRun)
            RunOnMain([] { MT_ExtrasOff(); }, 3000);
        RECT wr;
        if (!IsIconic(h) && !IsZoomed(h) && GetWindowRect(h, &wr)) {
            g_api->winX = wr.left;
            g_api->winY = wr.top;
        }
        DestroyWindow(h);
        return 0;
    }
    case WM_EXITSIZEMOVE:
        SaveWindow();
        return 0;
    case WM_ACTIVATE:
        if (LOWORD(wp) == WA_INACTIVE && IsWindowVisible(h))
            SaveWindow();
        break;
    case WM_DESTROY:
        KillTimer(h, AUTO_TIMER);
        KillTimer(h, START_TIMER);
        KillTimer(h, EXTRAS_TIMER);
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(h, msg, wp, lp);
}

static HANDLE g_uiThread;
static DWORD g_uiThreadId;

// The game does not use the modern look for its own windows. An activation context gives this thread version 6 of the
// common controls, which draws lists and fields like current Windows; the manifest is a resource of this DLL.
static DWORD WINAPI UiThread(LPVOID ready) {
    wchar_t self[MAX_PATH] = L"";
    GetModuleFileNameW(g_self, self, MAX_PATH);
    ACTCTXW ac{};
    ac.cbSize = sizeof(ac);
    ac.dwFlags = ACTCTX_FLAG_HMODULE_VALID | ACTCTX_FLAG_RESOURCE_NAME_VALID;
    ac.hModule = g_self;
    ac.lpSource = self;
    ac.lpResourceName = MAKEINTRESOURCEW(2);
    HANDLE actx = CreateActCtxW(&ac);
    ULONG_PTR cookie = 0;
    if (actx != INVALID_HANDLE_VALUE)
        ActivateActCtx(actx, &cookie);
    else
        Log("Modern look not available (%lu)", GetLastError());
    HMODULE cc = LoadLibraryW(L"comctl32.dll"), ux = LoadLibraryW(L"uxtheme.dll");
    auto init = (BOOL(WINAPI*)(const INITCOMMONCONTROLSEX*))(void*)GetProcAddress(cc, "InitCommonControlsEx");
    pSetWindowSubclass = (decltype(pSetWindowSubclass))(void*)GetProcAddress(cc, "SetWindowSubclass");
    pRemoveWindowSubclass = (decltype(pRemoveWindowSubclass))(void*)GetProcAddress(cc, "RemoveWindowSubclass");
    pDefSubclassProc = (decltype(pDefSubclassProc))(void*)GetProcAddress(cc, "DefSubclassProc");
    if (ux)
        pSetWindowTheme = (decltype(pSetWindowTheme))(void*)GetProcAddress(ux, "SetWindowTheme");
    INITCOMMONCONTROLSEX ic{sizeof(ic), ICC_LISTVIEW_CLASSES | ICC_STANDARD_CLASSES};
    if (init)
        init(&ic);
    {
        HDC dc = GetDC(nullptr);
        g_dpi = GetDeviceCaps(dc, LOGPIXELSY);
        ReleaseDC(nullptr, dc);
    }
    NONCLIENTMETRICSW ncm{};
    ncm.cbSize = sizeof(ncm);
    SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0);
    LOGFONTW lf = ncm.lfMessageFont;
    g_font = CreateFontIndirectW(&lf);
    lf.lfWeight = FW_SEMIBOLD;
    g_fontBold = CreateFontIndirectW(&lf);
    lf.lfHeight = lf.lfHeight * 5 / 4;
    g_fontSec = CreateFontIndirectW(&lf);
    lf.lfHeight = ncm.lfMessageFont.lfHeight * 2;
    g_fontTitle = CreateFontIndirectW(&lf);
    g_bgBrush = CreateSolidBrush(C_BG);
    g_cardBrush = CreateSolidBrush(C_CARD);
    g_noticeBrush = CreateSolidBrush(C_NOTICE);

    WNDCLASSW wc{};
    wc.lpfnWndProc = TrainerProc;
    wc.hInstance = g_self;
    wc.lpszClassName = L"SMTrainerWnd";
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.hbrBackground = g_bgBrush;
    RegisterClassW(&wc);
    WNDCLASSW pc{};
    pc.lpfnWndProc = PanelProc;
    pc.hInstance = g_self;
    pc.lpszClassName = L"SMTrainerPanel";
    pc.hCursor = wc.hCursor;
    RegisterClassW(&pc);
    int w = S(1360), ht = S(1050);
    w = std::max(IniInt(L"WindowW", w), S(840));
    ht = std::max(IniInt(L"WindowH", ht), S(480));
    if (!IniStr(L"WindowX").empty()) {  // last position, unless that screen is gone
        int x = IniInt(L"WindowX", 80), y = IniInt(L"WindowY", 80);
        RECT bar{x, y, x + w, y + 40};
        if (MonitorFromRect(&bar, MONITOR_DEFAULTTONULL)) {
            g_api->winX = x;
            g_api->winY = y;
        }
    }
    RECT at{g_api->winX, g_api->winY, g_api->winX + w, g_api->winY + ht};
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    if (GetMonitorInfoW(MonitorFromRect(&at, MONITOR_DEFAULTTONEAREST),
                        &mi)) {  // never larger than the screen, and all of it visible
        RECT& a = mi.rcWork;
        w = std::min(w, (int)(a.right - a.left));
        ht = std::min(ht, (int)(a.bottom - a.top));
        g_api->winX = std::max((int)a.left, std::min((int)g_api->winX, (int)a.right - w));
        g_api->winY = std::max((int)a.top, std::min((int)g_api->winY, (int)a.bottom - ht));
    }
    HWND wnd = CreateWindowExW(0, L"SMTrainerWnd", L"Survival Machine Trainer", WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
                               g_api->winX, g_api->winY, w, ht, nullptr, nullptr, g_self, nullptr);
    ShowWindow(wnd, SW_SHOW);
    SetForegroundWindow(wnd);
    SetEvent((HANDLE)ready);
    MSG m;
    while (GetMessageW(&m, nullptr, 0, 0) > 0) {
        if (!IsDialogMessageW(wnd, &m)) {
            TranslateMessage(&m);
            DispatchMessageW(&m);
        }
    }
    UnregisterClassW(L"SMTrainerWnd", g_self);
    UnregisterClassW(L"SMTrainerPanel", g_self);
    for (HGDIOBJ o : {(HGDIOBJ)g_font, (HGDIOBJ)g_fontBold, (HGDIOBJ)g_fontSec, (HGDIOBJ)g_fontTitle,
                      (HGDIOBJ)g_bgBrush, (HGDIOBJ)g_cardBrush, (HGDIOBJ)g_noticeBrush})
        DeleteObject(o);
    if (actx != INVALID_HANDLE_VALUE) {
        DeactivateActCtx(0, cookie);
        ReleaseActCtx(actx);
    }
    return 0;
}

// The settings are kept in the user profile, so that they survive replacing the folder of the trainer.
// Settings of older versions, which were in that folder, are taken over.
static void FindSettings(const wchar_t* dir) {
    wchar_t old[MAX_PATH + 32], base[MAX_PATH];
    swprintf(old, MAX_PATH + 32, L"%lsSMTrainer.ini", dir);
    wcscpy(g_iniPath, old);
    DWORD n = GetEnvironmentVariableW(L"APPDATA", base, MAX_PATH);
    if (!n || n > MAX_PATH - 40)
        return;
    std::wstring folder = std::wstring(base) + L"\\Survival Machine Trainer", file = folder + L"\\SMTrainer.ini";
    if (!CreateDirectoryW(folder.c_str(), nullptr) && GetLastError() != ERROR_ALREADY_EXISTS) {
        Log("Settings folder not available (%lu)", GetLastError());
        return;
    }
    if (CopyFileW(old, file.c_str(), TRUE))
        Log("Settings taken over from the folder of the trainer");
    wcscpy(g_iniPath, file.c_str());
}

extern "C" __declspec(dllexport) bool CoreStart(LoaderApi* api) {
    if (!api || api->version != SMTRAINER_LOADER_API_VERSION)
        return false;
    g_api = api;
    swprintf(g_logPath, MAX_PATH, L"%lsSMTrainer.log", api->dir);
    Log("Editor %ls started", VERSION);
    FindSettings(api->dir);
    HMODULE ga = GetModuleHandleW(L"GameAssembly.dll");
    char missing[1024];
    if (!ga || !il2cpp_load_api(ga, missing, sizeof(missing))) {
        Log("Missing exports: %s", ga ? missing : "GameAssembly.dll");
        MessageBoxW(nullptr, L"This game version is not supported (see SMTrainer.log).", L"SM Trainer",
                    MB_ICONERROR | MB_TOPMOST);
        return false;
    }
    pHandleNew = (decltype(pHandleNew))(void*)GetProcAddress(ga, "il2cpp_gchandle_new");
    pFieldSet = (decltype(pFieldSet))(void*)GetProcAddress(ga, "il2cpp_field_set_value_object");
    pHandleFree = (decltype(pHandleFree))(void*)GetProcAddress(ga, "il2cpp_gchandle_free");
    HANDLE ready = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    g_uiThread = CreateThread(nullptr, 0, UiThread, ready, 0, &g_uiThreadId);
    WaitForSingleObject(ready, 10000);
    CloseHandle(ready);
    return g_uiThread != nullptr;
}

extern "C" __declspec(dllexport) bool CoreStop() {
    if (!g_uiThread)
        return true;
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
