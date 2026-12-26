#include "ui/commands.h"

#include <windows.h>

#include <functional>
#include <string>

#include "core/app.h"
#include "core/settings.h"
#include "game/blueprints.h"
#include "game/diagnostics.h"
#include "game/machine.h"
#include "game/options.h"
#include "game/player.h"
#include "game/time_of_day.h"
#include "game/weather.h"
#include "game/zombies.h"
#include "lang/lang.h"
#include "loader/loader_api.h"
#include "ui/actions.h"
#include "ui/connection.h"
#include "ui/controls.h"
#include "ui/inventory_tables.h"
#include "ui/layout.h"
#include "ui/options.h"
#include "ui/refresh.h"

// Runs an action on the main thread of the game and shows its result.
static void RunAndShow(const std::function<std::wstring()>& action, UINT timeoutMs) {
    std::wstring res;
    SetStatus(RunOnMain([&] { res = action(); }, timeoutMs) ? res : T(L"Game not responding."));
}

static bool IsChecked(HWND h) {
    return SendMessageW(h, BM_GETCHECK, 0, 0) == BST_CHECKED;
}

static void OnOption(const Option& o, int code) {
    if (code != (o.check ? BN_CLICKED : o.List() ? CBN_SELCHANGE : EN_CHANGE) && code != EN_KILLFOCUS)
        return;
    if (g_optionState.client && o.id == O_WEATHER && OptionValue(o) == WEATHER_BLIZZARD) {
        ShowOption(o, g_optionState.values.v[o.id]);
        SetStatus(T(L"Only the host can start a blizzard."));
        return;
    }
    ReadOptions();
    if (code == EN_KILLFOCUS && !o.check)
        ShowOption(o, g_optionState.values.v[o.id]);
    IniSet(o.key, NumberText(g_optionState.values.v[o.id]));  // at once, the game can end at any time
    for (HWND s : g_window.sections)
        InvalidateRect(s, nullptr, FALSE);
}

static void UnlockBlueprints() {
    if (MessageBoxW(
            g_window.main,
            T(L"Unlock all blueprints for all players?\n\nThis cannot be undone once the game has saved. Make a copy of your save first."),
            T(L"Unlock all blueprints"), MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) == IDYES)
        RunAndShow(MT_UnlockBlueprints, 30000);
}

static void SaveSpawnCount() {
    bool ok;
    int n = ReadInt(g_worldControls.spawnCount, ok);
    if (ok && n >= 1 && n <= MAX_SPAWN)
        IniSet(L"SpawnCount", n);
}

static void ToggleSection(int section) {
    bool& open = g_layout.open[section];
    open = !open;
    IniSet(L"SectionOpen" + std::to_wstring(section), open);
    Layout();
}

// Enter in an amount field
static void OnEnter() {
    if (!Ready())
        return;
    HWND focus = GetFocus();
    if (focus == g_inventoryControls.amount)
        ChangeStack(false);
    else if (focus == g_inventoryControls.addAmount)
        AddItem();
    else if (focus == g_worldControls.spawnCount)
        SpawnZombies();
}

// Esc in a search field
static void OnEscape() {
    HWND focus = GetFocus();
    if (focus == g_inventoryControls.catalogSearch) {
        SetWindowTextW(focus, L"");
        FillDefs();
    } else if (focus == g_inventoryControls.inventorySearch) {
        SetWindowTextW(focus, L"");
        FillColls();
        ReloadStacks();
    }
}

// Title bar, status bar and keys
static bool OnWindowCommand(int id, int code) {
    switch (id) {
    case ID_REFRESH:
        Refresh();
        return true;
    case ID_RELOAD:
        SetStatus(T(L"Reloading editor \u2026"));
        g_app.loader->RequestReload();
        return true;
    case ID_DIAG:
        SetStatus(T(L"Running diagnostics \u2026"));
        RunAndShow(MT_Diagnose, 120000);
        return true;
    case ID_LANG:
        if (code == CBN_SELCHANGE)
            ChooseNames();
        return true;
    case ID_RESET:
        ResetOptions();
        return true;
    case ID_SECTION:
    case ID_SECTION + 1:
        ToggleSection(id - ID_SECTION);
        return true;
    case IDOK:
        OnEnter();
        return true;
    case IDCANCEL:
        OnEscape();
        return true;
    }
    return false;
}

static bool OnInventoryCommand(int id, int code) {
    switch (id) {
    case ID_COLLSEARCH:
        if (code == EN_CHANGE) {
            FillColls(nullptr, true);
            ReloadStacks();
        }
        return true;
    case ID_SEARCH:
        if (code == EN_CHANGE)
            FillDefs(true);
        return true;
    case ID_SETAMOUNT:
        ChangeStack(false);
        return true;
    case ID_DELETE:
        ChangeStack(true);
        return true;
    case ID_REPAIR:
        RepairItems(false);
        return true;
    case ID_REPAIRALL:
        RepairItems(true);
        return true;
    case ID_ADD:
        AddItem();
        return true;
    case ID_FIND:
        FindItem();
        return true;
    }
    return false;
}

// The two sections, without their options
static void OnSectionCommand(int id, int code) {
    switch (id) {
    case ID_TELEPORT:
        RunAndShow(MT_Teleport, 15000);
        break;
    case ID_BLUEPRINTS:
        UnlockBlueprints();
        break;
    case ID_MACHINE:
        RunAndShow(MT_RepairMachine, 30000);
        break;
    case ID_KILLALL:
        RunAndShow([] { return MT_KillAllZombies(g_optionState.values.On(O_HEADSHOT)); }, 30000);
        break;
    case ID_SPAWN:
        SpawnZombies();
        break;
    case ID_SPAWNCOUNT:
        if (code == EN_CHANGE)
            SaveSpawnCount();
        break;
    case ID_ZOMBIE ... ID_ZOMBIE + ZOMBIES - 1:
        if (code == BN_CLICKED) {
            int i = id - ID_ZOMBIE;
            IniSet(std::wstring(L"Spawn") + kZombies[i].key, IsChecked(g_worldControls.zombieTypes[i]));
        }
        break;
    case ID_DAY:
    case ID_DUSK:
    case ID_NIGHT: {
        bool middle = IsChecked(g_worldControls.middle);
        RunAndShow([=] { return MT_SetTime(id - ID_DAY, middle); }, 5000);
        break;
    }
    case ID_MIDDLE:
        if (code == BN_CLICKED)
            IniSet(L"TimeMiddle", IsChecked(g_worldControls.middle));
        break;
    }
}

void OnCommand(int id, int code) {
    if (g_ui.fillingTable || g_optionState.filling)
        return;
    BusyGuard busy;
    for (auto& o : g_options)
        if (id == ID_OPTION + o.id) {
            OnOption(o, code);
            return;
        }
    if (!OnWindowCommand(id, code) && !OnInventoryCommand(id, code))
        OnSectionCommand(id, code);
}
