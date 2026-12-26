// Changes fields of game objects and remembers their original values.
#pragma once
#include <map>
#include <string>
#include <utility>

#include "unity/il2cpp.h"
#include "unity/il2cpp_api.h"
#include "unity/scene.h"

float HealthVal(Il2CppObject* health, const char* getter);

// Changed fields with their original value. If the game changes a field in the meantime, its new value becomes the
// original.
struct Tweak {
    double original, set;
};

extern std::map<std::pair<Il2CppObject*, std::string>, Tweak> g_tweaks;

template <class V>
double Original(Il2CppObject* o, const char* field) {
    V* p = (V*)FieldPtr(o, field);
    if (!p) {
        LogOnce(std::string("field not found: ") + field);
        return 0;
    }
    auto it = g_tweaks.find({o, field});
    return it != g_tweaks.end() && (V)it->second.set == *p ? it->second.original : (double)*p;
}

template <class V>
bool Changed(Il2CppObject* o, const char* field) {
    V* p = (V*)FieldPtr(o, field);
    auto it = g_tweaks.find({o, field});
    return p && it != g_tweaks.end() && (V)it->second.set != *p;
}

template <class V>
void SetField(Il2CppObject* o, const char* field, double value) {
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

void SetBool(Il2CppObject* o, const char* setter, bool on);
