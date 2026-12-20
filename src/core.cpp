// SMTrainerCore.dll - Inventar-Editor fuer Survival Machine.
// Wird zur Laufzeit in das Spiel geladen. Veraendert keine Dateien des Spiels.
// Alle Zugriffe auf Spielobjekte laufen auf dem Haupt-Thread des Spiels
// (ueber eine Fenster-Nachricht an das Unity-Fenster).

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

// ---------------------------------------------------------------- API laden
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

// ---------------------------------------------------------------- IL2CPP-Helfer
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

// Sucht eine Klasse in allen geladenen Assemblies. nsPrefix filtert den Namespace (leer = egal).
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

// Sucht eine Methode in der Klasse und ihren Basisklassen (die abgeleitetste zuerst,
// damit ueberschriebene virtuelle Methoden korrekt getroffen werden).
// paramTypes: erwartete Klassennamen der Parameter (nullptr-Eintrag = egal).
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

// Sucht eine Methode, deren erste Parameter zu prefixTypes passen. Weitere (optionale)
// Parameter sind erlaubt; bevorzugt wird die Variante mit den wenigsten Parametern.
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
        if (best) return best;   // abgeleitetste Klasse gewinnt
    }
    return best;
}

static Il2CppObject* Call(const MethodInfo* m, void* obj, std::vector<void*> args, bool* ok);

// Ruft eine per FindMethodPrefix gefundene Methode auf und fuellt optionale Parameter
// mit Standardwerten (null bzw. 0/false).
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

// Ruft eine Methode auf. Fehler (Exceptions aus dem Spiel) landen in g_lastError.
static Il2CppObject* Call(const MethodInfo* m, void* obj, std::vector<void*> args, bool* ok = nullptr) {
    if (ok) *ok = false;
    if (!m) { g_lastError = "Methode nicht gefunden"; return nullptr; }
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

// Ruft eine Instanzmethode ueber den Namen auf der Laufzeitklasse des Objekts auf.
static Il2CppObject* CallByName(Il2CppObject* obj, const char* name, std::vector<void*> args = {}, bool* ok = nullptr) {
    if (ok) *ok = false;
    if (!obj) { g_lastError = std::string(name) + ": Objekt ist null"; return nullptr; }
    const MethodInfo* m = FindMethod(il2cpp_object_get_class(obj), name, (int)args.size());
    if (!m) { g_lastError = std::string("Methode fehlt: ") + name + " auf " + ClassName(il2cpp_object_get_class(obj)); return nullptr; }
    return Call(m, obj, args, ok);
}

static int UnboxInt(Il2CppObject* boxed, int def = 0) {
    return boxed ? *(int32_t*)il2cpp_object_unbox(boxed) : def;
}

// Liest IReadOnlyList / List / ResizableArray / Array in einen Vektor.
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
        // Notfalls ToArray()
        const MethodInfo* ta = FindMethod(k, "ToArray", 0);
        if (ta) return ListItems(Call(ta, list, {}));
        Log("ListItems: unbekannter Listentyp %s", ClassName(k).c_str());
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

// ---------------------------------------------------------------- Spiel-Modell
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
    Log("Klassen: Inventory=%p ItemCollection=%p ItemInfo=%p ItemAmount=%p ItemDefinition=%p Manager=%p Object=%p",
        A.inventory, A.itemCollection, A.itemInfo, A.itemAmount, A.itemDefinition, A.manager, A.unityObject);
    if (!A.inventory || !A.itemInfo || !A.itemDefinition || !A.unityObject) {
        err = "Inventar-Klassen nicht gefunden (Spiel-Update?). Details im Log.";
        return false;
    }
    A.ready = true;
    auto has = [](Il2CppClass* k, const char* n, std::vector<const char*> p) { return k && FindMethodPrefix(k, n, p) ? "ja" : "NEIN"; };
    Log("Methoden: AddItem=%s RemoveItem=%s GetAllItemStacks=%s CreateItem=%s ItemInfo(Item,Int32)=%s ItemInfo(Int32,Item)=%s FindObjectsByType=%s",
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

// Alle aktiven Objekte eines Typs in der Szene.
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
    // Fallback: alle geladenen Objekte, nur solche, die in der Szene aktiv sind.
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

// Alle geladenen Item-Definitionen (ScriptableObjects).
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

// Baut ein ItemInfo(item, amount) im Puffer buf.
static bool MakeItemInfo(Il2CppObject* item, int amount, std::vector<uint8_t>& buf) {
    uint32_t align = 0;
    int32_t size = il2cpp_class_value_size(A.itemInfo, &align);
    if (size <= 0 || size > 4096) { g_lastError = "ItemInfo-Groesse unbekannt"; return false; }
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
    g_lastError = "Kein passender ItemInfo-Konstruktor gefunden";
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

// Fuegt einer Sammlung Items hinzu. stackTarget darf null sein. Liefert die hinzugefuegte Menge.
// ---------------------------------------------------------------- Daten fuer die Oberflaeche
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
    // Prueft, ob die Sammlung noch zu einem aktiven Inventar gehoert (Schutz vor veralteten Zeigern).
    for (Il2CppObject* inv : FindSceneObjects(A.inventory))
        for (Il2CppObject* c : ListItems(CallByName(inv, "get_ItemCollectionsReadOnly")))
            if (c == coll) return true;
    return false;
}

static bool StackInColl(Il2CppObject* coll, Il2CppObject* stack) {
    for (Il2CppObject* s : CollectionStacks(coll)) if (s == stack) return true;
    return false;
}

// ---------------------------------------------------------------- Netzwerk-Inventarfunktionen
// Survival Machine synchronisiert Inventare ueber Photon Fusion. Die Standard-Funktionen
// (AddItem/RemoveItem) wurden vom Spiel durch "...Networked"-Varianten ersetzt, die die
// Aenderung an alle Mitspieler verteilen. Nur diese werden hier benutzt.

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

// Inventare, die dem lokalen Spieler gehoeren (eigenes Inventar, eigene Truhe). Fuer diese
// werden die lokalen Funktionen benutzt: Die Netzwerk-Varianten schicken die Aenderung sonst
// auch an Mitspieler, deren Spiel sie in ihr eigenes Inventar eintraegt.
#include <unordered_set>
static std::unordered_set<Il2CppObject*> g_localInvs;
static bool IsLocalColl(Il2CppObject* coll) {
    Il2CppObject* inv = CallByName(coll, "get_Inventory");
    return inv && g_localInvs.count(inv);
}

static Il2CppObject* CreateItemFor(Il2CppObject* def) {
    const MethodInfo* m = A.manager ? FindMethodPrefix(A.manager, "CreateItem", {"ItemDefinition"}) : nullptr;
    if (!m) { g_lastError = "CreateItem nicht gefunden"; return nullptr; }
    bool ok; return CallPrefix(m, nullptr, {def}, &ok);
}

static bool LocalAdd(Il2CppObject* coll, Il2CppObject* item, int amount) {
    const MethodInfo* m = FindMethodPrefix(il2cpp_object_get_class(coll), "AddItemLocally", {"Item", "Int32"});
    if (!m) { g_lastError = "AddItemLocally(Item, Int32) nicht gefunden"; return false; }
    int32_t a = amount; bool ok;
    Call(m, coll, {item, &a}, &ok);
    return ok;
}

// Erhoeht die Menge eines vorhandenen Items. Liefert die tatsaechlich hinzugefuegte Menge.
static int NetAddItem(Il2CppObject* coll, Il2CppObject* item, int amount) {
    Il2CppObject* def = CallByName(item, "get_ItemDefinition");
    int before = def ? CollAmountOfDef(coll, def) : -1;
    Il2CppClass* k = il2cpp_object_get_class(coll);
    bool ok = false;
    if (IsLocalColl(coll)) ok = LocalAdd(coll, item, amount);
    else if (const MethodInfo* m = FindMethodPrefix(k, "AddItemNetworked", {"Item", "Int32"})) {
        int32_t a = amount;
        Call(m, coll, {item, &a}, &ok);
    } else { g_lastError = "AddItemNetworked(Item, Int32) nicht gefunden"; return 0; }
    if (!ok) return 0;
    int after = def ? CollAmountOfDef(coll, def) : -1;
    return (before >= 0 && after >= 0) ? after - before : amount;
}

static int NetRemoveItem(Il2CppObject* coll, Il2CppObject* item, int amount) {
    Il2CppClass* k = il2cpp_object_get_class(coll);
    const char* fn = IsLocalColl(coll) ? "RemoveItemLocally" : "RemoveItemNetworked";
    const MethodInfo* m = FindMethodPrefix(k, fn, {"Item", "Int32"});
    if (!m) { g_lastError = std::string(fn) + "(Item, Int32) nicht gefunden"; return 0; }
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

// Neue Items einer Definition hinzufuegen (stapelbar oder Einzelstuecke).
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
        if (g_lastError.empty()) g_lastError = "Spiel hat abgelehnt (Lager voll?)";
        return 0;
    }
    // Einzelstuecke (Werkzeuge, Waffen ...) einzeln erzeugen.
    const MethodInfo* m = FindMethodPrefix(k, "CreateNewUniqueItemNetworked", {"ItemDefinition", "Single", "Boolean"});
    if (!m) { g_lastError = "CreateNewUniqueItemNetworked nicht gefunden"; return 0; }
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

// ---------------------------------------------------------------- Anzeigenamen
// Das Spiel uebersetzt Item-Namen ueber Unity Localization (LocalizeItemView). Wir lesen
// dieselbe Einstellung (Attribut-Name, Schluessel-Format, Tabelle) aus einer Item-Anzeige
// des Spiels und fragen die Uebersetzung genauso ab. Klappt das nicht, wird die ID lesbar gemacht.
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
    if (!liv || !L.entryRefClass || !L.locStringClass || !A.resources) { Log("Lokalisierung: Klassen fehlen"); return; }
    L.entryFromString = FindMethodPrefix(L.entryRefClass, "op_Implicit", {"String"});
    L.lsCtor = FindMethodPrefix(L.locStringClass, ".ctor", {"TableReference", "TableEntryReference"});
    L.lsGet = FindMethod(L.locStringClass, "GetLocalizedString", 0);
    if (!L.entryFromString || !L.lsCtor || !L.lsGet) { Log("Lokalisierung: Methoden fehlen"); return; }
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
        Il2CppObject* tname = gtn ? Call(gtn, il2cpp_object_unbox(tr), {}) : nullptr;   // Struct: unboxed aufrufen
        Log("Lokalisierung: Tabelle=\"%s\" Attribut=\"%s\" Format=\"%s\" Unterstriche=%d",
            Narrow(StrW((Il2CppString*)tname)).c_str(), Narrow(L.attrName).c_str(), Narrow(L.keyFormat).c_str(), (int)L.underscores);
        L.ok = true;
        break;
    }
    if (!L.ok) Log("Lokalisierung: keine Item-Anzeige mit Tabelle gefunden");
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
        Log("Lokalisierung: Attributwert nicht lesbar (%s). Methoden: %s", ClassName(il2cpp_object_get_class(attribute)).c_str(), ms.c_str());
    }
    return L"";
}

// Sprache der Namen: 0 = wie im Spiel, 1 = Deutsch, 2 = Englisch
static int g_lang = 0;
static Il2CppObject* g_localeOverride = nullptr;
static bool g_localeLogged = false;

static Il2CppObject* FindLocale(const char* prefix) {
    Il2CppClass* lsc = FindClass("UnityEngine.Localization.Settings", "LocalizationSettings");
    const MethodInfo* gal = lsc ? FindMethod(lsc, "get_AvailableLocales", 0) : nullptr;
    bool ok; Il2CppObject* prov = gal ? Call(gal, nullptr, {}, &ok) : nullptr;
    if (!prov) { Log("Sprachen: AvailableLocales nicht gefunden"); return nullptr; }
    std::string all;
    Il2CppObject* hit = nullptr;
    for (Il2CppObject* loc : ListItems(CallByName(prov, "get_Locales"))) {
        Il2CppObject* idb = CallByName(loc, "get_Identifier", {}, &ok);
        const MethodInfo* gc = idb ? FindMethod(il2cpp_object_get_class(idb), "get_Code", 0) : nullptr;
        std::string code = gc ? Narrow(StrW((Il2CppString*)Call(gc, il2cpp_object_unbox(idb), {}))) : "";
        all += code + " ";
        if (!hit && Lower8(code).rfind(prefix, 0) == 0) hit = loc;
    }
    if (!g_localeLogged) { g_localeLogged = true; Log("Sprachen im Spiel: %s", all.c_str()); }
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
    if (!ok && ++L.fails > 15 && L.hits == 0) { L.ok = false; Log("Lokalisierung abgeschaltet (nur Fehler)"); }
    if (res.rfind(L"No translation found", 0) == 0 || res == key) res.clear();
    if (!res.empty()) L.hits++;
    if (L.logged < 4 && !res.empty()) { L.logged++; Log("Lokalisierung: %s -> %s", Narrow(key).c_str(), Narrow(res).c_str()); }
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

static std::unordered_map<Il2CppObject*, std::wstring> g_nameCache;
static std::wstring DisplayName(Il2CppObject* def) {
    if (!def) return L"";
    auto it = g_nameCache.find(def);
    if (it != g_nameCache.end()) return it->second;
    std::wstring id = UnityName(def);
    std::wstring res = Translate(def, id);
    if (res.empty()) res = Prettify(id);
    g_nameCache[def] = res;
    return res;
}

static void ItemNames(Il2CppObject* item, std::wstring& name, std::wstring& id) {
    Il2CppObject* def = CallByName(item, "get_ItemDefinition");
    id = UnityName(def);
    name = DisplayName(def);
    if (id.empty()) id = L"(unbekannt)";
}

// Liest ein Referenz-Feld eines Objekts ueber seinen Namen.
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

// Ordnet Inventaren eine verstaendliche Rolle zu (eigenes Inventar, Mitspieler, Lager ...).
static std::unordered_map<Il2CppObject*, std::pair<int, std::wstring>> CollectRoles() {
    std::unordered_map<Il2CppObject*, std::pair<int, std::wstring>> roles;
    if (Il2CppClass* spd = FindClass("", "SavePlayerData")) {
        for (Il2CppObject* p : FindSceneObjects(spd)) {
            bool me = BoolCall(p, "get_HasInputAuthority");
            if (Il2CppObject* inv = FieldObj(p, "playerInventory"))
                roles[inv] = {me ? 0 : 2, me ? L"Dein Inventar" : L"Mitspieler-Inventar"};
            if (Il2CppObject* ch = FieldObj(p, "personalChest"))
                roles[ch] = {me ? 1 : 3, me ? L"Deine pers\u00F6nliche Truhe" : L"Pers. Truhe Mitspieler"};
        }
    }
    if (Il2CppClass* ss = FindClass("", "StorageSystem")) {
        for (Il2CppObject* s : FindSceneObjects(ss))
            if (Il2CppObject* inv = CallByName(s, "get_Inventory"))
                if (!roles.count(inv)) roles[inv] = {4, L"Lager"};
    }
    return roles;
}

// Diese Funktionen laufen auf dem Haupt-Thread des Spiels.
static std::wstring MT_LoadInventories() {
    std::string err;
    if (!InitApi(err)) return W(err);
    g_colls.clear();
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
            std::wstring label = prefix + owner + L"  \u203A  " + (cname.empty() ? L"(ohne Name)" : cname) +
                                 L"  (" + std::to_wstring(n) + L")";
            tmp.push_back({prio, {c, label}});
        }
    }
    std::sort(tmp.begin(), tmp.end(), [](const Tmp& a, const Tmp& b) {
        return a.prio != b.prio ? a.prio < b.prio : a.e.label < b.e.label; });
    for (auto& t : tmp) g_colls.push_back(t.e);
    if (g_defs.empty()) {
        // Jede Definition existiert doppelt (registriert + nicht initialisierte Kopie).
        // Wir nehmen die beim InventorySystemManager registrierte Version.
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
    Log("%zu Sammlungen (%zu mit Rolle), %zu Item-Definitionen", g_colls.size(), roles.size(), g_defs.size());
    if (g_colls.empty())
        return L"Keine Inventare gefunden. Lade zuerst einen Spielstand und klicke dann auf \u201EAktualisieren\u201C.";
    return std::to_wstring(g_colls.size()) + L" Inventare/Lager und " + std::to_wstring(g_defs.size()) + L" Item-Typen gefunden. \u2605 = Spieler und Lager.";
}

static std::wstring MT_SetLanguage(int lang) {
    g_lang = lang;
    g_localeOverride = lang == 1 ? FindLocale("de") : lang == 2 ? FindLocale("en") : nullptr;
    g_nameCache.clear();
    g_defs.clear();
    std::wstring r = MT_LoadInventories();
    if (lang != 0 && !g_localeOverride) return L"Diese Sprache wurde im Spiel nicht gefunden. " + r;
    if (!L.ok) return L"\u00DCbersetzungen nicht verf\u00FCgbar (Details in SMTrainer.log), Namen werden aus der ID gebildet.";
    return r;
}

static std::wstring MT_LoadStacks(Il2CppObject* coll) {
    g_stacks.clear();
    if (!StillInGame(coll)) return L"Dieses Inventar existiert nicht mehr. Bitte \u201EAktualisieren\u201C.";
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
    return std::to_wstring(g_stacks.size()) + L" Eintr\u00E4ge.";
}

static std::wstring MT_SetAmount(Il2CppObject* coll, Il2CppObject* stack, int target) {
    g_lastError.clear();
    if (!StillInGame(coll) || !StackInColl(coll, stack)) return L"Eintrag existiert nicht mehr. Liste wurde neu geladen.";
    Il2CppObject* item = CallByName(stack, "get_Item");
    int cur = StackAmount(stack);
    if (target == cur) return L"Anzahl unver\u00E4ndert.";
    if (target > cur) {
        int want = target - cur;
        Il2CppObject* def = CallByName(item, "get_ItemDefinition");
        int added = (def && IsUniqueDef(def)) ? NetAddNew(coll, def, want) : NetAddItem(coll, item, want);
        if (added <= 0) return L"Hinzuf\u00FCgen fehlgeschlagen: " + W(g_lastError.empty() ? "Spiel hat abgelehnt (Lager voll oder Stapel-Limit?)" : g_lastError);
        return std::to_wstring(added) + L" hinzugef\u00FCgt" + (added < want ? L" (Limit erreicht)." : L".");
    }
    int removed = NetRemoveItem(coll, item, cur - target);
    if (removed <= 0) return L"Entfernen fehlgeschlagen: " + W(g_lastError.empty() ? "Spiel hat abgelehnt" : g_lastError);
    return std::to_wstring(removed) + L" entfernt.";
}

static std::wstring MT_Delete(Il2CppObject* coll, Il2CppObject* stack) {
    g_lastError.clear();
    if (!StillInGame(coll) || !StackInColl(coll, stack)) return L"Eintrag existiert nicht mehr. Liste wurde neu geladen.";
    Il2CppObject* item = CallByName(stack, "get_Item");
    int removed = NetRemoveItem(coll, item, StackAmount(stack));
    if (removed <= 0) return L"L\u00F6schen fehlgeschlagen: " + W(g_lastError.empty() ? "Spiel hat abgelehnt" : g_lastError);
    return L"Gel\u00F6scht (" + std::to_wstring(removed) + L").";
}

// ---------------------------------------------------------------- Haltbarkeit / Reparieren
// Das Spiel speichert den Zustand von Einzelstuecken als "Durability" (Inventory.Get/SetDurability).
static float GetDur(Il2CppObject* item) {
    const MethodInfo* m = FindMethodPrefix(A.inventory, "GetDurability", {"Item"});
    if (!m) return -1;
    bool ok; Il2CppObject* r = Call(m, nullptr, {item}, &ok);
    return (ok && r) ? *(float*)il2cpp_object_unbox(r) : -1;
}

// Maximaler Zustand: jedes Item hat sein eigenes Maximum (z.B. 300). Gesucht wird
// 1) ein Attribut wie "MaxDurability" am Item bzw. an der Definition,
// 2) sonst der Zustand eines neuen Exemplars (Standard-Item der Definition).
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
    Log("Attribute %s: %s", label, out.c_str());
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
    if (g_attrLogged < 3) { g_attrLogged++; LogAttributes(item, Narrow(UnityName(def)).c_str()); Log("Zustand %g / Maximum %g", cur, mx); }
    if (mx <= 0) { g_lastError = "Maximum f\xC3\xBCr dieses Item unbekannt (Details in SMTrainer.log)"; return false; }
    if (cur < 0 || cur >= mx) return false;
    const MethodInfo* m = FindMethodPrefix(A.inventory, "SetDurability", {"Item", "Single"});
    if (!m) { g_lastError = "SetDurability nicht gefunden"; return false; }
    bool ok; Call(m, nullptr, {item, &mx}, &ok);
    return ok && GetDur(item) >= mx - 0.001f;
}

static void NotifyCollChanged(Il2CppObject* coll) {
    if (const MethodInfo* m = FindMethod(il2cpp_object_get_class(coll), "CallOnItemCollectionUpdate", 0)) Call(m, coll, {});
}

static std::wstring MT_Repair(Il2CppObject* coll, Il2CppObject* stack) {
    g_lastError.clear();
    if (!StillInGame(coll)) return L"Dieses Inventar existiert nicht mehr. Bitte \u201EAktualisieren\u201C.";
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
    if (stack && cand == 0) return L"Dieses Item hat keinen Zustand (nur Werkzeuge, Waffen und Ausr\u00FCstung).";
    if (n == 0) return g_lastError.empty() ? L"Nichts zu reparieren, alles ist schon in bestem Zustand." : L"Reparieren fehlgeschlagen: " + W(g_lastError);
    return std::to_wstring(n) + L" Item" + (n == 1 ? L"" : L"s") + L" repariert.";
}

// Liefert alle Sammlungen, die ein Item dieser Definition enthalten.
static std::vector<std::pair<Il2CppObject*, int>> g_found;
static std::wstring MT_Find(Il2CppObject* def) {
    g_found.clear();
    int total = 0;
    for (auto& c : g_colls) {
        int n = CollAmountOfDef(c.coll, def);
        if (n > 0) { g_found.push_back({c.coll, n}); total += n; }
    }
    if (g_found.empty()) return L"\u201E" + DisplayName(def) + L"\u201C liegt in keinem geladenen Inventar.";
    return L"\u201E" + DisplayName(def) + L"\u201C gefunden: " + std::to_wstring(total) + L" St\u00FCck in " +
           std::to_wstring(g_found.size()) + L" Inventaren (links gefiltert, \u201EAktualisieren\u201C hebt den Filter auf).";
}

static std::wstring MT_AddNew(Il2CppObject* coll, Il2CppObject* def, int amount) {
    g_lastError.clear();
    if (!StillInGame(coll)) return L"Dieses Inventar existiert nicht mehr. Bitte \u201EAktualisieren\u201C.";
    int added = NetAddNew(coll, def, amount);
    if (added <= 0) return L"Hinzuf\u00FCgen fehlgeschlagen: " + W(g_lastError.empty() ? "Spiel hat abgelehnt (Lager voll oder Item passt nicht hierher?)" : g_lastError);
    return std::to_wstring(added) + L" \u00D7 " + UnityName(def) + L" hinzugef\u00FCgt" + (added < amount ? L" (Limit erreicht)." : L".");
}

// ---------------------------------------------------------------- Diagnose
// Schreibt Aufbau und Zustand der Inventar-Klassen in SMTrainer-Diagnose.txt,
// damit fehlende Funktionen (Mehrspieler-Synchronisation, eigenes Inventar) gezielt
// eingebaut werden koennen. Liest nur, veraendert nichts.
static FILE* g_diag;
static void D(const char* fmt, ...) {
    if (!g_diag) return;
    va_list ap; va_start(ap, fmt); vfprintf(g_diag, fmt, ap); va_end(ap);
    fputc('\n', g_diag);
    fflush(g_diag);   // sofort schreiben, damit bei einem Absturz sichtbar ist, wo er passierte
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

// Gibt die Instanz-Felder eines Objekts mit ihren aktuellen Werten aus.
// Nur echte Objekt-Referenzen werden verfolgt (keine Rohzeiger, keine Structs).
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
            if (!isRef) { D("%s%s %s (nicht gelesen)", indent, tn.c_str(), fn); continue; }
            Il2CppObject* v = *(Il2CppObject**)addr;
            if (!v) { D("%s%s %s = null", indent, tn.c_str(), fn); continue; }
            Il2CppClass* vk = il2cpp_object_get_class(v);
            std::string extra;
            if (tt == 0x0e) extra = " = \"" + Narrow(StrW((Il2CppString*)v)) + "\"";
            else if (A.itemCollection && il2cpp_class_is_assignable_from(A.itemCollection, vk))
                extra = " -> ItemCollection \"" + Narrow(StrW((Il2CppString*)CallByName(v, "get_Name"))) +
                        "\" mit " + std::to_string(CountStacks(v)) + " Stapeln";
            D("%s%s %s = <%s>%s", indent, tn.c_str(), fn, ClassName(vk).c_str(), extra.c_str());
        }
    }
}

static std::wstring MT_Diagnose() {
    std::string err;
    if (!InitApi(err)) return W(err);
    wchar_t path[MAX_PATH]; wcscpy(path, g_logPath);
    wchar_t* slash = wcsrchr(path, L'\\');
    wcscpy(slash ? slash + 1 : path, L"SMTrainer-Diagnose.txt");
    g_diag = _wfopen(path, L"w");
    if (!g_diag) return L"Diagnose-Datei konnte nicht geschrieben werden.";

    D("\n=== Laufzeit: Inventare ===");

    Il2CppClass* compK = A.component;
    auto roles = CollectRoles();
    D("%zu Inventare mit Rolle gefunden", roles.size());
    for (Il2CppObject* inv : FindSceneObjects(A.inventory)) {
        auto role = roles.find(inv);
        if (role == roles.end()) continue;   // Maschinen usw. auslassen
        D("\nROLLE: %s (HasInputAuthority=%s, HasStateAuthority=%s)", Narrow(role->second.second).c_str(),
          BoolCall(inv, "get_HasInputAuthority") ? "true" : "false", BoolCall(inv, "get_HasStateAuthority") ? "true" : "false");
        Il2CppObject* go = CallByName(inv, "get_gameObject");
        D("\nINVENTAR %s auf GameObject \"%s\"", ClassName(il2cpp_object_get_class(inv)).c_str(), Narrow(UnityName(go)).c_str());
        if (go && A.gameObject && compK) {
            if (const MethodInfo* gc = FindMethodPrefix(A.gameObject, "GetComponents", {"Type"})) {
                if (il2cpp_method_get_param_count(gc) == 1) {
                    for (Il2CppObject* c : ListItems(Call(gc, go, {TypeObject(compK)}))) {
                        Il2CppClass* ck = il2cpp_object_get_class(c);
                        std::string extra;
                        if (strcmp(il2cpp_class_get_name(ck), "NetworkObject") == 0)
                        for (const char* prop : {"get_HasStateAuthority", "get_HasInputAuthority"}) {
                            const MethodInfo* pm = FindMethod(ck, prop, 0);
                            bool ok; Il2CppObject* r = pm ? Call(pm, c, {}, &ok) : nullptr;
                            if (r) extra += std::string(" ") + (prop + 4) + "=" + (*(bool*)il2cpp_object_unbox(r) ? "true" : "false");
                        }
                        D("  Komponente %s%s", ClassName(ck).c_str(), extra.c_str());
                    }
                }
            }
        }
        D("  Felder des Inventars:");
        DumpFields(inv, "    ");
        for (Il2CppObject* c : ListItems(CallByName(inv, "get_ItemCollectionsReadOnly"))) {
            D("  SAMMLUNG \"%s\" (%s), %d Stapel", Narrow(StrW((Il2CppString*)CallByName(c, "get_Name"))).c_str(),
              ClassName(il2cpp_object_get_class(c)).c_str(), CountStacks(c));
            DumpFields(c, "    ");
        }
    }

    D("\n=== Item-Definitionen (Beispiele) ===");
    int shown = 0;
    for (auto& d : g_defs) {
        if (shown++ >= 3) break;
        D("\nDEFINITION %s (%s)", Narrow(d.id).c_str(), ClassName(il2cpp_object_get_class(d.def)).c_str());
        DumpFields(d.def, "    ");
    }

    D("\n=== Klassen ===");
    size_t count = 0;
    const Il2CppAssembly** asms = il2cpp_domain_get_assemblies(il2cpp_domain_get(), &count);
    for (size_t a = 0; a < count; a++) {
        const Il2CppImage* img = il2cpp_assembly_get_image(asms[a]);
        const char* iname = il2cpp_image_get_name(img);
        if (!iname) continue;
        bool game = strstr(iname, "Assembly-CSharp") != nullptr;
        bool uis = strstr(iname, "UltimateInventorySystem") != nullptr;
        if (!game && !uis) continue;
        D("\n##### %s", iname);
        size_t n = il2cpp_image_get_class_count(img);
        for (size_t i = 0; i < n; i++) {
            Il2CppClass* k = il2cpp_image_get_class(img, i);
            const char* kn = il2cpp_class_get_name(k);
            if (!kn || kn[0] == '<' || strchr(kn, '`')) continue;   // generische Vorlagen nicht anfassen (Absturzgefahr)
            bool want = NameHasAny(kn, {"Inventory", "ItemCollection", "Storage", "Chest", "Toolbar", "ToolBar",
                                        "ItemStack", "Snapshot", "PlayerData", "Localiz", "ItemDefinition"});
            if (uis) want = want && NameHasAny(kn, {"Inventory", "ItemCollection", "ItemStack", "ItemDefinition", "Localiz", "InventorySystemManager"});
            if (!strcmp(kn, "InventorySystemManager")) want = true;
            // Auch verschachtelte Klassen in generischen Vorlagen sind selbst generisch: ueberspringen.
            bool generic = false;
            for (Il2CppClass* o = k; o && !generic; o = il2cpp_class_get_declaring_type(o))
                generic = il2cpp_class_is_generic(o) || strchr(il2cpp_class_get_name(o), '`');
            if (want && !generic) DumpClass(k);
        }
    }

    fclose(g_diag); g_diag = nullptr;
    Log("Diagnose geschrieben");
    return L"Diagnose gespeichert: SMTrainer-Diagnose.txt (neben SMTrainerCore.dll).";
}

// ---------------------------------------------------------------- Haupt-Thread-Dispatch
// Der Lader (SMTrainerLoader.dll) haengt im Spielfenster und fuehrt unsere Funktionen
// auf dem Haupt-Thread des Spiels aus.
static LoaderApi* g_api;

static void RunTrampoline(void* ctx) { (*(std::function<void()>*)ctx)(); }

static bool RunOnMain(std::function<void()> fn, UINT timeoutMs = 15000) {
    return g_api->RunOnMain(RunTrampoline, &fn, timeoutMs);
}

// ---------------------------------------------------------------- Oberflaeche
enum {
    ID_COLLS = 100, ID_ITEMS, ID_REFRESH, ID_AMOUNT, ID_SETAMOUNT, ID_DELETE,
    ID_SEARCH, ID_DEFS, ID_ADDAMOUNT, ID_ADD, ID_STATUS, ID_COLLSEARCH, ID_DIAG, ID_RELOAD, ID_FIND, ID_REPAIR, ID_REPAIRALL, ID_LANG
};
static HWND g_wnd, hColls, hCollSearch, hItems, hAmount, hSearch, hDefs, hAddAmount, hStatus;
static std::vector<int> g_defView;    // Indizes in g_defs, die der Filter zeigt
static std::vector<int> g_collView;   // Indizes in g_colls, die der Filter zeigt
static bool g_findActive = false;     // linke Liste auf Fundorte eines Items beschraenkt
static HFONT g_font;
static const UINT WM_TRAINER_STOP = WM_APP + 0x3B0;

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
    if (!RunOnMain([&] { msg = MT_LoadInventories(); })) msg = L"Spiel antwortet nicht (l\u00E4dt es gerade?).";
    FillColls(); FillDefs();
    g_stacks.clear(); FillItems();
    SetStatus(msg);
}

static void ReloadStacks(int keepSel = -1) {
    int c = SelColl();
    if (c < 0) { g_stacks.clear(); FillItems(); return; }
    std::wstring msg;
    Il2CppObject* coll = g_colls[c].coll;
    if (!RunOnMain([&] { msg = MT_LoadStacks(coll); })) msg = L"Spiel antwortet nicht.";
    FillItems();
    if (keepSel >= 0 && keepSel < (int)g_stacks.size())
        ListView_SetItemState(hItems, keepSel, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
    (void)msg;
}

static HWND MakeCtl(const wchar_t* cls, const wchar_t* text, DWORD style, int x, int y, int w, int h, int id, DWORD ex = 0) {
    HWND c = CreateWindowExW(ex, cls, text, WS_CHILD | WS_VISIBLE | style, x, y, w, h, g_wnd, (HMENU)(INT_PTR)id, g_self, nullptr);
    SendMessageW(c, WM_SETFONT, (WPARAM)g_font, TRUE);
    return c;
}

static LRESULT CALLBACK TrainerProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_CREATE: {
        g_wnd = h;
        MakeCtl(L"STATIC", L"Inventare und Lager (suchen):", 0, 10, 10, 300, 18, 0);
        hCollSearch = MakeCtl(L"EDIT", L"", WS_BORDER | ES_AUTOHSCROLL | WS_TABSTOP, 10, 30, 300, 24, ID_COLLSEARCH);
        hColls = MakeCtl(L"LISTBOX", L"", WS_BORDER | WS_VSCROLL | WS_HSCROLL | LBS_NOTIFY | LBS_NOINTEGRALHEIGHT | WS_TABSTOP, 10, 60, 300, 400, ID_COLLS);
        SendMessageW(hColls, LB_SETHORIZONTALEXTENT, 700, 0);
        MakeCtl(L"BUTTON", L"Aktualisieren", BS_PUSHBUTTON | WS_TABSTOP, 10, 468, 100, 28, ID_REFRESH);
        MakeCtl(L"BUTTON", L"Diagnose", BS_PUSHBUTTON | WS_TABSTOP, 114, 468, 84, 28, ID_DIAG);
        MakeCtl(L"BUTTON", L"Neu laden", BS_PUSHBUTTON | WS_TABSTOP, 202, 468, 90, 28, ID_RELOAD);

        MakeCtl(L"STATIC", L"Items:", 0, 320, 10, 200, 18, 0);
        MakeCtl(L"STATIC", L"Namen:", 0, 580, 10, 50, 18, 0);
        {
            HWND cb = MakeCtl(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, 630, 5, 130, 200, ID_LANG);
            SendMessageW(cb, CB_ADDSTRING, 0, (LPARAM)L"Wie im Spiel");
            SendMessageW(cb, CB_ADDSTRING, 0, (LPARAM)L"Deutsch");
            SendMessageW(cb, CB_ADDSTRING, 0, (LPARAM)L"English");
            SendMessageW(cb, CB_SETCURSEL, 0, 0);
        }
        hItems = MakeCtl(WC_LISTVIEWW, L"", WS_BORDER | LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS | WS_TABSTOP, 320, 30, 440, 358, ID_ITEMS);
        ListView_SetExtendedListViewStyle(hItems, LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES);
        LVCOLUMNW col{}; col.mask = LVCF_TEXT | LVCF_WIDTH;
        col.pszText = (LPWSTR)L"Name"; col.cx = 150; ListView_InsertColumn(hItems, 0, &col);
        col.pszText = (LPWSTR)L"ID"; col.cx = 105; ListView_InsertColumn(hItems, 1, &col);
        col.pszText = (LPWSTR)L"Anzahl"; col.cx = 52; ListView_InsertColumn(hItems, 2, &col);
        col.pszText = (LPWSTR)L"Zustand"; col.cx = 110; ListView_InsertColumn(hItems, 3, &col);
        MakeCtl(L"BUTTON", L"Reparieren", BS_PUSHBUTTON | WS_TABSTOP, 320, 394, 140, 28, ID_REPAIR);
        MakeCtl(L"BUTTON", L"Alle in diesem Inventar reparieren", BS_PUSHBUTTON | WS_TABSTOP, 466, 394, 294, 28, ID_REPAIRALL);
        MakeCtl(L"STATIC", L"Neue Anzahl:", 0, 320, 432, 80, 18, 0);
        hAmount = MakeCtl(L"EDIT", L"", WS_BORDER | ES_NUMBER | WS_TABSTOP, 400, 428, 80, 24, ID_AMOUNT);
        MakeCtl(L"BUTTON", L"Anzahl setzen", BS_PUSHBUTTON | WS_TABSTOP, 488, 426, 120, 28, ID_SETAMOUNT);
        MakeCtl(L"BUTTON", L"L\u00F6schen", BS_PUSHBUTTON | WS_TABSTOP, 616, 426, 144, 28, ID_DELETE);

        MakeCtl(L"STATIC", L"Item hinzuf\u00FCgen (Name oder ID suchen):", 0, 770, 10, 250, 18, 0);
        hSearch = MakeCtl(L"EDIT", L"", WS_BORDER | ES_AUTOHSCROLL | WS_TABSTOP, 770, 30, 250, 24, ID_SEARCH);
        hDefs = MakeCtl(L"LISTBOX", L"", WS_BORDER | WS_VSCROLL | WS_HSCROLL | LBS_NOTIFY | LBS_NOINTEGRALHEIGHT | WS_TABSTOP, 770, 60, 250, 360, ID_DEFS);
        SendMessageW(hDefs, LB_SETHORIZONTALEXTENT, 600, 0);
        MakeCtl(L"STATIC", L"Anzahl:", 0, 770, 432, 46, 18, 0);
        hAddAmount = MakeCtl(L"EDIT", L"1", WS_BORDER | ES_NUMBER | WS_TABSTOP, 816, 428, 56, 24, ID_ADDAMOUNT);
        MakeCtl(L"BUTTON", L"Hinzuf\u00FCgen", BS_PUSHBUTTON | WS_TABSTOP, 878, 426, 82, 28, ID_ADD);
        MakeCtl(L"BUTTON", L"Finden", BS_PUSHBUTTON | WS_TABSTOP, 964, 426, 56, 28, ID_FIND);

        hStatus = MakeCtl(L"STATIC", L"", SS_LEFT, 302, 474, 718, 36, ID_STATUS);
        PostMessageW(h, WM_COMMAND, ID_REFRESH, 0);
        return 0;
    }
    case WM_NOTIFY: {
        NMHDR* n = (NMHDR*)lp;
        if (n->idFrom == ID_ITEMS && n->code == LVN_ITEMCHANGED) {
            int s = SelStack();
            if (s >= 0) SetWindowTextW(hAmount, std::to_wstring(g_stacks[s].amount).c_str());
        }
        return 0;
    }
    case WM_COMMAND: {
        int id = LOWORD(wp), code = HIWORD(wp);
        if (id == ID_REFRESH) { Refresh(); return 0; }
        if (id == ID_RELOAD) { SetStatus(L"Lade Editor neu \u2026"); g_api->RequestReload(); return 0; }
        if (id == ID_DIAG) {
            SetStatus(L"Diagnose l\u00E4uft \u2026");
            std::wstring res;
            if (!RunOnMain([&] { res = MT_Diagnose(); }, 120000)) res = L"Spiel antwortet nicht.";
            SetStatus(res);
            return 0;
        }
        if (id == ID_COLLS && code == LBN_SELCHANGE) { SetWindowTextW(hAmount, L""); ReloadStacks(); SetStatus(L""); return 0; }
        if (id == ID_COLLSEARCH && code == EN_CHANGE) { FillColls(); g_stacks.clear(); FillItems(); return 0; }
        if (id == ID_SEARCH && code == EN_CHANGE) { FillDefs(); return 0; }
        if (id == ID_SETAMOUNT || id == ID_DELETE) {
            int c = SelColl(), s = SelStack();
            if (c < 0 || s < 0) { SetStatus(L"Bitte zuerst ein Inventar und ein Item ausw\u00E4hlen."); return 0; }
            Il2CppObject* coll = g_colls[c].coll; Il2CppObject* st = g_stacks[s].stack;
            std::wstring res;
            if (id == ID_SETAMOUNT) {
                bool ok; int v = ReadInt(hAmount, ok);
                if (!ok) { SetStatus(L"Bitte eine Zahl zwischen 0 und 1'000'000 eingeben."); return 0; }
                if (!RunOnMain([&] { res = (v == 0) ? MT_Delete(coll, st) : MT_SetAmount(coll, st, v); })) res = L"Spiel antwortet nicht.";
            } else {
                const std::wstring& nm = g_stacks[s].name.empty() ? g_stacks[s].id : g_stacks[s].name;
                std::wstring q = L"\u201E" + nm + L"\u201C wirklich aus diesem Inventar l\u00F6schen?";
                if (MessageBoxW(h, q.c_str(), L"Item l\u00F6schen", MB_YESNO | MB_ICONQUESTION) != IDYES) return 0;
                if (!RunOnMain([&] { res = MT_Delete(coll, st); })) res = L"Spiel antwortet nicht.";
            }
            ReloadStacks(s);
            SetStatus(res);
            return 0;
        }
        if (id == ID_LANG && code == CBN_SELCHANGE) {
            int lang = (int)SendMessageW((HWND)lp, CB_GETCURSEL, 0, 0);
            SetStatus(L"Lade Namen \u2026");
            std::wstring res;
            if (!RunOnMain([&] { res = MT_SetLanguage(lang); }, 60000)) res = L"Spiel antwortet nicht.";
            g_findActive = false;
            FillColls(); FillDefs(); g_stacks.clear(); FillItems();
            SetStatus(res);
            return 0;
        }
        if (id == ID_REPAIR || id == ID_REPAIRALL) {
            int c = SelColl(), st = SelStack();
            if (c < 0) { SetStatus(L"Bitte zuerst ein Inventar ausw\u00E4hlen."); return 0; }
            if (id == ID_REPAIR && st < 0) { SetStatus(L"Bitte ein Item ausw\u00E4hlen."); return 0; }
            Il2CppObject* coll = g_colls[c].coll;
            Il2CppObject* stack = id == ID_REPAIR ? g_stacks[st].stack : nullptr;
            std::wstring res;
            if (!RunOnMain([&] { res = MT_Repair(coll, stack); })) res = L"Spiel antwortet nicht.";
            ReloadStacks(st);
            SetStatus(res);
            return 0;
        }
        if (id == ID_FIND) {
            int d = (int)SendMessageW(hDefs, LB_GETCURSEL, 0, 0);
            if (d < 0 || d >= (int)g_defView.size()) { SetStatus(L"Bitte rechts ein Item ausw\u00E4hlen."); return 0; }
            Il2CppObject* def = g_defs[g_defView[d]].def;
            std::wstring res;
            if (!RunOnMain([&] { res = MT_Find(def); }, 60000)) res = L"Spiel antwortet nicht.";
            g_findActive = !g_found.empty();
            SetWindowTextW(hCollSearch, L"");
            FillColls(); g_stacks.clear(); FillItems();
            SetStatus(res);
            return 0;
        }
        if (id == ID_ADD) {
            int c = SelColl();
            int d = (int)SendMessageW(hDefs, LB_GETCURSEL, 0, 0);
            if (c < 0 || d < 0 || d >= (int)g_defView.size()) { SetStatus(L"Bitte links ein Inventar und rechts ein Item ausw\u00E4hlen."); return 0; }
            bool ok; int v = ReadInt(hAddAmount, ok);
            if (!ok || v == 0) { SetStatus(L"Bitte eine Anzahl zwischen 1 und 1'000'000 eingeben."); return 0; }
            Il2CppObject* coll = g_colls[c].coll; Il2CppObject* def = g_defs[g_defView[d]].def;
            std::wstring res;
            if (!RunOnMain([&] { res = MT_AddNew(coll, def, v); })) res = L"Spiel antwortet nicht.";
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
        PostQuitMessage(0);
        return 0;
    case WM_CLOSE:
        ShowWindow(h, SW_HIDE);   // Trainer bleibt geladen; erneutes Starten zeigt das Fenster wieder.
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
    RECT r{0, 0, 1030, 515};
    AdjustWindowRect(&r, WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX, FALSE);
    HWND w = CreateWindowExW(WS_EX_TOPMOST, L"SMTrainerWnd", L"Survival Machine \u2013 Inventar-Editor (v0.10.0)",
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
    Log("Editor v0.10.0 gestartet");
    HMODULE ga = GetModuleHandleW(L"GameAssembly.dll");
    char missing[1024];
    if (!ga || !il2cpp_load_api(ga, missing, sizeof(missing))) {
        Log("Fehlende Exporte: %s", ga ? missing : "GameAssembly.dll");
        MessageBoxW(nullptr, L"Die Spiel-Version wird nicht unterst\u00FCtzt (Details in SMTrainer.log).", L"SM Trainer", MB_ICONERROR | MB_TOPMOST);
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
        Log("Editor reagiert nicht, alte Version bleibt im Speicher");
        return false;
    }
    CloseHandle(g_uiThread);
    g_uiThread = nullptr;
    Log("Editor entladen");
    return true;
}

BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        g_self = inst;
        DisableThreadLibraryCalls(inst);
    }
    return TRUE;
}
