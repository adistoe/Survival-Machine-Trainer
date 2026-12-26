#include "game/options.h"

#include <windows.h>

#include <string>

#include "game/machine.h"
#include "game/player.h"
#include "game/player_options.h"
#include "game/time_of_day.h"
#include "game/tweaks.h"
#include "game/weapons.h"
#include "game/weather.h"
#include "game/zombies.h"
#include "unity/scene.h"

void MT_Extras(const Extras& x) {
    std::string err;
    if (!InitApi(err))
        return;
    static DWORD slowAt;
    bool slow = GetTickCount() - slowAt >= 1000;
    if (slow)
        slowAt = GetTickCount();
    UpdateHealth(x);
    if (x.On(O_STAMINA))
        UpdateStamina();
    if (slow)
        UpdateJump(x);
    if (slow)
        UpdateSpeed(x);
    if (slow)
        UpdateGlider(x);
    if (slow)
        UpdateModifiers(x);
    if (x.On(O_INSTANT) || x.On(O_RELOAD))
        UpdateReload(x);
    if (slow && (x.On(O_HEADSHOT) || g_weaponState.weapons.at))
        UpdateHeadshots(x.On(O_HEADSHOT));
    if (slow && (x.On(O_MACHINE) || x.On(O_WEAR) || !g_machine.protectedParts.empty() || g_machine.wearOff))
        UpdateMachine(x.On(O_MACHINE), x.On(O_WEAR));
    if (x.On(O_FUEL))
        UpdateFuel(x.v[O_FUEL] / 100);
    else
        g_machine.energy.clear();
    if (slow && (x.On(O_HEAT) || g_machine.heaters.at))
        UpdateHeaters(x.v[O_HEAT]);
    if (slow && (x.On(O_GEAR1) || x.On(O_GEAR2) || x.On(O_GEAR3) || g_machine.drive.at))
        UpdateGears(x);
    if (x.On(O_TIME))
        UpdateTime();
    else
        g_time.frozen = {};
    if (slow && (x.On(O_CALM) || g_calm.areas.at))
        UpdateCalm(x.On(O_CALM));
    if ((slow || x.v[O_WEATHER] != g_weatherState.current) && (x.On(O_WEATHER) || g_weatherState.managers.at))
        UpdateWeather((int)x.v[O_WEATHER]);
}

void MT_ExtrasOff() {
    std::string err;
    if (!InitApi(err))
        return;
    Extras x;
    for (int i = 0; i < OPTIONS; i++)
        x.v[i] = kOff[i];
    UpdateHealth(x);
    if (!g_tweaks.empty())
        UpdateJump(x);
    UpdateSpeed(x);
    UpdateGlider(x);
    if (!g_playerChanges.modifiers.empty())
        UpdateModifiers(x);
    if (g_weaponState.weapons.at)
        UpdateHeadshots(false);
    if (!g_machine.protectedParts.empty() || g_machine.wearOff)
        UpdateMachine(false, false);
    if (g_machine.heaters.at)
        UpdateHeaters(1);
    if (g_machine.drive.at)
        UpdateGears(x);
    if (g_calm.areas.at)
        UpdateCalm(false);
    if (g_weatherState.managers.at)
        UpdateWeather(WEATHER_GAME);
    g_machine.energy.clear();
    g_machine.engine.Clear();
    g_machine.burners.Clear();
    g_machine.heaters.Clear();
    g_machine.drive.Clear();
    g_time.clocks.Clear();
    g_time.frozen = {};
    g_tweaks.clear();
    g_player.Clear();
}
