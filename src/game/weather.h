// The weather.
#pragma once
#include "unity/scene.h"

// Weather that stays. Rain has a switch of its own, the blizzard follows its times, which the game shares with all
// players.
enum { WEATHER_GAME, WEATHER_CLEAR, WEATHER_RAIN, WEATHER_BLIZZARD };

extern Held g_weather;
extern int g_weatherNow;

void UpdateWeather(int weather);
