#include "ui/language.h"

#include <windows.h>
#include <commctrl.h>

#include "lang/lang.h"
#include "ui/controls.h"
#include "ui/inventory_tables.h"
#include "ui/options.h"
#include "ui/table.h"

static bool g_appliedDe = false;

void ApplyUiLanguage(bool force) {
    if (!force && g_appliedDe == g_uiDe)
        return;
    g_appliedDe = g_uiDe;
    for (auto& c : g_controlGroups.translated)
        SetWindowTextW(c.first, T(c.second));
    SendMessageW(g_inventoryControls.inventorySearch, EM_SETCUEBANNER, TRUE, (LPARAM)T(L"Search \u2026"));
    SendMessageW(g_inventoryControls.catalogSearch, EM_SETCUEBANNER, TRUE, (LPARAM)T(L"Search name or ID \u2026"));
    for (Table* t : {&g_tables.inventories, &g_tables.items, &g_tables.catalog})
        SetHeaders(*t);
    int sel = (int)SendMessageW(g_window.language, CB_GETCURSEL, 0, 0);
    SendMessageW(g_window.language, CB_RESETCONTENT, 0, 0);
    for (const wchar_t* t : {L"As in game", L"German", L"English"})
        SendMessageW(g_window.language, CB_ADDSTRING, 0, (LPARAM)T(t));
    SendMessageW(g_window.language, CB_SETCURSEL, sel < 0 ? 0 : sel, 0);
    for (auto& o : g_options)
        if (o.List())
            FillWeather(o.h);
    ShowItemsOf();
    RedrawWindow(g_window.content, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
}
