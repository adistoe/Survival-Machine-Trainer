#include "game/tweaks.h"

#include <map>
#include <string>
#include <utility>

#include "unity/il2cpp.h"
#include "unity/il2cpp_api.h"
#include "unity/scene.h"

float HealthVal(Il2CppObject* health, const char* getter) {
    bool ok;
    Il2CppObject* r = health ? CallByName(health, getter, {}, &ok) : nullptr;
    return r ? *(float*)il2cpp_object_unbox(r) : -1;
}

std::map<std::pair<Il2CppObject*, std::string>, Tweak> g_tweaks;

void SetBool(Il2CppObject* o, const char* setter, bool on) {
    if (const MethodInfo* m = FindMethod(il2cpp_object_get_class(o), setter, 1))
        Call(m, o, {&on});
    else
        LogOnce(std::string("method not found: ") + setter);
}
