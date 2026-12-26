#include "ui/inventory_tables.h"

#include <algorithm>
#include <string>

#include "core/app.h"
#include "core/text.h"
#include "game/inventories.h"
#include "lang/lang.h"
#include "ui/controls.h"
#include "ui/table.h"
#include "unity/il2cpp_api.h"

bool g_findActive = false;

int SelColl() {
    return SelEntry(g_tColls);
}

int SelStack() {
    return SelEntry(g_tItems);
}

void ShowItemsOf() {
    int c = SelColl();
    SetWindowTextW(hItemsOf, c < 0 ? T(L"Select an inventory on the left.")
                                   : (g_colls[c].inventory + L" \u203A " + g_colls[c].section).c_str());
}

void FillColls(Il2CppObject* select, bool toTop) {
    std::wstring q = SearchText(hCollSearch);
    int entry = -1;
    g_tColls.view.clear();
    for (size_t i = 0; i < g_colls.size(); i++) {
        if (!q.empty() && Lower(g_colls[i].label).find(q) == std::wstring::npos)
            continue;
        if (g_findActive &&
            std::none_of(g_found.begin(), g_found.end(), [&](auto& f) { return f.first == g_colls[i].coll; }))
            continue;
        g_tColls.view.push_back((int)i);
        if (select && g_colls[i].coll == select)
            entry = (int)i;
    }
    ShowRows(g_tColls, entry, toTop);
    ShowItemsOf();
}

void FillItems(Il2CppObject* select, bool toTop) {
    int entry = -1;
    g_tItems.view.clear();
    for (size_t i = 0; i < g_stacks.size(); i++) {
        g_tItems.view.push_back((int)i);
        if (select && g_stacks[i].stack == select)
            entry = (int)i;
    }
    ShowRows(g_tItems, entry, toTop);
}

void FillDefs(bool toTop) {
    std::wstring q = SearchText(hSearch);
    int old = SelEntry(g_tDefs), entry = -1;
    std::wstring id = old >= 0 && old < (int)g_defs.size() ? g_defs[old].id : L"";
    g_tDefs.view.clear();
    for (size_t i = 0; i < g_defs.size(); i++)
        if (q.empty() || Lower(g_defs[i].name + L"  (" + g_defs[i].id + L")").find(q) != std::wstring::npos) {
            g_tDefs.view.push_back((int)i);
            if (!id.empty() && g_defs[i].id == id)
                entry = (int)i;
        }
    ShowRows(g_tDefs, entry, toTop);
}

void ShowAmount() {
    int s = SelStack();
    SetWindowTextW(hAmount, s >= 0 ? std::to_wstring(g_stacks[s].amount).c_str() : L"");
}

void ReloadStacks(bool keep) {
    int c = SelColl(), s = SelStack(), row = SelRow(g_tItems);
    Il2CppObject* stack = keep && s >= 0 ? g_stacks[s].stack : nullptr;
    std::wstring msg;
    if (c < 0)
        g_stacks.clear();
    else {
        Il2CppObject* coll = g_colls[c].coll;
        RunOnMain([&] { msg = MT_LoadStacks(coll); });
    }
    FillItems(stack, !keep);
    if (keep && row >= 0 && SelRow(g_tItems) < 0)
        SelectRow(g_tItems, std::min(row, (int)g_tItems.view.size() - 1));
    ShowAmount();
    ShowItemsOf();
}
