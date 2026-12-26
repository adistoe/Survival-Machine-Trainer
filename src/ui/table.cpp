#include "ui/table.h"

#include <windows.h>
#include <commctrl.h>

#include <algorithm>
#include <cstdlib>
#include <string>
#include <vector>

#include "core/settings.h"
#include "game/inventories.h"
#include "lang/lang.h"
#include "ui/controls.h"
#include "ui/theme.h"

Table g_tColls{L"Inventories", {L"Inventory", L"Section", L"Items"}, {0.60, 0.27, 0.12}};
Table g_tItems{L"Items", {L"Name", L"ID", L"Amount", L"Durability"}, {0.35, 0.23, 0.17, 0.24}};
Table g_tDefs{L"AddItems", {L"Name", L"ID"}, {0.47, 0.52}};

std::wstring CellText(const Table& t, int i, int col) {
    if (&t == &g_tColls) {
        const CollEntry& e = g_colls[i];
        return col == 0 ? e.inventory : col == 1 ? e.section : std::to_wstring(e.count);
    }
    if (&t == &g_tDefs) {
        const DefEntry& d = g_defs[i];
        return col == 1 || d.name.empty() ? d.id : d.name;
    }
    const StackEntry& s = g_stacks[i];
    if (col == 0)
        return s.name.empty() ? s.id : s.name;
    if (col == 1)
        return s.id;
    if (col == 2)
        return std::to_wstring(s.amount);
    if (s.dur < 0)
        return L"";
    if (s.maxDur <= 0)
        return std::to_wstring((int)(s.dur + 0.5f));
    return std::to_wstring((int)(s.dur / s.maxDur * 100.0f + 0.5f)) + L" %  (" + std::to_wstring((int)(s.dur + 0.5f)) +
           L"/" + std::to_wstring((int)(s.maxDur + 0.5f)) + L")";
}

// Sorts the rows by the chosen column. Items without durability always come last.
static double SortNumber(const Table& t, int i, int col) {
    if (&t == &g_tColls && col == 2)
        return g_colls[i].count;
    if (&t == &g_tItems && col == 2)
        return g_stacks[i].amount;
    if (&t == &g_tItems && col == 3) {
        const StackEntry& s = g_stacks[i];
        return s.dur < 0 ? -1 : s.maxDur > 0 ? s.dur / s.maxDur : s.dur;
    }
    return 0;
}

static void SortView(Table& t) {
    if (t.sort < 0)
        return;

    struct Key {
        double n;
        std::wstring s;
        int i;
    };

    std::vector<Key> keys;
    bool dur = &t == &g_tItems && t.sort == 3, number = dur || (&t != &g_tDefs && t.sort == 2);
    for (int i : t.view)
        keys.push_back({SortNumber(t, i, t.sort), number ? L"" : CellText(t, i, t.sort), i});
    std::stable_sort(keys.begin(), keys.end(), [&](const Key& a, const Key& b) {
        if (dur && (a.n < 0) != (b.n < 0))
            return b.n < 0;
        if (a.n != b.n)
            return t.down ? a.n > b.n : a.n < b.n;
        int c = CompareStringW(LOCALE_USER_DEFAULT, NORM_IGNORECASE | SORT_DIGITSASNUMBERS, a.s.c_str(), -1,
                               b.s.c_str(), -1) -
                CSTR_EQUAL;
        return t.down ? c > 0 : c < 0;
    });
    for (size_t k = 0; k < keys.size(); k++)
        t.view[k] = keys[k].i;
}

void SetHeaders(Table& t) {
    for (int i = 0; i < (int)t.titles.size(); i++) {
        std::wstring s = T(t.titles[i]);
        if (i == t.sort)
            s = (t.down ? L"\u2193 " : L"\u2191 ") + s;
        LVCOLUMNW c{};
        c.mask = LVCF_TEXT;
        c.pszText = (LPWSTR)s.c_str();
        ListView_SetColumn(t.h, i, &c);
    }
    RedrawWindow(t.h, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_FRAME | RDW_ALLCHILDREN);
}

int SelRow(const Table& t) {
    return ListView_GetNextItem(t.h, -1, LVNI_SELECTED);
}

int SelEntry(const Table& t) {
    int r = SelRow(t);
    return r >= 0 && r < (int)t.view.size() ? t.view[r] : -1;
}

void SelectRow(const Table& t, int row) {
    if (row >= 0 && row < (int)t.view.size())
        ListView_SetItemState(t.h, row, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
}

void ShowRows(Table& t, int entry, bool toTop) {
    SortView(t);
    bool before = g_programmatic;
    g_programmatic = true;
    int n = (int)t.view.size(), have = ListView_GetItemCount(t.h), select = -1;
    bool many = std::abs(n - have) > 50;
    if (many)
        SendMessageW(t.h, WM_SETREDRAW, FALSE, 0);
    while (have > n)
        ListView_DeleteItem(t.h, --have);
    for (int r = 0; r < n; r++) {
        if (r >= have) {
            LVITEMW it{};
            it.mask = LVIF_TEXT;
            it.iItem = r;
            it.pszText = (LPWSTR)L"";
            ListView_InsertItem(t.h, &it);
        }
        for (int c = 0; c < (int)t.titles.size(); c++) {
            std::wstring s = CellText(t, t.view[r], c);
            wchar_t old[256] = L"";
            ListView_GetItemText(t.h, r, c, old, 256);
            if (s != old)
                ListView_SetItemText(t.h, r, c, (LPWSTR)s.c_str());
        }
        if (t.view[r] == entry)
            select = r;
    }
    if (many) {
        SendMessageW(t.h, WM_SETREDRAW, TRUE, 0);
        InvalidateRect(t.h, nullptr, TRUE);
    }
    if (SelRow(t) != select) {
        ListView_SetItemState(t.h, -1, 0, LVIS_SELECTED | LVIS_FOCUSED);
        SelectRow(t, select);
    }
    if (toTop && n)
        ListView_EnsureVisible(t.h, 0, FALSE);
    g_programmatic = before;
}

void SortBy(Table& t, int column) {
    if (column < 0 || column >= (int)t.titles.size())
        return;
    int entry = SelEntry(t);
    if (t.sort != column) {
        t.sort = column;
        t.down = false;
    } else if (!t.down)
        t.down = true;
    else {
        t.sort = -1;
        std::sort(t.view.begin(), t.view.end());
    }
    IniSet(std::wstring(t.key) + L"SortBy", t.sort);
    IniSet(std::wstring(t.key) + L"SortDown", t.down);
    SetHeaders(t);
    ShowRows(t, entry, true);
}

void ReadColumns(Table& t) {
    int sum = 0;
    for (int p : t.px)
        sum += p;
    if (!sum)
        return;
    double all = 0;
    for (double s : t.share)
        all += s;
    for (size_t i = 0; i < t.px.size(); i++) {
        int w = ListView_GetColumnWidth(t.h, (int)i);
        if (w != t.px[i]) {
            t.share[i] = w * all / sum;
            t.px[i] = w;
        }
    }
}

void FitColumns(Table& t) {
    RECT rc;
    GetWindowRect(t.h, &rc);
    int w = rc.right - rc.left - GetSystemMetrics(SM_CXVSCROLL) - S(2);
    t.px.assign(t.share.size(), 0);
    for (size_t i = 0; i < t.share.size(); i++) {
        t.px[i] = std::max(S(24), (int)(t.share[i] * w));
        ListView_SetColumnWidth(t.h, (int)i, t.px[i]);
    }
}

HWND MakeTable(Table& t, int id) {
    t.h = MakeCtl(WC_LISTVIEWW, L"", LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS | WS_TABSTOP, id);
    if (pSetWindowTheme)
        pSetWindowTheme(t.h, L"Explorer", nullptr);
    ListView_SetExtendedListViewStyle(t.h, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER);
    std::wstring key = t.key;
    t.sort = IniInt(key + L"SortBy", -1);
    t.down = IniInt(key + L"SortDown", 0) != 0;
    if (t.sort >= (int)t.titles.size())
        t.sort = -1;
    for (int i = 0; i < (int)t.titles.size(); i++) {
        t.share[i] =
            std::min(std::max(IniInt(key + L"Column" + std::to_wstring(i), (int)(t.share[i] * 1000)), 20), 3000) /
            1000.0;
        LVCOLUMNW c{};
        c.mask = LVCF_WIDTH | LVCF_TEXT;
        c.cx = 50;
        c.pszText = (LPWSTR)L" ";  // Windows never shows the title of a column created without text
        ListView_InsertColumn(t.h, i, &c);
    }
    return t.h;
}
