// Finds objects in the running game and keeps them between two updates.
#pragma once
#include <windows.h>

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "unity/il2cpp_api.h"

struct Api {
    bool ready = false;
    Il2CppClass* inventory = nullptr;  // Opsive ... Inventory
    Il2CppClass* itemCollection = nullptr;
    Il2CppClass* itemInfo = nullptr;    // struct
    Il2CppClass* itemAmount = nullptr;  // struct
    Il2CppClass* itemDefinition = nullptr;
    Il2CppClass* manager = nullptr;  // InventorySystemManager
    Il2CppClass* unityObject = nullptr;
    Il2CppClass* component = nullptr;
    Il2CppClass* resources = nullptr;
    Il2CppClass* gameObject = nullptr;
};

extern Api g_classes;

bool InitApi(std::string& err);
std::wstring UnityName(Il2CppObject* obj);

// All active objects of a type in the scene.
std::vector<Il2CppObject*> FindSceneObjects(Il2CppClass* k);
void LogOnce(const std::string& s);

// Game objects kept between two updates. A handle stops the garbage collector from reusing their memory,
// and m_CachedPtr becomes null as soon as Unity destroys the object.
struct Held {
    std::vector<Il2CppObject*> objects;
    std::vector<uintptr_t> handles;
    DWORD at = 0;

    void Clear() {
        if (g_il2cpp.handleFree)
            for (uintptr_t h : handles)
                g_il2cpp.handleFree(h);
        handles.clear();
        objects.clear();
        at = 0;
    }

    void Set(const std::vector<Il2CppObject*>& list) {
        std::vector<uintptr_t> fresh;
        if (g_il2cpp.handleNew)
            for (Il2CppObject* o : list)
                if (o)
                    fresh.push_back(g_il2cpp.handleNew(o, false));
        Clear();
        handles = std::move(fresh);
        objects = list;
        at = GetTickCount() | 1;
    }

    bool Old(DWORD ms) const { return !at || !g_il2cpp.handleNew || GetTickCount() - at >= ms; }
};

bool Alive(Il2CppObject* o);
std::vector<Il2CppObject*> HeldObjects(Held& held, const char* className, DWORD ms);
