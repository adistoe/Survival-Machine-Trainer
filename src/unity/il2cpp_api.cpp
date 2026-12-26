#include "unity/il2cpp_api.h"

#include <windows.h>

#include <cstring>

#define IL2CPP_DEF(ret, name, args) name##_t name = nullptr;
IL2CPP_FUNCS(IL2CPP_DEF)
#undef IL2CPP_DEF

OptionalIl2Cpp g_il2cpp;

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

template <class F>
static void LoadOptional(HMODULE ga, const char* name, F& target) {
    target = (F)(void*)GetProcAddress(ga, name);
}

void LoadOptionalIl2Cpp(HMODULE ga) {
    LoadOptional(ga, "il2cpp_gchandle_new", g_il2cpp.handleNew);
    LoadOptional(ga, "il2cpp_gchandle_free", g_il2cpp.handleFree);
    LoadOptional(ga, "il2cpp_field_set_value_object", g_il2cpp.setField);
}
