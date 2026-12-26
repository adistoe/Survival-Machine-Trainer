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
    if (client == g_client && potions == g_potions)
        return;
    g_client = client;
    g_potions = potions;
    std::vector<HWND> all{hTimeLabel, hMiddle, hSpawnLabel, hSpawnCount};
    for (int id : {(int)ID_BLUEPRINTS, (int)ID_SPAWN, (int)ID_DAY, (int)ID_DUSK, (int)ID_NIGHT})
        all.push_back(GetDlgItem(g_content, id));
    all.insert(all.end(), hZombie, hZombie + ZOMBIES);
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
        SetFocus(g_wnd);  // a disabled field would keep the keyboard
    for (HWND h : all)
        EnableWindow(h, !client);
    ReadOptions();  // options that were off start again
    Layout();       // shows or hides the notice
    for (HWND s : hSection)
        InvalidateRect(s, nullptr, FALSE);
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
