#include "unity/il2cpp_api.h"

#include <windows.h>

#include <cstring>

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
