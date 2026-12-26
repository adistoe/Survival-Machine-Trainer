// Calls methods and reads fields of game objects by name.
#pragma once
#include <string>
#include <vector>

#include "unity/il2cpp_api.h"

std::wstring StrW(Il2CppString* s);
std::string ClassName(Il2CppClass* k);

// Finds a class in all loaded assemblies. nsPrefix filters the namespace (empty = any).
Il2CppClass* FindClass(const char* nsPrefix, const char* name);

// Finds a method in the class and its base classes (most derived first,
// so that overridden virtual methods are resolved correctly).
// paramTypes: expected class names of the parameters (nullptr entry = any).
const MethodInfo* FindMethod(Il2CppClass* k, const char* name, int argc, std::vector<const char*> paramTypes = {},
                             bool suffixMatch = false);

extern std::string g_lastError;

// Finds a method whose leading parameters match prefixTypes. Additional (optional)
// parameters are allowed; the overload with the fewest parameters is preferred.
const MethodInfo* FindMethodPrefix(Il2CppClass* k, const char* name, std::vector<const char*> prefixTypes);

// Calls a method found via FindMethodPrefix and fills optional parameters
// with default values (null or 0/false).
Il2CppObject* CallPrefix(const MethodInfo* m, void* obj, std::vector<void*> args, bool* ok);

// Invokes a method. Errors (managed exceptions from the game) end up in g_lastError.
Il2CppObject* Call(const MethodInfo* m, void* obj, std::vector<void*> args, bool* ok = nullptr);

// Invokes an instance method by name on the object's runtime class.
Il2CppObject* CallByName(Il2CppObject* obj, const char* name, std::vector<void*> args = {}, bool* ok = nullptr);
int UnboxInt(Il2CppObject* boxed, int def = 0);

// Reads an IReadOnlyList / List / ResizableArray / array into a vector.
std::vector<Il2CppObject*> ListItems(Il2CppObject* list);
Il2CppObject* TypeObject(Il2CppClass* k);

// Reads a reference field of an object by name.
Il2CppObject* FieldObj(Il2CppObject* obj, const char* name);
bool BoolCall(Il2CppObject* obj, const char* m);
void* FieldPtr(Il2CppObject* obj, const char* name);
bool IsKind(Il2CppObject* obj, const char* name);
