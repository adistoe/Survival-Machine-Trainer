// Changes and freezes the time of day.
#pragma once
#include <cstdint>
#include <string>

#include "unity/il2cpp_api.h"
#include "unity/scene.h"

// Keeps the time of day. The time itself is set back, as the machine stops when the clock of the game has no speed.
extern Held g_clock;

struct FrozenTime {
    Il2CppObject* clock;
    uint64_t time;
    int32_t stage;
};

extern FrozenTime g_frozen;

void UpdateTime();
std::wstring MT_SetTime(int to, bool middle);
