#include "game/time_of_day.h"

#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

#include "core/text.h"
#include "lang/lang.h"
#include "unity/il2cpp.h"
#include "unity/il2cpp_api.h"
#include "unity/scene.h"

TimeState g_time;

void UpdateTime() {
    std::vector<Il2CppObject*> clocks = HeldObjects(g_time.clocks, "DayAndNightTimeMenager", 2000);
    if (clocks.empty()) {
        g_time.frozen = {};
        return;
    }
    Il2CppObject* c = clocks[0];
    uint64_t* time = (uint64_t*)FieldPtr(c, "currentTime");  // DateTime: 100 ns steps, the upper two bits are flags
    int32_t* stage = (int32_t*)FieldPtr(c, "_currentDayStage");
    if (!time || !stage) {
        LogOnce("clock of the game not found");
        return;
    }
    if (!BoolCall(c, "get_HasStateAuthority"))
        return;
    const uint64_t ticks = ~0ULL >> 2, now = *time & ticks, kept = g_time.frozen.time & ticks,
                   tenMinutes = 6000000000ULL;
    // Jumps made by the game count, and day or night that has just begun is kept instead of starting again and again
    if (g_time.frozen.clock != c || g_time.frozen.stage != *stage ||
        (now > kept ? now - kept : kept - now) > tenMinutes)
        g_time.frozen = {c, *time, *stage};
    else
        *time = g_time.frozen.time;
}

// Moves the clock to the day, the dusk or the night: shortly after its beginning or to its middle. As in the game
// itself, time only goes forward.
enum { TIME_DAY, TIME_DUSK, TIME_NIGHT };

std::wstring MT_SetTime(int to, bool middle) {
    std::string err;
    if (!InitApi(err))
        return W(err);
    std::vector<Il2CppObject*> clocks = HeldObjects(g_time.clocks, "DayAndNightTimeMenager", 0);
    if (clocks.empty())
        return T(L"Player not found. Load a save first.");
    Il2CppObject* c = clocks[0];
    if (!BoolCall(c, "get_HasStateAuthority"))
        return T(L"Only the host can change the time of day.");
    uint64_t* time = (uint64_t*)FieldPtr(c, "currentTime");
    int32_t* stage = (int32_t*)FieldPtr(c, "_currentDayStage");  // 1 = day, 2 = night, 3 = dusk
    int64_t *day = (int64_t*)FieldPtr(c, "dayTime"), *dusk = (int64_t*)FieldPtr(c, "eveningTime"),
            *night = (int64_t*)FieldPtr(c, "nightTime");
    const int64_t hour = 36000000000LL, full = 24 * hour;
    if (!time || !stage || !day || !dusk || !night || *day <= 0 || *dusk <= *day || *night <= *dusk || *night >= full) {
        LogOnce("times of the day not found");
        return T(L"The time of day cannot be changed right now.");
    }
    const uint64_t ticks = ~0ULL >> 2;
    int64_t now = (int64_t)(*time & ticks), clock = now % full;
    int64_t begin = to == TIME_DAY ? *day : to == TIME_DUSK ? *dusk : *night;
    int64_t length = (to == TIME_DAY ? *dusk : to == TIME_DUSK ? *night : *day + full) - begin;
    int64_t target = now - clock + begin + (middle ? length / 2 : std::min(hour, length / 4));
    // Still the same day or night
    if (*stage == (to == TIME_DAY ? 1 : to == TIME_DUSK ? 3 : 2)) {
        if (to == TIME_NIGHT && clock < *day)
            target -= full;
    } else if (target <= now)
        target += full;
    *time = (*time & ~ticks) | (uint64_t)target;
    g_time.frozen = {};  // a frozen clock stays at the new time
    return T(L"The time of day was changed.");
}
