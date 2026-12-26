#include "game/diagnostics.h"

#include <windows.h>

#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <initializer_list>
#include <string>

#include "core/app.h"
#include "core/text.h"
#include "game/item_collections.h"
#include "lang/lang.h"
#include "unity/il2cpp.h"
#include "unity/il2cpp_api.h"
#include "unity/scene.h"
#include "win/handles.h"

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

static bool IsUnityBase(const char* name) {
    for (const char* base : {"Object", "MonoBehaviour", "Behaviour", "Component", "ScriptableObject",
                             "NetworkBehaviour", "SimulationBehaviour"})
        if (!strcmp(name, base))
            return true;
    return false;
}

// Kinds of types, as in the metadata of IL2CPP
enum {
    TYPE_BOOL = 0x02,
    TYPE_INT = 0x08,
    TYPE_UINT = 0x09,
    TYPE_FLOAT = 0x0c,
    TYPE_STRING = 0x0e,
    TYPE_CLASS = 0x12,
    TYPE_ARRAY = 0x14,
    TYPE_GENERIC = 0x15,
    TYPE_OBJECT = 0x1c,
    TYPE_LIST_ARRAY = 0x1d,
};

static bool IsReference(const Il2CppType* t) {
    switch (il2cpp_type_get_type(t)) {
    case TYPE_STRING:
    case TYPE_CLASS:
    case TYPE_ARRAY:
    case TYPE_OBJECT:
    case TYPE_LIST_ARRAY:
        return true;
    case TYPE_GENERIC: {
        Il2CppClass* k = il2cpp_class_from_type(t);
        return k && !il2cpp_class_is_valuetype(k);
    }
    }
    return false;
}

static std::string ReferenceText(Il2CppObject* v, bool isString) {
    if (!v)
        return " = null";
    Il2CppClass* k = il2cpp_object_get_class(v);
    std::string text = " = <" + ClassName(k) + ">";
    if (isString)
        return text + " = \"" + Narrow(StrW((Il2CppString*)v)) + "\"";
    if (g_classes.itemCollection && il2cpp_class_is_assignable_from(g_classes.itemCollection, k))
        text += " -> ItemCollection \"" + Narrow(StrW((Il2CppString*)CallByName(v, "get_Name"))) + "\" with " +
                std::to_string(CountStacks(v)) + " stacks";
    return text;
}

// Only real object references are followed (no raw pointers, no structs).
static std::string FieldText(Il2CppObject* obj, void* field) {
    const Il2CppType* t = il2cpp_field_get_type(field);
    const int kind = il2cpp_type_get_type(t);
    uint8_t* addr = (uint8_t*)obj + il2cpp_field_get_offset(field);
    switch (kind) {
    case TYPE_INT:
        return " = " + std::to_string(*(int32_t*)addr);
    case TYPE_UINT:
        return " = " + std::to_string(*(uint32_t*)addr);
    case TYPE_BOOL:
        return *(bool*)addr ? " = true" : " = false";
    case TYPE_FLOAT: {
        char text[32];
        snprintf(text, sizeof(text), " = %g", *(float*)addr);
        return text;
    }
    }
    return IsReference(t) ? ReferenceText(*(Il2CppObject**)addr, kind == TYPE_STRING) : " (not read)";
}

// Prints the instance fields of an object with their current values.
static void DumpFields(Il2CppObject* obj, const char* indent) {
    for (Il2CppClass* k = il2cpp_object_get_class(obj); k; k = il2cpp_class_get_parent(k)) {
        const char* kn = il2cpp_class_get_name(k);
        if (!kn || IsUnityBase(kn))
            break;
        void* it = nullptr;
        while (void* f = il2cpp_class_get_fields(k, &it)) {
            if (il2cpp_field_get_flags(f) & 0x10)
                continue;  // static
            D("%s%s %s%s", indent, TypeName(il2cpp_field_get_type(f)).c_str(), il2cpp_field_get_name(f),
              FieldText(obj, f).c_str());
        }
    }
}

static void DumpComponents(Il2CppObject* go) {
    if (!go || !g_classes.gameObject || !g_classes.component)
        return;
    const MethodInfo* get = FindMethodPrefix(g_classes.gameObject, "GetComponents", {"Type"});
    if (!get || il2cpp_method_get_param_count(get) != 1)
        return;
    std::string comps;
    for (Il2CppObject* c : ListItems(Call(get, go, {TypeObject(g_classes.component)})))
        comps += ClassName(il2cpp_object_get_class(c)) + ", ";
    D("    Components: %s", comps.c_str());
}

// Up to two active objects of a class
static void DumpExamples(const char* className) {
    Il2CppClass* k = FindClass("", className);
    if (!k) {
        D("\nCLASS %s: not present", className);
        return;
    }
    auto objs = FindSceneObjects(k);
    D("\nCLASS %s: %zu active objects", ClassName(k).c_str(), objs.size());
    for (size_t i = 0; i < objs.size() && i < 2; i++) {
        Il2CppObject* go = CallByName(objs[i], "get_gameObject");
        D("  EXAMPLE on GameObject \"%s\" (%s)", Narrow(UnityName(go)).c_str(),
          ClassName(il2cpp_object_get_class(objs[i])).c_str());
        DumpComponents(go);
        DumpFields(objs[i], "    ");
    }
}

// Only health/damage classes from the character controller
static bool IsWantedInController(Il2CppClass* k, const char* name) {
    if (il2cpp_class_is_generic(k))
        return false;
    for (const char* want :
         {"Health", "CharacterHealth", "DamageData", "IDamageTarget", "IDamageSource", "DamageProcessor"})
        if (!strcmp(name, want))
            return true;
    return false;
}

static bool IsWanted(Il2CppClass* k, const char* name, bool game, bool inventorySystem) {
    bool want = game && NameHasAny(name, {"Repair", "WeakPoint", "StructureHealth", "Structure", "EnemyController",
                                          "Zombie", "NetworkHealth", "Damage", "Kill", "Death", "EnemySpawner",
                                          "WaveManager", "Achievement", "PlayerStat", "Statistic", "Vehicle"});
    if (inventorySystem)
        want = want && NameHasAny(name, {"Inventory", "ItemCollection", "ItemStack", "ItemDefinition", "Localiz",
                                         "InventorySystemManager"});
    if (!want && strcmp(name, "InventorySystemManager") != 0)
        return false;
    // Nested classes inside generic definitions are generic too: skip them.
    for (Il2CppClass* o = k; o; o = il2cpp_class_get_declaring_type(o))
        if (il2cpp_class_is_generic(o) || strchr(il2cpp_class_get_name(o), '`'))
            return false;
    return true;
}

static void DumpImage(const Il2CppImage* img) {
    const char* iname = il2cpp_image_get_name(img);
    if (!iname)
        return;
    const bool game = strstr(iname, "Assembly-CSharp") != nullptr;
    const bool inventorySystem = strstr(iname, "UltimateInventorySystem") != nullptr;
    const bool controller = strstr(iname, "Opsive.UltimateCharacterController.dll") != nullptr;
    if (!game && !inventorySystem && !controller)
        return;
    D("\n##### %s", iname);
    const size_t n = il2cpp_image_get_class_count(img);
    for (size_t i = 0; i < n; i++) {
        Il2CppClass* k = il2cpp_image_get_class(img, i);
        const char* kn = il2cpp_class_get_name(k);
        if (!kn || kn[0] == '<' || strchr(kn, '`'))
            continue;  // never touch generic type definitions (crash risk)
        if (controller ? IsWantedInController(k, kn) : IsWanted(k, kn, game, inventorySystem))
            DumpClass(k);
    }
}

static win::File OpenDiagnostics() {
    wchar_t path[MAX_PATH];
    wcscpy(path, g_app.logPath);
    wchar_t* slash = wcsrchr(path, L'\\');
    wcscpy(slash ? slash + 1 : path, L"SMTrainer-Diagnostics.txt");
    return win::File(_wfopen(path, L"w"));
}

std::wstring MT_Diagnose() {
    std::string err;
    if (!InitApi(err))
        return W(err);
    win::File file = OpenDiagnostics();
    if (!file)
        return T(L"Could not write the diagnostics file.");
    g_diag = file.get();

    D("\n=== Runtime: machine and enemies ===");
    for (const char* cn : {"WeakPoint", "StructureHealth", "Structure", "WeakPointSystem", "EnemyController",
                           "NetworkHealth", "VehicleHealth", "MachineHealth"})
        DumpExamples(cn);

    D("\n=== Classes ===");
    size_t count = 0;
    const Il2CppAssembly** asms = il2cpp_domain_get_assemblies(il2cpp_domain_get(), &count);
    for (size_t a = 0; a < count; a++)
        DumpImage(il2cpp_assembly_get_image(asms[a]));

    g_diag = nullptr;
    Log("Diagnostics written");
    return T(L"Diagnostics saved: SMTrainer-Diagnostics.txt (next to SMTrainerCore.dll).");
}
