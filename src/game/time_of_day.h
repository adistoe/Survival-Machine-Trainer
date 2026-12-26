// Changes and freezes the time of day.
#pragma once
#include <cstdint>
#include <string>

#include "unity/il2cpp_api.h"
#include "unity/scene.h"

struct FrozenTime {
    Il2CppObject* clock;
    uint64_t time;
    int32_t stage;
};

struct TimeState {
    Held clocks;
    FrozenTime frozen = {};
};

extern TimeState g_time;

// Keeps the time of day. The time itself is set back, as the machine stops when the clock of the game has no speed.
void UpdateTime();
std::wstring MT_SetTime(int to, bool middle);
