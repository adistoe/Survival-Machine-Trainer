// Tables with sortable columns.
#pragma once
#include <windows.h>

#include <string>
#include <vector>

struct Table {
    const wchar_t* key;  // name in the settings
    std::vector<const wchar_t*> titles;
    std::vector<double> share;  // width of each column as a share of the table width
    HWND h = nullptr;
    std::vector<int> view;  // entry shown in each row
    std::vector<int> px;    // column widths set by the last layout
    int sort = -1;          // sorted column, -1 = usual order
    bool down = false;
};

struct Tables {
    Table inventories{L"Inventories", {L"Inventory", L"Section", L"Items"}, {0.60, 0.27, 0.12}};
    Table items{L"Items", {L"Name", L"ID", L"Amount", L"Durability"}, {0.35, 0.23, 0.17, 0.24}};
    Table catalog{L"AddItems", {L"Name", L"ID"}, {0.47, 0.52}};  // all items that can be added
};

extern Tables g_tables;

std::wstring CellText(const Table& t, int i, int col);
// Sorts the rows by the chosen column. Items without durability always come last.
void SortView(Table& t);
void SetHeaders(Table& t);
int SelRow(const Table& t);
int SelEntry(const Table& t);
void SelectRow(const Table& t, int row);

// Shows the entries of t.view and selects the given one without reporting it as a click. Only rows that differ are
// changed, so the table stays where it is while it refreshes; toTop scrolls up because other entries are shown.
void ShowRows(Table& t, int entry = -1, bool toTop = false);
void SortBy(Table& t, int column);

// The columns fill the table and keep the proportions the user gave them.
void ReadColumns(Table& t);
void FitColumns(Table& t);
HWND MakeTable(Table& t, int id);
