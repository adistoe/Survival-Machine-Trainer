// Minimal IL2CPP runtime API, resolved at runtime from GameAssembly.dll.
#pragma once
#include <windows.h>
#include <cstdint>
#include <cstddef>

typedef void Il2CppDomain;
typedef void Il2CppAssembly;
typedef void Il2CppImage;
typedef void Il2CppClass;
typedef void MethodInfo;
typedef void Il2CppType;
typedef void Il2CppObject;
typedef void Il2CppString;
typedef void Il2CppArray;

#define IL2CPP_FUNCS(X)                                                                                                \
    X(Il2CppDomain*, il2cpp_domain_get, ())                                                                            \
    X(const Il2CppAssembly**, il2cpp_domain_get_assemblies, (const Il2CppDomain*, size_t*))                            \
    X(const Il2CppImage*, il2cpp_assembly_get_image, (const Il2CppAssembly*))                                          \
    X(size_t, il2cpp_image_get_class_count, (const Il2CppImage*))                                                      \
    X(Il2CppClass*, il2cpp_image_get_class, (const Il2CppImage*, size_t))                                              \
    X(const char*, il2cpp_image_get_name, (const Il2CppImage*))                                                        \
    X(const char*, il2cpp_class_get_name, (Il2CppClass*))                                                              \
    X(const char*, il2cpp_class_get_namespace, (Il2CppClass*))                                                         \
    X(Il2CppClass*, il2cpp_class_get_parent, (Il2CppClass*))                                                           \
    X(const MethodInfo*, il2cpp_class_get_methods, (Il2CppClass*, void**))                                             \
    X(const Il2CppType*, il2cpp_class_get_type, (Il2CppClass*))                                                        \
    X(Il2CppClass*, il2cpp_class_from_type, (const Il2CppType*))                                                       \
    X(bool, il2cpp_class_is_valuetype, (const Il2CppClass*))                                                           \
    X(int32_t, il2cpp_class_value_size, (Il2CppClass*, uint32_t*))                                                     \
    X(Il2CppClass*, il2cpp_class_get_element_class, (Il2CppClass*))                                                    \
    X(bool, il2cpp_class_is_assignable_from, (Il2CppClass*, Il2CppClass*))                                             \
    X(const char*, il2cpp_method_get_name, (const MethodInfo*))                                                        \
    X(uint32_t, il2cpp_method_get_param_count, (const MethodInfo*))                                                    \
    X(const Il2CppType*, il2cpp_method_get_param, (const MethodInfo*, uint32_t))                                       \
    X(uint32_t, il2cpp_method_get_flags, (const MethodInfo*, uint32_t*))                                               \
    X(Il2CppObject*, il2cpp_type_get_object, (const Il2CppType*))                                                      \
    X(Il2CppObject*, il2cpp_runtime_invoke, (const MethodInfo*, void*, void**, Il2CppObject**))                        \
    X(Il2CppClass*, il2cpp_object_get_class, (Il2CppObject*))                                                          \
    X(void*, il2cpp_object_unbox, (Il2CppObject*))                                                                     \
    X(Il2CppString*, il2cpp_string_new, (const char*))                                                                 \
    X(int32_t, il2cpp_string_length, (Il2CppString*))                                                                  \
    X(uint16_t*, il2cpp_string_chars, (Il2CppString*))                                                                 \
    X(uint32_t, il2cpp_array_length, (Il2CppArray*))                                                                   \
    X(void*, il2cpp_class_get_fields, (Il2CppClass*, void**))                                                          \
    X(const char*, il2cpp_field_get_name, (void*))                                                                     \
    X(const Il2CppType*, il2cpp_field_get_type, (void*))                                                               \
    X(size_t, il2cpp_field_get_offset, (void*))                                                                        \
    X(int, il2cpp_field_get_flags, (void*))                                                                            \
    X(const Il2CppType*, il2cpp_method_get_return_type, (const MethodInfo*))                                           \
    X(const char*, il2cpp_method_get_param_name, (const MethodInfo*, uint32_t))                                        \
    X(char*, il2cpp_type_get_name, (const Il2CppType*))                                                                \
    X(bool, il2cpp_class_is_generic, (const Il2CppClass*))                                                             \
    X(Il2CppClass*, il2cpp_class_get_declaring_type, (Il2CppClass*))                                                   \
    X(void*, il2cpp_class_get_field_from_name, (Il2CppClass*, const char*))                                            \
    X(int, il2cpp_type_get_type, (const Il2CppType*))                                                                  \
    X(Il2CppObject*, il2cpp_object_new, (Il2CppClass*))

// NOLINTBEGIN(bugprone-macro-parentheses): types and parameter lists cannot be in parentheses
#define IL2CPP_DECL(ret, name, args)                                                                                   \
    typedef ret(*name##_t) args;                                                                                       \
    extern name##_t name;
IL2CPP_FUNCS(IL2CPP_DECL)
#undef IL2CPP_DECL
// NOLINTEND(bugprone-macro-parentheses)

// Functions the trainer can do without, null if the game does not have them
struct OptionalIl2Cpp {
    uintptr_t (*handleNew)(Il2CppObject*, bool) = nullptr;
    void (*handleFree)(uintptr_t) = nullptr;
    void (*setField)(Il2CppObject*, void*, void*) = nullptr;
};

extern OptionalIl2Cpp g_il2cpp;

bool il2cpp_load_api(HMODULE gameAssembly, char* missingOut, size_t missingLen);
void LoadOptionalIl2Cpp(HMODULE gameAssembly);
