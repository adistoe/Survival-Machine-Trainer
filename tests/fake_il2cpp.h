// Invented classes behind the IL2CPP functions that the lookups need.
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "unity/il2cpp_api.h"

namespace fake {

struct Class;

struct Method {
    std::string name;
    std::vector<Class*> params;
};

struct Field {
    std::string name;
    size_t offset;
};

struct Class {
    std::string name;
    Class* parent = nullptr;
    std::vector<Method> methods = {};
    std::vector<Field> fields = {};
    std::string space = {};
};

struct Object {
    Class* cls;
    float speed = 0;
    int32_t count = 0;
};

// Types and classes are the same thing here.
inline void Install() {
    il2cpp_class_get_name = [](Il2CppClass* k) { return ((Class*)k)->name.c_str(); };
    il2cpp_class_get_namespace = [](Il2CppClass* k) { return ((Class*)k)->space.c_str(); };
    il2cpp_class_get_parent = [](Il2CppClass* k) { return (Il2CppClass*)((Class*)k)->parent; };
    il2cpp_class_from_type = [](const Il2CppType* t) { return (Il2CppClass*)t; };
    il2cpp_object_get_class = [](Il2CppObject* o) { return (Il2CppClass*)((Object*)o)->cls; };
    il2cpp_class_get_methods = [](Il2CppClass* k, void** at) {
        auto& all = ((Class*)k)->methods;
        size_t i = (size_t)*at;
        *at = (void*)(i + 1);
        return i < all.size() ? (const MethodInfo*)&all[i] : nullptr;
    };
    il2cpp_method_get_name = [](const MethodInfo* m) { return ((const Method*)m)->name.c_str(); };
    il2cpp_method_get_param_count = [](const MethodInfo* m) { return (uint32_t)((const Method*)m)->params.size(); };
    il2cpp_method_get_param = [](const MethodInfo* m, uint32_t i) {
        return (const Il2CppType*)((const Method*)m)->params[i];
    };
    il2cpp_class_get_field_from_name = [](Il2CppClass* k, const char* name) {
        for (Field& f : ((Class*)k)->fields)
            if (f.name == name)
                return (void*)&f;
        return (void*)nullptr;
    };
    il2cpp_field_get_offset = [](void* f) { return ((Field*)f)->offset; };
}

}  // namespace fake
