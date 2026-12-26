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

static void CreateTitleBar() {
    g_window.title = Label(L"Survival Machine Trainer", g_theme.titleFont);
    g_window.version = Label(L"", nullptr, true);
    SetWindowTextW(g_window.version, (std::wstring(L"Survival Machine \u00B7 ") + VERSION).c_str());
    g_window.languageLabel = MakeCtl(L"STATIC", L"Language:", SS_RIGHT);
    g_window.language = MakeCtl(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, ID_LANG);
    for (HWND h : {g_window.title, g_window.version, g_window.languageLabel, Button(L"Refresh", ID_REFRESH),
                   Button(L"Diagnostics", ID_DIAG), Button(L"Reload", ID_RELOAD)})
        g_controlGroups.onBackground.insert(h);

    g_window.notice = Label(L"You are not the host of this game. The greyed out options only work for the host.");
}

static void CreateTables() {
    g_inventoryControls.inventoriesTitle = Label(L"Inventories and storage", g_theme.sectionFont);
    g_inventoryControls.inventorySearch = Edit(ID_COLLSEARCH, 0);
    g_inventoryControls.inventories = MakeTable(g_tables.inventories, ID_COLLS);

    g_inventoryControls.itemsTitle = Label(L"Items", g_theme.sectionFont);
    g_inventoryControls.itemsOf = Label(L"", nullptr, true);
    g_inventoryControls.items = MakeTable(g_tables.items, ID_ITEMS);
    g_inventoryControls.amountLabel = Label(L"New amount:");
    g_inventoryControls.amount = Edit(ID_AMOUNT, ES_NUMBER);
    Button(L"Set amount", ID_SETAMOUNT);
    Button(L"Delete", ID_DELETE);
    Button(L"Repair", ID_REPAIR);
    Button(L"Repair all in this inventory", ID_REPAIRALL);

    g_inventoryControls.catalogTitle = Label(L"Add items", g_theme.sectionFont);
    g_inventoryControls.catalogSearch = Edit(ID_SEARCH, 0);
    g_inventoryControls.catalog = MakeTable(g_tables.catalog, ID_DEFS);
    g_inventoryControls.addAmountLabel = Label(L"Amount:");
    g_inventoryControls.addAmount = Edit(ID_ADDAMOUNT, ES_NUMBER);
    SetWindowTextW(g_inventoryControls.addAmount, L"1");
    Button(L"Add", ID_ADD);
    Button(L"Find", ID_FIND);
}

static void CreateWorldControls() {
    g_worldControls.machineTitle = Label(L"Machine", g_theme.boldFont);
    g_worldControls.machineHint = Label(L"Repairs all damaged parts without using material.", nullptr, true);
    Button(L"Repair machine", ID_MACHINE);
    g_worldControls.zombiesTitle = Label(L"Zombies", g_theme.boldFont);
    g_worldControls.zombiesHint = Label(L"Kills all zombies nearby and credits them to you.", nullptr, true);
    Button(L"Kill all zombies", ID_KILLALL);
}

static void CreateStatusBar() {
    g_window.status = MakeCtl(L"STATIC", L"", SS_LEFT | SS_NOPREFIX | SS_ENDELLIPSIS, 0, nullptr, 0, g_window.bar);
    Button(L"Reset all options", ID_RESET, g_window.bar);
}

static void CreateSpawnControls() {
    for (int i = 0; i < ZOMBIES; i++) {
        g_worldControls.zombieTypes[i] =
            MakeCtl(L"BUTTON", kZombies[i].label, BS_AUTOCHECKBOX | WS_TABSTOP, ID_ZOMBIE + i);
        SendMessageW(g_worldControls.zombieTypes[i], BM_SETCHECK,
                     IniInt(std::wstring(L"Spawn") + kZombies[i].key, 1) ? BST_CHECKED : BST_UNCHECKED, 0);
    }
    g_worldControls.spawnLabel = Label(L"Number:");
    g_worldControls.spawnCount = Edit(ID_SPAWNCOUNT, ES_NUMBER | ES_CENTER);
    SendMessageW(g_worldControls.spawnCount, EM_SETLIMITTEXT, 3, 0);
    SetWindowTextW(g_worldControls.spawnCount,
                   std::to_wstring(std::min(std::max(IniInt(L"SpawnCount", SPAWN_DEFAULT), 1), MAX_SPAWN)).c_str());
    Button(L"Spawn zombies", ID_SPAWN);
}

static void CreateTimeControls() {
    g_worldControls.timeLabel = Label(L"Time of day:");
    Button(L"Day", ID_DAY);
    Button(L"Dusk", ID_DUSK);
    Button(L"Night", ID_NIGHT);
    g_worldControls.middle = MakeCtl(L"BUTTON", L"To the middle", BS_AUTOCHECKBOX | WS_TABSTOP, ID_MIDDLE);
    SendMessageW(g_worldControls.middle, BM_SETCHECK, IniInt(L"TimeMiddle", 0) ? BST_CHECKED : BST_UNCHECKED, 0);
}

static void CreatePlayerControls() {
    Button(L"Teleport to the machine", ID_TELEPORT);
    g_playerControls.teleportHint =
        Label(L"Works like \u201CUnstuck\u201D in the menu of the game, after 5 seconds.", nullptr, true);
    Button(L"Unlock all blueprints", ID_BLUEPRINTS);
    g_playerControls.blueprintsHint = Label(L"Permanently and for all players, only as host.", nullptr, true);
}

static void CreateOptions() {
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
}

static void CreateSections() {
    for (int k = 0; k < SECTIONS; k++) {
        g_layout.open[k] = IniInt(L"SectionOpen" + std::to_wstring(k), 1) != 0;
        g_window.sections[k] =
            Button(k == SEC_PLAYER ? L"Player and weapons" : L"Machine, zombies and time", ID_SECTION + k);
    }
}

// The order is the one of the Tab key.
void CreateControls() {
    CreateTitleBar();
    CreateTables();
    CreateWorldControls();
    CreateStatusBar();
    CreateSpawnControls();
    CreateTimeControls();
    CreatePlayerControls();
    CreateOptions();
    CreateSections();
    ApplyUiLanguage(true);
    int names = IniInt(L"Names", 0);
    SendMessageW(g_window.language, CB_SETCURSEL, names > 0 && names < 3 ? names : 0, 0);
}
