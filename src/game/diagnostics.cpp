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
            else if (g_classes.itemCollection && il2cpp_class_is_assignable_from(g_classes.itemCollection, vk))
                extra = " -> ItemCollection \"" + Narrow(StrW((Il2CppString*)CallByName(v, "get_Name"))) + "\" with " +
                        std::to_string(CountStacks(v)) + " stacks";
            D("%s%s %s = <%s>%s", indent, tn.c_str(), fn, ClassName(vk).c_str(), extra.c_str());
        }
    }
}

std::wstring MT_Diagnose() {
    std::string err;
    if (!InitApi(err))
        return W(err);
    wchar_t path[MAX_PATH];
    wcscpy(path, g_app.logPath);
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
            if (go && g_classes.gameObject && g_classes.component)
                if (const MethodInfo* gc = FindMethodPrefix(g_classes.gameObject, "GetComponents", {"Type"}))
                    if (il2cpp_method_get_param_count(gc) == 1) {
                        std::string comps;
                        for (Il2CppObject* c : ListItems(Call(gc, go, {TypeObject(g_classes.component)})))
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
