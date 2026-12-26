#include "game/weather.h"

#include <cmath>
#include <cstdint>

#include "game/tweaks.h"
#include "unity/il2cpp.h"
#include "unity/il2cpp_api.h"
#include "unity/scene.h"

WeatherState g_weatherState;

static void SetStorm(Il2CppObject* w, Storm s) {
    Il2CppClass* k = il2cpp_object_get_class(w);
    const MethodInfo *start = FindMethod(k, "set_stormStartMinute", 1), *end = FindMethod(k, "set_stormEndMinute", 1),
                     *forced = FindMethod(k, "set__isForced", 1);
    if (!start || !end || !forced) {
        LogOnce("blizzard not found");
        return;
    }
    Call(start, w, {&s.start});
    Call(end, w, {&s.end});
    Call(forced, w, {&s.forced});
}

// The game blends slowly between two kinds of weather, with fog or darkness in between. This ends the blending.
static void FinishWeatherChange(Il2CppObject* w) {
    Il2CppObject* sky = FieldObj(w, "weatherController");
    uint8_t* changing = (uint8_t*)FieldPtr(sky, "m_isWeatherChanging");
    float* start = (float*)FieldPtr(sky, "m_weatherTransitionStart");
    if (!changing || !start) {
        LogOnce("change of the weather not found");
        return;
    }
    if (*changing)
        *start = -1e9f;
}

// Sets the times of the blizzard, or gives them back to the game. Returns whether they are new.
static bool UpdateStorm(Il2CppObject* w, int weather) {
    WeatherState& state = g_weatherState;
    Il2CppObject* f = CallByName(w, "get__isForced");
    Storm now{HealthVal(w, "get_stormStartMinute"), HealthVal(w, "get_stormEndMinute"),
              f ? *(int32_t*)il2cpp_object_unbox(f) : 0};
    const bool ours = state.stormOn && now == state.stormSet;
    if (weather == WEATHER_GAME) {
        if (ours)
            SetStorm(w, state.stormOriginal);
        return false;
    }
    if (!ours) {  // also the new times that the game picks every day
        if (state.stormOn && !now.forced == !state.stormSet.forced)
            now.forced = state.stormOriginal.forced;
        state.stormOriginal = now;
    }
    const Storm set = weather == WEATHER_BLIZZARD ? Storm{0, 10000, 1} : Storm{-1, -1, 0};
    const bool changed = !ours || !(state.stormSet == set);
    if (changed)
        SetStorm(w, set);
    state.stormSet = set;
    state.stormOn = true;
    return changed;
}

void UpdateWeather(int weather) {
    for (Il2CppObject* w : HeldObjects(g_weatherState.managers, "WeatherManager", 2000)) {
        uint8_t *rain = (uint8_t*)FieldPtr(w, "_rainActive"), *keep = (uint8_t*)FieldPtr(w, "_rainForced"),
                *blizzard = (uint8_t*)FieldPtr(w, "_blizzardActive");
        if (!rain || !keep || !blizzard) {
            LogOnce("weather not found");
            continue;
        }
        bool changed = weather != g_weatherState.current;
        if (BoolCall(w, "get_HasStateAuthority") && UpdateStorm(w, weather))
            changed = true;
        *keep = weather != WEATHER_GAME;
        if (weather != WEATHER_RAIN && *rain)
            CallByName(w, "DisableRain");
        if (changed)  // starts or ends a blizzard, and goes back to the rain of the game
            CallByName(w, "UpdateWeatherForCurrentTime");
        if (weather == WEATHER_RAIN && !*rain && !*blizzard)
            CallByName(w, "EnableRain");
        FinishWeatherChange(w);
    }
    g_weatherState.current = weather;
    if (weather == WEATHER_GAME) {
        g_weatherState.stormOn = false;
        g_weatherState.managers.Clear();
    }
}
