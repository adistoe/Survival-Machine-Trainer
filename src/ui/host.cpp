#include "ui/host.h"

#include <windows.h>

#include <algorithm>
#include <vector>

#include "core/app.h"
#include "game/player.h"
#include "game/potions.h"
#include "game/zombies.h"
#include "ui/controls.h"
#include "ui/layout.h"
#include "ui/options.h"

// Greys out what only the host can do.
static void SetClient(bool client, int potions = 0) {
    if (client == g_optionState.client && potions == g_optionState.potions)
        return;
    g_optionState.client = client;
    g_optionState.potions = potions;
    std::vector<HWND> all{g_worldControls.timeLabel, g_worldControls.middle, g_worldControls.spawnLabel,
                          g_worldControls.spawnCount};
    for (int id : {(int)ID_BLUEPRINTS, (int)ID_SPAWN, (int)ID_DAY, (int)ID_DUSK, (int)ID_NIGHT})
        all.push_back(GetDlgItem(g_window.content, id));
    all.insert(all.end(), g_worldControls.zombieTypes, g_worldControls.zombieTypes + ZOMBIES);
    for (auto& o : g_options) {
        for (HWND h : {o.h, o.hLabel, o.hUnit})
            if (h) {
                if (HostOnly(o.id))
                    all.push_back(h);
                else
                    EnableWindow(h, TRUE);
            }
        if (o.List())
            FillWeather(o.h);
    }
    if (client && std::find(all.begin(), all.end(), GetFocus()) != all.end())
        SetFocus(g_window.main);  // a disabled field would keep the keyboard
    for (HWND h : all)
        EnableWindow(h, !client);
    ReadOptions();  // options that were off start again
    Layout();       // shows or hides the notice
    for (HWND s : g_window.sections)
        InvalidateRect(s, nullptr, FALSE);
}

void ForgetGuest() {
    SetClient(false);
}

void UpdateClient() {
    bool client = false;
    int potions = 0;
    if (RunOnMain(
            [&] {
                client = MT_IsClient();
                if (client)
                    potions = MT_Potions();
            },
            1000))
        SetClient(client, potions);
}
