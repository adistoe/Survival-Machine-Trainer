#include "unity/il2cpp.h"

#include <cstdint>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

#include "core/app.h"
#include "core/text.h"
#include "unity/il2cpp_api.h"

std::wstring StrW(Il2CppString* s) {
    if (!s)
        return L"";
    int32_t n = il2cpp_string_length(s);
    const uint16_t* c = il2cpp_string_chars(s);
    if (!c || n <= 0)
        return L"";
    return std::wstring((const wchar_t*)c, (size_t)n);
}

std::string ClassName(Il2CppClass* k) {
    if (!k)
        return "?";
    std::string ns = il2cpp_class_get_namespace(k) ? il2cpp_class_get_namespace(k) : "";
    std::string n = il2cpp_class_get_name(k) ? il2cpp_class_get_name(k) : "";
    return ns.empty() ? n : ns + "." + n;
}

Il2CppClass* FindClass(const char* nsPrefix, const char* name) {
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

const MethodInfo* FindMethod(Il2CppClass* k, const char* name, int argc, std::vector<const char*> paramTypes,
                             bool suffixMatch) {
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

std::string g_lastError;

const MethodInfo* FindMethodPrefix(Il2CppClass* k, const char* name, std::vector<const char*> prefixTypes) {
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

Il2CppObject* CallPrefix(const MethodInfo* m, void* obj, std::vector<void*> args, bool* ok) {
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

Il2CppObject* Call(const MethodInfo* m, void* obj, std::vector<void*> args, bool* ok) {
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

Il2CppObject* CallByName(Il2CppObject* obj, const char* name, std::vector<void*> args, bool* ok) {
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
    return Call(m, obj, std::move(args), ok);
}

int UnboxInt(Il2CppObject* boxed, int def) {
    return boxed ? *(int32_t*)il2cpp_object_unbox(boxed) : def;
}

std::vector<Il2CppObject*> ListItems(Il2CppObject* list) {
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

Il2CppObject* TypeObject(Il2CppClass* k) {
    return il2cpp_type_get_object(il2cpp_class_get_type(k));
}

Il2CppObject* FieldObj(Il2CppObject* obj, const char* name) {
    if (!obj)
        return nullptr;
    for (Il2CppClass* k = il2cpp_object_get_class(obj); k; k = il2cpp_class_get_parent(k)) {
        void* f = il2cpp_class_get_field_from_name(k, name);
        if (f)
            return *(Il2CppObject**)((uint8_t*)obj + il2cpp_field_get_offset(f));
    }
    return nullptr;
}

bool BoolCall(Il2CppObject* obj, const char* m) {
    bool ok;
    Il2CppObject* r = CallByName(obj, m, {}, &ok);
    return ok && r && *(bool*)il2cpp_object_unbox(r);
}

void* FieldPtr(Il2CppObject* obj, const char* name) {
    for (Il2CppClass* k = obj ? il2cpp_object_get_class(obj) : nullptr; k; k = il2cpp_class_get_parent(k))
        if (void* f = il2cpp_class_get_field_from_name(k, name))
            return (uint8_t*)obj + il2cpp_field_get_offset(f);
    return nullptr;
}

bool IsKind(Il2CppObject* obj, const char* name) {
    for (Il2CppClass* k = obj ? il2cpp_object_get_class(obj) : nullptr; k; k = il2cpp_class_get_parent(k))
        if (!strcmp(il2cpp_class_get_name(k), name))
            return true;
    return false;
}
