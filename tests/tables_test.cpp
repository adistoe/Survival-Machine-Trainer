#include <windows.h>
#include <commctrl.h>

#include <cstdint>
#include <string>
#include <vector>

#include "check.h"
#include "core/settings.h"
#include "game/inventories.h"
#include "temp_control.h"
#include "temp_settings.h"
#include "ui/controls.h"
#include "ui/inventory_tables.h"
#include "ui/table.h"

static Il2CppObject* Id(uintptr_t n) {
    return (Il2CppObject*)n;
}

static HMODULE LoadControls() {
    HMODULE dll = LoadLibraryW(L"comctl32.dll");
    if (auto init = (void(WINAPI*)())(void*)GetProcAddress(dll, "InitCommonControls"))
        init();
    return dll;
}

// The tables and search fields with a few invented entries
struct TempTables {
    HMODULE dll = LoadControls();
    TempControl inventories{WC_LISTVIEWW, LVS_REPORT | LVS_SINGLESEL}, items{WC_LISTVIEWW, LVS_REPORT | LVS_SINGLESEL},
        catalog{WC_LISTVIEWW, LVS_REPORT | LVS_SINGLESEL};
    TempControl inventorySearch{L"EDIT"}, catalogSearch{L"EDIT"};

    TempTables() {
        g_tables = {};
        g_ui = {};
        g_tables.inventories.h = inventories.get();
        g_tables.items.h = items.get();
        g_tables.catalog.h = catalog.get();
        g_inventoryControls.inventorySearch = inventorySearch.get();
        g_inventoryControls.catalogSearch = catalogSearch.get();
        for (Table* t : {&g_tables.inventories, &g_tables.items, &g_tables.catalog})
            for (int i = 0; i < (int)t->titles.size(); i++) {
                LVCOLUMNW c{};
                c.mask = LVCF_WIDTH;
                c.cx = 50;
                ListView_InsertColumn(t->h, i, &c);
            }
        g_data = {};
        g_data.collections = {{Id(1), L"Chest Default", L"Chest", L"Default", 10},
                              {Id(2), L"Player Hotbar", L"Player", L"Hotbar", 9},
                              {Id(3), L"Player Default", L"Player", L"Default", 0}};
        g_data.stacks = {{Id(11), L"Sword 10", L"_Sword", 1, 30, 100},
                         {Id(12), L"Jam", L"_Jam", 24},
                         {Id(13), L"", L"_Axe", 5, 90, 100},
                         {Id(14), L"Sword 9", L"_Old", 100, 7, 0}};
        g_data.definitions = {{Id(21), L"Apple", L"_Material_Apple"}, {Id(22), L"", L"_Banner"}};
    }

    ~TempTables() {
        g_tables = {};
        g_ui = {};
        g_data = {};
        g_inventoryControls = {};
    }

    TempTables(const TempTables&) = delete;
    TempTables& operator=(const TempTables&) = delete;
};

static std::string Rows(const Table& t) {
    std::string r;
    for (int i : t.view)
        r += std::to_string(i);
    return r;
}

static std::string Sorted(Table& t, int column, bool down) {
    t.view.clear();
    for (int i = 0; i < ListView_GetItemCount(t.h); i++)
        t.view.push_back(i);
    t.sort = column;
    t.down = down;
    SortView(t);
    return Rows(t);
}

TEST(tables, cells) {
    TempTables tables;
    EQUAL(CellText(g_tables.inventories, 0, 0), L"Chest");
    EQUAL(CellText(g_tables.inventories, 0, 1), L"Default");
    EQUAL(CellText(g_tables.inventories, 0, 2), L"10");
    EQUAL(CellText(g_tables.catalog, 0, 0), L"Apple");
    EQUAL(CellText(g_tables.catalog, 1, 0), L"_Banner");  // no name known
    EQUAL(CellText(g_tables.items, 2, 0), L"_Axe");
    EQUAL(CellText(g_tables.items, 1, 2), L"24");
}

TEST(tables, durability) {
    TempTables tables;
    EQUAL(CellText(g_tables.items, 0, 3), L"30 %  (30/100)");
    EQUAL(CellText(g_tables.items, 1, 3), L"");   // does not wear out
    EQUAL(CellText(g_tables.items, 3, 3), L"7");  // unknown maximum
}

TEST(tables, sorting) {
    TempTables tables;
    FillColls();
    FillItems();
    EQUAL(Sorted(g_tables.inventories, 2, false), "210");  // as numbers
    EQUAL(Sorted(g_tables.inventories, 0, false), "012");  // equal ones keep their order
    EQUAL(Sorted(g_tables.items, 0, false), "2130");       // 9 before 10
    EQUAL(Sorted(g_tables.items, 2, true), "3120");
    EQUAL(Sorted(g_tables.items, 3, false), "0231");  // without durability always last
    EQUAL(Sorted(g_tables.items, 3, true), "3201");
    EQUAL(Sorted(g_tables.items, -1, false), "0123");
}

TEST(tables, clicks_on_a_title) {
    TempSettings settings;
    TempTables tables;
    FillItems(Id(13));
    SortBy(g_tables.items, 2);
    EQUAL(Rows(g_tables.items), "0213");
    EQUAL(SelStack(), 2);  // the selected item stays selected
    SortBy(g_tables.items, 2);
    EQUAL(Rows(g_tables.items), "3120");
    EQUAL(IniInt(L"ItemsSortBy", -1), 2);
    EQUAL(IniInt(L"ItemsSortDown", 0), 1);
    SortBy(g_tables.items, 2);
    EQUAL(Rows(g_tables.items), "0123");
    EQUAL(SelStack(), 2);
    EQUAL(IniInt(L"ItemsSortBy", 0), -1);
    SortBy(g_tables.items, 9);
    EQUAL(g_tables.items.sort, -1);
}

TEST(tables, search) {
    TempTables tables;
    SetWindowTextW(tables.inventorySearch.get(), L"PLAYER");
    FillColls(Id(3));
    EQUAL(Rows(g_tables.inventories), "12");
    EQUAL(SelColl(), 2);
    SetWindowTextW(tables.catalogSearch.get(), L"_banner");
    FillDefs();
    EQUAL(Rows(g_tables.catalog), "1");
    SetWindowTextW(tables.catalogSearch.get(), L"nothing");
    FillDefs();
    EQUAL(Rows(g_tables.catalog), "");
}

TEST(tables, found_inventories) {
    TempTables tables;
    g_ui.findActive = true;
    g_data.found = {{Id(1), 5}, {Id(3), 1}};
    FillColls();
    EQUAL(Rows(g_tables.inventories), "02");
    SetWindowTextW(tables.inventorySearch.get(), L"chest");
    FillColls();
    EQUAL(Rows(g_tables.inventories), "0");
}

TEST(tables, refresh_keeps_selection) {
    TempTables tables;
    FillItems(Id(14));
    EQUAL(SelStack(), 3);
    g_data.stacks.erase(g_data.stacks.begin());
    FillItems(Id(14));
    EQUAL(SelStack(), 2);
    EQUAL(ListView_GetItemCount(g_tables.items.h), 3);
    FillItems(Id(11));  // gone
    EQUAL(SelStack(), -1);
}
