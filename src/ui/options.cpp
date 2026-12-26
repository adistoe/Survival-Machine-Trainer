#include "ui/options.h"

#include <windows.h>

#include <algorithm>
#include <iterator>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cwchar>
#include <string>

#include "core/app.h"
#include "game/options.h"
#include "game/potions.h"
#include "game/weather.h"
#include "lang/lang.h"

Option g_options[OPTIONS] = {
    {O_GOD, SEC_PLAYER, L"GodMode", L"God mode", true},
    {O_INVISIBLE, SEC_PLAYER, L"Invisible", L"Invisible to enemies", true},
    {O_NOWEAR, SEC_PLAYER, L"NoWear", L"Tools and weapons do not wear out", true},
    {O_INSTANT, SEC_PLAYER, L"InstantReload", L"Instant reload", true},
    {O_STAMINA, SEC_PLAYER, L"Stamina", L"Unlimited stamina", true},
    {O_HEADSHOT, SEC_PLAYER, L"Headshots", L"Kills count as headshots", true},
    {O_JUMP, SEC_PLAYER, L"JumpHeight", L"Jump height \u00D7", false, 1, 20, L""},
    {O_JUMPS, SEC_PLAYER, L"Jumps", L"Jumps in a row", false, 1, 99, L""},
    {O_SPEED, SEC_PLAYER, L"MoveSpeed", L"Movement speed \u00D7", false, 1, 10, L""},
    {O_GLIDE, SEC_PLAYER, L"GliderSpeed", L"Glider speed \u00D7", false, 1, 10, L""},
    {O_DEAL, SEC_PLAYER, L"DamageDealt", L"Damage dealt \u00D7", false, 1, 1000, L""},
    {O_TAKE, SEC_PLAYER, L"DamageTaken", L"Damage taken", false, 0, 100, L"%"},
    {O_RELOAD, SEC_PLAYER, L"ReloadSpeed", L"Reload speed \u00D7", false, 1, 20, L""},
    {O_MACHINE, SEC_WORLD, L"ProtectMachine", L"No damage from attacks", true},
    {O_WEAR, SEC_WORLD, L"NoMachineWear", L"Core components do not wear out", true},
    {O_TIME, SEC_WORLD, L"FreezeTime", L"Freeze time", true},
    {O_CALM, SEC_WORLD, L"NoNewZombies", L"No new zombies", true},
    {O_WEATHER, SEC_WORLD, L"Weather", L"Weather:", false, 0, 3, nullptr},
    {O_GEAR1, SEC_WORLD, L"MachineSpeed1", L"Gear 1 speed \u00D7", false, 0.1, 5, L""},
    {O_GEAR2, SEC_WORLD, L"MachineSpeed2", L"Gear 2 speed \u00D7", false, 0.1, 5, L""},
    {O_GEAR3, SEC_WORLD, L"MachineSpeed3", L"Gear 3 speed \u00D7", false, 0.1, 5, L""},
    {O_FUEL, SEC_WORLD, L"FuelConsumption", L"Fuel consumption", false, 0, 100, L"%"},
    {O_HEAT, SEC_WORLD, L"HeaterRadius", L"Heater radius \u00D7", false, 1, 50, L""},
};

OptionState g_optionState;

const Option& FindOption(int id) {
    return *std::find_if(std::begin(g_options), std::end(g_options), [=](const Option& o) { return o.id == id; });
}

bool HostOnly(int id) {
    switch (id) {
    case O_GOD:
        return !(g_optionState.potions & 1 << POTION_GOD);
    case O_INVISIBLE:
        return !(g_optionState.potions & 1 << POTION_INVISIBLE);
    case O_TAKE:
    case O_MACHINE:
    case O_WEAR:
    case O_GEAR1:
    case O_GEAR2:
    case O_GEAR3:
    case O_TIME:
    case O_CALM:
    case O_FUEL:
    case O_HEAT:
        return true;
    }
    return false;
}

Extras ActiveExtras() {
    Extras x = g_optionState.values;
    x.guest = g_optionState.client;
    if (!g_optionState.client)
        return x;
    for (int i = 0; i < OPTIONS; i++)
        if (HostOnly(i))
            x.v[i] = kOff[i];
    if (x.v[O_WEATHER] == WEATHER_BLIZZARD)
        x.v[O_WEATHER] = WEATHER_GAME;
    return x;
}

double OptionValue(const Option& o) {
    if (o.check)
        return SendMessageW(o.h, BM_GETCHECK, 0, 0) == BST_CHECKED;
    if (o.List())
        return std::max(0, (int)SendMessageW(o.h, CB_GETCURSEL, 0, 0));
    wchar_t t[16];
    GetWindowTextW(o.h, t, 16);
    for (wchar_t* c = t; *c; c++)
        if (*c == L',')
            *c = L'.';
    wchar_t* end = nullptr;
    double v = wcstod(t, &end);
    if (end == t)
        return kOff[o.id];
    v = std::min(std::max(v, o.min), o.max);
    return o.id == O_JUMPS ? std::floor(v) : v;
}

std::wstring NumberText(double v) {
    wchar_t t[32];
    swprintf(t, 32, L"%g", std::round(v * 100) / 100);
    return t;
}

void ShowOption(const Option& o, double v) {
    g_optionState.filling = true;
    if (o.check)
        SendMessageW(o.h, BM_SETCHECK, v != 0 ? BST_CHECKED : BST_UNCHECKED, 0);
    else if (o.List())
        SendMessageW(o.h, CB_SETCURSEL, (WPARAM)v, 0);
    else
        SetWindowTextW(o.h, NumberText(v).c_str());
    g_optionState.filling = false;
}

void ReadOptions() {
    for (auto& o : g_options) {
        g_optionState.values.v[o.id] = OptionValue(o);
        if (g_optionState.values.On(o.id))
            g_optionState.running = true;
    }
}

void UpdateExtras() {
    if (!g_optionState.running)
        return;
    Extras x = ActiveExtras();
    bool any = false;
    for (int i = 0; i < OPTIONS; i++)
        any = any || x.On(i);
    if (any)
        RunOnMain([&] { MT_Extras(x); }, 1000);
    else if (RunOnMain([] { MT_ExtrasOff(); }, 1000))
        g_optionState.running = false;
}

void FillWeather(HWND h) {
    int sel = (int)SendMessageW(h, CB_GETCURSEL, 0, 0);
    SendMessageW(h, CB_RESETCONTENT, 0, 0);
    for (const wchar_t* t : {L"As in game", L"Always clear", L"Always rain",
                             g_optionState.client ? L"Always blizzard (host only)" : L"Always blizzard"})
        SendMessageW(h, CB_ADDSTRING, 0, (LPARAM)T(t));
    SendMessageW(h, CB_SETCURSEL, std::max(sel, 0), 0);
}
