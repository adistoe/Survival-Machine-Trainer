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
    Il2CppObject* coll = g_colls[c].coll;
    Il2CppObject* st = g_stacks[s].stack;
    std::wstring res;
    if (remove) {
        std::wstring q = T(L"Really delete \u201C") + CellText(g_tItems, s, 0) + T(L"\u201D from this inventory?");
        if (MessageBoxW(g_wnd, q.c_str(), T(L"Delete item"), MB_YESNO | MB_ICONQUESTION) != IDYES)
            return;
        if (!RunOnMain([&] { res = MT_Delete(coll, st); }))
            res = T(L"Game not responding.");
    } else {
        bool ok;
        int v = ReadInt(hAmount, ok);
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
    Il2CppObject* coll = g_colls[c].coll;
    Il2CppObject* stack = all ? nullptr : g_stacks[s].stack;
    std::wstring res;
    if (!RunOnMain([&] { res = MT_Repair(coll, stack); }))
        res = T(L"Game not responding.");
    ReloadStacks(true);
    SetStatus(res);
}

void AddItem() {
    int c = SelColl(), d = SelEntry(g_tDefs);
    if (c < 0 || d < 0) {
        SetStatus(T(L"Please select an inventory on the left and an item on the right."));
        return;
    }
    bool ok;
    int v = ReadInt(hAddAmount, ok);
    if (!ok || v == 0) {
        SetStatus(T(L"Please enter an amount between 1 and 1,000,000."));
        return;
    }
    Il2CppObject* coll = g_colls[c].coll;
    Il2CppObject* def = g_defs[d].def;
    std::wstring res;
    if (!RunOnMain([&] { res = MT_AddNew(coll, def, v); }))
        res = T(L"Game not responding.");
    ReloadStacks(true);
    SetStatus(res);
}

void FindItem() {
    int d = SelEntry(g_tDefs);
    if (d < 0) {
        SetStatus(T(L"Please select an item on the right."));
        return;
    }
    Il2CppObject* def = g_defs[d].def;
    std::wstring res;
    if (!RunOnMain([&] { res = MT_Find(def); }, 60000))
        res = T(L"Game not responding.");
    g_findActive = !g_found.empty();
    SetWindowTextW(hCollSearch, L"");
    FillColls(nullptr, true);
    ReloadStacks();
    SetStatus(res);
}

// Zombies appear two at a time, so that the game does not stutter.
static int g_spawnLeft, g_spawned;

void SpawnZombies() {
    bool ok;
    int n = ReadInt(hSpawnCount, ok);
    if (!ok || n < 1 || n > MAX_SPAWN) {
        SetStatus(T(L"Please enter a number of zombies between 1 and 100."));
        return;
    }
    g_spawnLeft = n;
    g_spawned = 0;
}

void SpawnStep() {
    if (!g_spawnLeft)
        return;
    std::vector<int> types;
    for (int i = 0; i < ZOMBIES; i++)
        if (SendMessageW(hZombie[i], BM_GETCHECK, 0, 0) == BST_CHECKED)
            types.push_back(kZombies[i].type);
    if (types.empty()) {
        g_spawnLeft = 0;
        SetStatus(T(L"Please tick at least one type of zombie."));
        return;
    }
    int want = std::min(g_spawnLeft, 2), done = 0;
    std::wstring problem;
    if (!RunOnMain([&] { done = MT_SpawnZombies(want, types, problem); }, 5000))
        problem = T(L"Game not responding.");
    g_spawned += done;
    g_spawnLeft = problem.empty() ? g_spawnLeft - want : 0;
    SetStatus((g_spawned || problem.empty() ? std::to_wstring(g_spawned) + T(L" zombies spawned. ") : L"") + problem);
}

void ResetOptions() {
    if (MessageBoxW(g_wnd, T(L"Reset all options to their default values?"), T(L"Reset all options"),
                    MB_YESNO | MB_ICONQUESTION) != IDYES)
        return;
    g_spawnLeft = 0;
    for (auto& o : g_options) {
        ShowOption(o, kOff[o.id]);
        IniSet(o.key, NumberText(kOff[o.id]));
    }
    ReadOptions();  // UpdateExtras() then restores the values of the game
    for (int i = 0; i < ZOMBIES; i++) {
        SendMessageW(hZombie[i], BM_SETCHECK, BST_CHECKED, 0);
        IniSet(std::wstring(L"Spawn") + kZombies[i].key, 1);
    }
    SetWindowTextW(hSpawnCount, std::to_wstring(SPAWN_DEFAULT).c_str());
    IniSet(L"SpawnCount", SPAWN_DEFAULT);
    SendMessageW(hMiddle, BM_SETCHECK, BST_UNCHECKED, 0);
    IniSet(L"TimeMiddle", 0);
    for (HWND s : hSection)
        InvalidateRect(s, nullptr, FALSE);
    SetStatus(T(L"All options are back to their default values."));
}

void ChooseNames() {
    int lang = (int)SendMessageW(hLang, CB_GETCURSEL, 0, 0);
    IniSet(L"Names", lang);
    int c = SelColl();
    Il2CppObject* coll = c >= 0 ? g_colls[c].coll : nullptr;
    SetStatus(T(L"Loading names \u2026"));
    std::wstring res;
    if (!RunOnMain([&] { res = MT_SetLanguage(lang); }, 60000))
        res = T(L"Game not responding.");
    g_findActive = false;
    ApplyUiLanguage();
    FillColls(coll);
    FillDefs();
    ReloadStacks(true);
    SetStatus(res);
}
