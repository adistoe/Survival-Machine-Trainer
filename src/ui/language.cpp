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
    for (auto& c : g_captions)
        SetWindowTextW(c.first, T(c.second));
    SendMessageW(hCollSearch, EM_SETCUEBANNER, TRUE, (LPARAM)T(L"Search \u2026"));
    SendMessageW(hSearch, EM_SETCUEBANNER, TRUE, (LPARAM)T(L"Search name or ID \u2026"));
    for (Table* t : {&g_tColls, &g_tItems, &g_tDefs})
        SetHeaders(*t);
    int sel = (int)SendMessageW(hLang, CB_GETCURSEL, 0, 0);
    SendMessageW(hLang, CB_RESETCONTENT, 0, 0);
    for (const wchar_t* t : {L"As in game", L"German", L"English"})
        SendMessageW(hLang, CB_ADDSTRING, 0, (LPARAM)T(t));
    SendMessageW(hLang, CB_SETCURSEL, sel < 0 ? 0 : sel, 0);
    for (auto& o : g_options)
        if (o.List())
            FillWeather(o.h);
    ShowItemsOf();
    RedrawWindow(g_content, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
}
