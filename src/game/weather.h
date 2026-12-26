// The weather.
#pragma once
#include <cmath>
#include <cstdint>

#include "unity/scene.h"

// Weather that stays. Rain has a switch of its own, the blizzard follows its times, which the game shares with all
// players.
enum { WEATHER_GAME, WEATHER_CLEAR, WEATHER_RAIN, WEATHER_BLIZZARD };

// Times of a blizzard
struct Storm {
    float start, end;
    int32_t forced;

    bool operator==(const Storm& s) const {
        return std::fabs(start - s.start) < 0.1f && std::fabs(end - s.end) < 0.1f && !forced == !s.forced;
    }
};

struct WeatherState {
    Held managers;
    int current = WEATHER_GAME;
    bool stormOn = false;  // the times of the blizzard are ours
    Storm stormSet = {};
    Storm stormOriginal = {};
};

extern WeatherState g_weatherState;

void UpdateWeather(int weather);
