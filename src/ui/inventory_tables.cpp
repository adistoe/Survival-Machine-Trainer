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

int SelColl() {
    return SelEntry(g_tables.inventories);
}

int SelStack() {
    return SelEntry(g_tables.items);
}

void ShowItemsOf() {
    int c = SelColl();
    SetWindowTextW(g_inventoryControls.itemsOf,
                   c < 0 ? T(L"Select an inventory on the left.")
                         : (g_data.collections[c].inventory + L" \u203A " + g_data.collections[c].section).c_str());
}

void FillColls(Il2CppObject* select, bool toTop) {
    std::wstring q = SearchText(g_inventoryControls.inventorySearch);
    int entry = -1;
    g_tables.inventories.view.clear();
    for (size_t i = 0; i < g_data.collections.size(); i++) {
        if (!q.empty() && Lower(g_data.collections[i].label).find(q) == std::wstring::npos)
            continue;
        if (g_ui.findActive && std::none_of(g_data.found.begin(), g_data.found.end(),
                                            [&](auto& f) { return f.first == g_data.collections[i].coll; }))
            continue;
        g_tables.inventories.view.push_back((int)i);
        if (select && g_data.collections[i].coll == select)
            entry = (int)i;
    }
    ShowRows(g_tables.inventories, entry, toTop);
    ShowItemsOf();
}

void FillItems(Il2CppObject* select, bool toTop) {
    int entry = -1;
    g_tables.items.view.clear();
    for (size_t i = 0; i < g_data.stacks.size(); i++) {
        g_tables.items.view.push_back((int)i);
        if (select && g_data.stacks[i].stack == select)
            entry = (int)i;
    }
    ShowRows(g_tables.items, entry, toTop);
}

void FillDefs(bool toTop) {
    std::wstring q = SearchText(g_inventoryControls.catalogSearch);
    int old = SelEntry(g_tables.catalog), entry = -1;
    std::wstring id = old >= 0 && old < (int)g_data.definitions.size() ? g_data.definitions[old].id : L"";
    g_tables.catalog.view.clear();
    for (size_t i = 0; i < g_data.definitions.size(); i++)
        if (q.empty() || Lower(g_data.definitions[i].name + L"  (" + g_data.definitions[i].id + L")").find(q) !=
                             std::wstring::npos) {
            g_tables.catalog.view.push_back((int)i);
            if (!id.empty() && g_data.definitions[i].id == id)
                entry = (int)i;
        }
    ShowRows(g_tables.catalog, entry, toTop);
}

void ShowAmount() {
    int s = SelStack();
    SetWindowTextW(g_inventoryControls.amount, s >= 0 ? std::to_wstring(g_data.stacks[s].amount).c_str() : L"");
}

void ReloadStacks(bool keep) {
    int c = SelColl(), s = SelStack(), row = SelRow(g_tables.items);
    Il2CppObject* stack = keep && s >= 0 ? g_data.stacks[s].stack : nullptr;
    std::wstring msg;
    if (c < 0)
        g_data.stacks.clear();
    else {
        Il2CppObject* coll = g_data.collections[c].coll;
        RunOnMain([&] { msg = MT_LoadStacks(coll); });
    }
    FillItems(stack, !keep);
    if (keep && row >= 0 && SelRow(g_tables.items) < 0)
        SelectRow(g_tables.items, std::min(row, (int)g_tables.items.view.size() - 1));
    ShowAmount();
    ShowItemsOf();
}
