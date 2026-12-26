#include "ui/create_controls.h"

#include <windows.h>

#include <algorithm>
#include <cstdlib>
#include <cwchar>
#include <string>

#include "core/app.h"
#include "core/settings.h"
#include "game/options.h"
#include "game/zombies.h"
#include "ui/controls.h"
#include "ui/language.h"
#include "ui/layout.h"
#include "ui/options.h"
#include "ui/table.h"
#include "ui/theme.h"

void CreateControls() {
    hTitle = Label(L"Survival Machine Trainer", g_fontTitle);
    hSub = Label(L"", nullptr, true);
    SetWindowTextW(hSub, (std::wstring(L"Survival Machine \u00B7 ") + VERSION).c_str());
    hNames = MakeCtl(L"STATIC", L"Language:", SS_RIGHT);
    hLang = MakeCtl(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, ID_LANG);
    for (HWND h : {hTitle, hSub, hNames, Button(L"Refresh", ID_REFRESH), Button(L"Diagnostics", ID_DIAG),
                   Button(L"Reload", ID_RELOAD)})
        g_onBg.insert(h);

    hNotice = Label(L"You are not the host of this game. The greyed out options only work for the host.");

    hCollsTitle = Label(L"Inventories and storage", g_fontSec);
    hCollSearch = Edit(ID_COLLSEARCH, 0);
    hColls = MakeTable(g_tColls, ID_COLLS);

    hItemsTitle = Label(L"Items", g_fontSec);
    hItemsOf = Label(L"", nullptr, true);
    hItems = MakeTable(g_tItems, ID_ITEMS);
    hAmountLabel = Label(L"New amount:");
    hAmount = Edit(ID_AMOUNT, ES_NUMBER);
    Button(L"Set amount", ID_SETAMOUNT);
    Button(L"Delete", ID_DELETE);
    Button(L"Repair", ID_REPAIR);
    Button(L"Repair all in this inventory", ID_REPAIRALL);

    hDefsTitle = Label(L"Add items", g_fontSec);
    hSearch = Edit(ID_SEARCH, 0);
    hDefs = MakeTable(g_tDefs, ID_DEFS);
    hAddLabel = Label(L"Amount:");
    hAddAmount = Edit(ID_ADDAMOUNT, ES_NUMBER);
    SetWindowTextW(hAddAmount, L"1");
    Button(L"Add", ID_ADD);
    Button(L"Find", ID_FIND);

    hMachineHead = Label(L"Machine", g_fontBold);
    hMachineHint = Label(L"Repairs all damaged parts without using material.", nullptr, true);
    Button(L"Repair machine", ID_MACHINE);
    hZombieHead = Label(L"Zombies", g_fontBold);
    hZombieHint = Label(L"Kills all zombies nearby and credits them to you.", nullptr, true);
    Button(L"Kill all zombies", ID_KILLALL);
    hStatus = MakeCtl(L"STATIC", L"", SS_LEFT | SS_NOPREFIX | SS_ENDELLIPSIS, 0, nullptr, 0, g_bar);
    Button(L"Reset all options", ID_RESET, g_bar);
    for (int i = 0; i < ZOMBIES; i++) {
        hZombie[i] = MakeCtl(L"BUTTON", kZombies[i].label, BS_AUTOCHECKBOX | WS_TABSTOP, ID_ZOMBIE + i);
        SendMessageW(hZombie[i], BM_SETCHECK,
                     IniInt(std::wstring(L"Spawn") + kZombies[i].key, 1) ? BST_CHECKED : BST_UNCHECKED, 0);
    }
    hSpawnLabel = Label(L"Number:");
    hSpawnCount = Edit(ID_SPAWNCOUNT, ES_NUMBER | ES_CENTER);
    SendMessageW(hSpawnCount, EM_SETLIMITTEXT, 3, 0);
    SetWindowTextW(hSpawnCount,
                   std::to_wstring(std::min(std::max(IniInt(L"SpawnCount", SPAWN_DEFAULT), 1), MAX_SPAWN)).c_str());
    Button(L"Spawn zombies", ID_SPAWN);
    hTimeLabel = Label(L"Time of day:");
    Button(L"Day", ID_DAY);
    Button(L"Dusk", ID_DUSK);
    Button(L"Night", ID_NIGHT);
    hMiddle = MakeCtl(L"BUTTON", L"To the middle", BS_AUTOCHECKBOX | WS_TABSTOP, ID_MIDDLE);
    SendMessageW(hMiddle, BM_SETCHECK, IniInt(L"TimeMiddle", 0) ? BST_CHECKED : BST_UNCHECKED, 0);
    Button(L"Teleport to the machine", ID_TELEPORT);
    hTeleport = Label(L"Works like \u201CUnstuck\u201D in the menu of the game, after 5 seconds.", nullptr, true);
    Button(L"Unlock all blueprints", ID_BLUEPRINTS);
    hBlueprints = Label(L"Permanently and for all players, only as host.", nullptr, true);
    for (auto& o : g_options) {
        int id = ID_OPTION + o.id;
        if (o.check)
            o.h = MakeCtl(L"BUTTON", o.label, BS_AUTOCHECKBOX | WS_TABSTOP, id);
        else if (o.List()) {
            o.hLabel = Label(o.label);
            o.h = MakeCtl(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, id);
            FillWeather(o.h);
        } else {
            o.hLabel = Label(o.label);
            o.h = Edit(id, ES_CENTER);
            o.hUnit = Label(o.unit);
            SendMessageW(o.h, EM_SETLIMITTEXT, 7, 0);
        }
        std::wstring saved = IniStr(o.key);
        ShowOption(o, saved.empty()
                          ? kOff[o.id]
                          : std::min(std::max(_wtof(saved.c_str()), o.check ? 0 : o.min), o.check ? 1 : o.max));
    }
    ReadOptions();
    for (int k = 0; k < SECTIONS; k++) {
        g_open[k] = IniInt(L"SectionOpen" + std::to_wstring(k), 1) != 0;
        hSection[k] = Button(k == SEC_PLAYER ? L"Player and weapons" : L"Machine, zombies and time", ID_SECTION + k);
    }
    ApplyUiLanguage(true);
    {
        int n = IniInt(L"Names", 0);
        SendMessageW(hLang, CB_SETCURSEL, n > 0 && n < 3 ? n : 0, 0);
    }
}
