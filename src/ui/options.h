// The fields of the options and their values.
#pragma once
#include <windows.h>

#include <string>

#include "game/options.h"

enum { SEC_PLAYER, SEC_WORLD, SECTIONS };

struct Option {
    int id, section;
    const wchar_t* key;  // name in the settings
    const wchar_t* label;
    bool check;  // check box, otherwise a number, or a list if there is no unit
    double min, max;
    const wchar_t* unit;
    HWND h, hLabel, hUnit;

    bool List() const { return !check && !unit; }
};

extern Option g_options[OPTIONS];
extern Extras g_extras;  // chosen values
extern bool g_client;    // the player is not the host
extern int g_potions;    // what a guest can do with the effects of potions, see MT_Potions

bool HostOnly(int id);

// Values in use: what only the host can change stays off for others, but keeps its setting.
Extras ActiveExtras();

extern bool g_extrasRun;  // an option is or was active, so the game needs an update
extern bool g_filling;    // a field is being set by code

double OptionValue(const Option& o);
std::wstring NumberText(double v);
void ShowOption(const Option& o, double v);
void ReadOptions();
void UpdateExtras();
void FillWeather(HWND h);
