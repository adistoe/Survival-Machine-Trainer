#include "ui/actions.h"

#include <windows.h>

#include <algorithm>
#include <string>
#include <vector>

#include "core/app.h"
#include "core/settings.h"
#include "game/durability.h"
#include "game/inventories.h"
#include "game/options.h"
#include "game/zombies.h"
#include "lang/lang.h"
#include "ui/connection.h"
#include "ui/controls.h"
#include "ui/inventory_tables.h"
#include "ui/language.h"
#include "ui/options.h"
#include "ui/table.h"
#include "unity/il2cpp_api.h"

void ChangeStack(bool remove) {
    int c = SelColl(), s = SelStack();
    if (c < 0 || s < 0) {
        SetStatus(T(L"Please select an inventory and an item first."));
        return;
    }
    Il2CppObject* coll = g_data.collections[c].coll;
    Il2CppObject* st = g_data.stacks[s].stack;
    std::wstring res;
    if (remove) {
        std::wstring q =
            T(L"Really delete \u201C") + CellText(g_tables.items, s, 0) + T(L"\u201D from this inventory?");
        if (MessageBoxW(g_window.main, q.c_str(), T(L"Delete item"), MB_YESNO | MB_ICONQUESTION) != IDYES)
            return;
        if (!RunOnMain([&] { res = MT_Delete(coll, st); }))
            res = T(L"Game not responding.");
    } else {
        bool ok;
        int v = ReadInt(g_inventoryControls.amount, ok);
        if (!ok) {
            SetStatus(T(L"Please enter a number between 0 and 1,000,000."));
            return;
        }
        if (!RunOnMain([&] { res = (v == 0) ? MT_Delete(coll, st) : MT_SetAmount(coll, st, v); }))
            res = T(L"Game not responding.");
    }
    ReloadStacks(true);
    SetStatus(res);
}

void RepairItems(bool all) {
    int c = SelColl(), s = SelStack();
    if (c < 0) {
        SetStatus(T(L"Please select an inventory first."));
        return;
    }
    if (!all && s < 0) {
        SetStatus(T(L"Please select an item."));
        return;
    }
    Il2CppObject* coll = g_data.collections[c].coll;
    Il2CppObject* stack = all ? nullptr : g_data.stacks[s].stack;
    std::wstring res;
    if (!RunOnMain([&] { res = MT_Repair(coll, stack); }))
        res = T(L"Game not responding.");
    ReloadStacks(true);
    SetStatus(res);
}

void AddItem() {
    int c = SelColl(), d = SelEntry(g_tables.catalog);
    if (c < 0 || d < 0) {
        SetStatus(T(L"Please select an inventory on the left and an item on the right."));
        return;
    }
    bool ok;
    int v = ReadInt(g_inventoryControls.addAmount, ok);
    if (!ok || v == 0) {
        SetStatus(T(L"Please enter an amount between 1 and 1,000,000."));
        return;
    }
    Il2CppObject* coll = g_data.collections[c].coll;
    Il2CppObject* def = g_data.definitions[d].def;
    std::wstring res;
    if (!RunOnMain([&] { res = MT_AddNew(coll, def, v); }))
        res = T(L"Game not responding.");
    ReloadStacks(true);
    SetStatus(res);
}

void FindItem() {
    int d = SelEntry(g_tables.catalog);
    if (d < 0) {
        SetStatus(T(L"Please select an item on the right."));
        return;
    }
    Il2CppObject* def = g_data.definitions[d].def;
    std::wstring res;
    if (!RunOnMain([&] { res = MT_Find(def); }, 60000))
        res = T(L"Game not responding.");
    g_ui.findActive = !g_data.found.empty();
    SetWindowTextW(g_inventoryControls.inventorySearch, L"");
    FillColls(nullptr, true);
    ReloadStacks();
    SetStatus(res);
}

// Zombies appear two at a time, so that the game does not stutter.
struct SpawnRun {
    int left = 0;
    int done = 0;
};

static SpawnRun g_spawnRun;

void SpawnZombies() {
    bool ok;
    int n = ReadInt(g_worldControls.spawnCount, ok);
    if (!ok || n < 1 || n > MAX_SPAWN) {
        SetStatus(T(L"Please enter a number of zombies between 1 and 100."));
        return;
    }
    g_spawnRun.left = n;
    g_spawnRun.done = 0;
}

void StopSpawning() {
    g_spawnRun.left = 0;
}

void SpawnStep() {
    if (!g_spawnRun.left)
        return;
    std::vector<int> types;
    for (int i = 0; i < ZOMBIES; i++)
        if (SendMessageW(g_worldControls.zombieTypes[i], BM_GETCHECK, 0, 0) == BST_CHECKED)
            types.push_back(kZombies[i].type);
    if (types.empty()) {
        g_spawnRun.left = 0;
        SetStatus(T(L"Please tick at least one type of zombie."));
        return;
    }
    int want = std::min(g_spawnRun.left, 2), done = 0;
    std::wstring problem;
    if (!RunOnMain([&] { done = MT_SpawnZombies(want, types, problem); }, 5000))
        problem = T(L"Game not responding.");
    g_spawnRun.done += done;
    g_spawnRun.left = problem.empty() ? g_spawnRun.left - want : 0;
    SetStatus((g_spawnRun.done || problem.empty() ? std::to_wstring(g_spawnRun.done) + T(L" zombies spawned. ") : L"") +
              problem);
}

void ResetOptions() {
    if (MessageBoxW(g_window.main, T(L"Reset all options to their default values?"), T(L"Reset all options"),
                    MB_YESNO | MB_ICONQUESTION) != IDYES)
        return;
    StopSpawning();
    for (auto& o : g_options) {
        ShowOption(o, kOff[o.id]);
        IniSet(o.key, NumberText(kOff[o.id]));
    }
    ReadOptions();  // UpdateExtras() then restores the values of the game
    for (int i = 0; i < ZOMBIES; i++) {
        SendMessageW(g_worldControls.zombieTypes[i], BM_SETCHECK, BST_CHECKED, 0);
        IniSet(std::wstring(L"Spawn") + kZombies[i].key, 1);
    }
    SetWindowTextW(g_worldControls.spawnCount, std::to_wstring(SPAWN_DEFAULT).c_str());
    IniSet(L"SpawnCount", SPAWN_DEFAULT);
    SendMessageW(g_worldControls.middle, BM_SETCHECK, BST_UNCHECKED, 0);
    IniSet(L"TimeMiddle", 0);
    for (HWND s : g_window.sections)
        InvalidateRect(s, nullptr, FALSE);
    SetStatus(T(L"All options are back to their default values."));
}

void ChooseNames() {
    int lang = (int)SendMessageW(g_window.language, CB_GETCURSEL, 0, 0);
    IniSet(L"Names", lang);
    if (!Ready()) {  // the names follow with the save
        RestoreUiLanguage();
        ApplyUiLanguage();
        return;
    }
    int c = SelColl();
    Il2CppObject* coll = c >= 0 ? g_data.collections[c].coll : nullptr;
    SetStatus(T(L"Loading names \u2026"));
    std::wstring res;
    if (!RunOnMain([&] { res = MT_SetLanguage(lang); }, 60000))
        res = T(L"Game not responding.");
    g_ui.findActive = false;
    ApplyUiLanguage();
    FillColls(coll);
    FillDefs();
    ReloadStacks(true);
    SetStatus(res);
}
