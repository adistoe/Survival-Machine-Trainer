#include "ui/refresh.h"

#include <string>
#include <vector>

#include "core/app.h"
#include "core/settings.h"
#include "game/inventories.h"
#include "game/localization.h"
#include "lang/lang.h"
#include "ui/controls.h"
#include "ui/host.h"
#include "ui/inventory_tables.h"
#include "ui/language.h"
#include "unity/il2cpp_api.h"

void Refresh() {
    int c = SelColl();
    Il2CppObject* coll = c >= 0 ? g_colls[c].coll : nullptr;
    g_findActive = false;
    std::wstring msg;
    if (!RunOnMain([&] { msg = MT_LoadInventories(); }))
        msg = T(L"Game not responding (is it loading?).");
    int lang = IniInt(L"Names", 0);
    if (lang > 0 && lang < 3 && !g_localeOverride && !g_defs.empty())
        RunOnMain([&] { msg = MT_SetLanguage(lang); }, 60000);
    ApplyUiLanguage();
    UpdateClient();
    FillColls(coll);
    FillDefs();
    ReloadStacks(true);
    SetStatus(msg);
}

static int g_autoTick = 0;

static bool SameStacks(const std::vector<StackEntry>& a, const std::vector<StackEntry>& b) {
    if (a.size() != b.size())
        return false;
    for (size_t i = 0; i < a.size(); i++)
        if (a[i].stack != b[i].stack || a[i].amount != b[i].amount || a[i].name != b[i].name ||
            (int)a[i].dur != (int)b[i].dur || (int)a[i].maxDur != (int)b[i].maxDur)
            return false;
    return true;
}

void AutoRefresh() {
    if (g_busy || !IsWindowVisible(g_wnd) || IsIconic(g_wnd))
        return;
    g_busy = true;
    // Inventories (every 3rd tick)
    if (++g_autoTick % 3 == 0) {
        int c = SelColl();
        Il2CppObject* coll = c >= 0 ? g_colls[c].coll : nullptr;
        std::vector<CollEntry> before = g_colls;
        size_t defs = g_defs.size();
        if (RunOnMain([&] { MT_LoadInventories(true); }, 3000)) {
            ApplyUiLanguage();
            if (g_defs.size() != defs)
                FillDefs();
            bool same = before.size() == g_colls.size();
            for (size_t i = 0; same && i < before.size(); i++)
                same = before[i].coll == g_colls[i].coll && before[i].label == g_colls[i].label;
            if (!same) {
                FillColls(coll);
                if (coll && SelColl() < 0)
                    ReloadStacks();
            }
        }
    }
    // Items of the selected inventory (every tick)
    int c = SelColl();
    if (c >= 0) {
        int s = SelStack();
        Il2CppObject* stack = s >= 0 ? g_stacks[s].stack : nullptr;
        Il2CppObject* coll = g_colls[c].coll;
        std::vector<StackEntry> before = g_stacks;
        if (RunOnMain([&] { MT_LoadStacks(coll); }, 3000) && !SameStacks(before, g_stacks))
            FillItems(stack);
    }
    g_busy = false;
}
