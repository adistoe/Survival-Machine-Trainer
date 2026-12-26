#include "ui/window.h"

#include <windows.h>
#include <commctrl.h>

#include <algorithm>
#include <string>

#include "core/app.h"
#include "core/settings.h"
#include "game/blueprints.h"
#include "game/diagnostics.h"
#include "game/machine.h"
#include "game/options.h"
#include "game/player.h"
#include "game/time_of_day.h"
#include "game/weather.h"
#include "game/zombies.h"
#include "lang/lang.h"
#include "loader/loader_api.h"
#include "ui/actions.h"
#include "ui/controls.h"
#include "ui/create_controls.h"
#include "ui/drawing.h"
#include "ui/host.h"
#include "ui/inventory_tables.h"
#include "ui/layout.h"
#include "ui/options.h"
#include "ui/panel.h"
#include "ui/refresh.h"
#include "ui/table.h"
#include "ui/theme.h"

static const UINT WM_CHECK_SELECTION = WM_APP + 0x3B1;

// A timer reloads the item table every 2 s and the inventory table every 6 s.
// Selection and scroll position are kept; nothing is redrawn if nothing changed.
static const UINT_PTR AUTO_TIMER = 1, START_TIMER = 2, EXTRAS_TIMER = 3;
static const UINT AUTO_INTERVAL_MS = 2000;

static void SaveWindow() {
    for (Table* t : {&g_tables.inventories, &g_tables.items, &g_tables.catalog}) {
        ReadColumns(*t);
        for (size_t i = 0; i < t->share.size(); i++)
            IniSet(std::wstring(t->key) + L"Column" + std::to_wstring(i), (int)(t->share[i] * 1000 + 0.5));
    }
    RECT r;
    if (IsIconic(g_window.main) || IsZoomed(g_window.main) || !GetWindowRect(g_window.main, &r))
        return;
    IniSet(L"WindowX", r.left);
    IniSet(L"WindowY", r.top);
    IniSet(L"WindowW", r.right - r.left);
    IniSet(L"WindowH", r.bottom - r.top);
}

static LRESULT CALLBACK TrainerProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_CREATE:
        g_window.main = h;
        g_window.content = CreateWindowExW(WS_EX_CONTROLPARENT, L"SMTrainerPanel", L"",
                                           WS_CHILD | WS_VISIBLE | WS_VSCROLL | WS_CLIPCHILDREN, 0, 0, 10, 10, h,
                                           nullptr, g_app.instance, nullptr);
        g_window.bar =
            CreateWindowExW(WS_EX_CONTROLPARENT, L"SMTrainerPanel", L"", WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN, 0, 0,
                            10, 10, h, nullptr, g_app.instance, nullptr);
        CreateControls();
        SetTimer(h, START_TIMER, 100, nullptr);
        SetTimer(h, AUTO_TIMER, AUTO_INTERVAL_MS, nullptr);
        SetTimer(h, EXTRAS_TIMER, 100, nullptr);
        return 0;
    case WM_SIZE:
        Layout();
        return 0;
    case WM_GETMINMAXINFO: {
        MINMAXINFO* mm = (MINMAXINFO*)lp;
        MONITORINFO mi{};
        mi.cbSize = sizeof(mi);
        int w = S(840), ht = S(480);
        if (GetMonitorInfoW(MonitorFromWindow(h, MONITOR_DEFAULTTONEAREST), &mi)) {
            w = std::min(w, (int)(mi.rcWork.right - mi.rcWork.left));
            ht = std::min(ht, (int)(mi.rcWork.bottom - mi.rcWork.top));
        }
        mm->ptMinTrackSize = {w, ht};
        return 0;
    }
    case WM_DRAWITEM:
        DrawButton((DRAWITEMSTRUCT*)lp);
        return TRUE;
    case WM_TIMER:
        if (wp == START_TIMER) {
            KillTimer(h, START_TIMER);
            BusyGuard busy;
            Refresh();
        }
        if (wp == AUTO_TIMER) {
            if (!g_ui.busy) {
                BusyGuard busy;
                UpdateClient();
            }
            AutoRefresh();
        }
        if (wp == EXTRAS_TIMER) {
            UpdateExtras();
            SpawnStep();
        }
        return 0;
    case WM_CHECK_SELECTION:  // a click below the last row removes the selection
        if (SelColl() < 0) {
            ReloadStacks();
            SetStatus(L"");
        }
        return 0;
    case WM_NOTIFY: {
        NMHDR* n = (NMHDR*)lp;
        Table* t = n->hwndFrom == g_inventoryControls.inventories ? &g_tables.inventories
                   : n->hwndFrom == g_inventoryControls.items     ? &g_tables.items
                   : n->hwndFrom == g_inventoryControls.catalog   ? &g_tables.catalog
                                                                  : nullptr;
        if (!t || !n->hwndFrom)
            break;
        if (n->code == LVN_COLUMNCLICK) {
            SortBy(*t, ((NMLISTVIEW*)lp)->iSubItem);
            return 0;
        }
        if (n->code == LVN_ITEMCHANGED && !g_ui.fillingTable) {
            NMLISTVIEW* v = (NMLISTVIEW*)lp;
            bool is = v->uNewState & LVIS_SELECTED, was = v->uOldState & LVIS_SELECTED;
            if (!(v->uChanged & LVIF_STATE) || is == was)
                return 0;
            if (t == &g_tables.items)
                ShowAmount();
            if (t == &g_tables.inventories && is) {
                BusyGuard busy;
                ReloadStacks();
                SetStatus(L"");
            }
            if (t == &g_tables.inventories && !is)
                PostMessageW(h, WM_CHECK_SELECTION, 0, 0);
            return 0;
        }
        if (n->code == NM_CUSTOMDRAW) {
            NMLVCUSTOMDRAW* d = (NMLVCUSTOMDRAW*)lp;
            if (d->nmcd.dwDrawStage == CDDS_PREPAINT)
                return CDRF_NOTIFYITEMDRAW;
            if (d->nmcd.dwDrawStage == CDDS_ITEMPREPAINT) {
                d->clrText = C_TEXT;
                d->clrTextBk = d->nmcd.dwItemSpec % 2 ? C_ROW : C_CARD;
            }
            return CDRF_DODEFAULT;
        }
        break;
    }
    case WM_COMMAND: {
        if (g_ui.fillingTable || g_optionState.filling)
            return 0;
        BusyGuard busy;
        int code = HIWORD(wp);
        for (auto& o : g_options) {
            if (LOWORD(wp) != ID_OPTION + o.id)
                continue;
            if (code != (o.check ? BN_CLICKED : o.List() ? CBN_SELCHANGE : EN_CHANGE) && code != EN_KILLFOCUS)
                return 0;
            if (g_optionState.client && o.id == O_WEATHER && OptionValue(o) == WEATHER_BLIZZARD) {
                ShowOption(o, g_optionState.values.v[o.id]);
                SetStatus(T(L"Only the host can start a blizzard."));
                return 0;
            }
            ReadOptions();
            if (code == EN_KILLFOCUS && !o.check)
                ShowOption(o, g_optionState.values.v[o.id]);
            IniSet(o.key, NumberText(g_optionState.values.v[o.id]));  // at once, the game can end at any time
            for (HWND s : g_window.sections)
                InvalidateRect(s, nullptr, FALSE);
            return 0;
        }
        switch (LOWORD(wp)) {
        case ID_REFRESH:
            Refresh();
            break;
        case ID_RELOAD:
            SetStatus(T(L"Reloading editor \u2026"));
            g_app.loader->RequestReload();
            break;
        case ID_DIAG: {
            SetStatus(T(L"Running diagnostics \u2026"));
            std::wstring res;
            if (!RunOnMain([&] { res = MT_Diagnose(); }, 120000))
                res = T(L"Game not responding.");
            SetStatus(res);
            break;
        }
        case ID_COLLSEARCH:
            if (code == EN_CHANGE) {
                FillColls(nullptr, true);
                ReloadStacks();
            }
            break;
        case ID_SEARCH:
            if (code == EN_CHANGE)
                FillDefs(true);
            break;
        case ID_SETAMOUNT:
            ChangeStack(false);
            break;
        case ID_DELETE:
            ChangeStack(true);
            break;
        case ID_REPAIR:
            RepairItems(false);
            break;
        case ID_REPAIRALL:
            RepairItems(true);
            break;
        case ID_ADD:
            AddItem();
            break;
        case ID_FIND:
            FindItem();
            break;
        case ID_LANG:
            if (code == CBN_SELCHANGE)
                ChooseNames();
            break;
        case ID_RESET:
            ResetOptions();
            break;
        case ID_SPAWN:
            SpawnZombies();
            break;
        case ID_MIDDLE:
            if (code == BN_CLICKED)
                IniSet(L"TimeMiddle", SendMessageW(g_worldControls.middle, BM_GETCHECK, 0, 0) == BST_CHECKED);
            break;
        case ID_DAY:
        case ID_DUSK:
        case ID_NIGHT: {
            int to = LOWORD(wp) - ID_DAY;
            bool middle = SendMessageW(g_worldControls.middle, BM_GETCHECK, 0, 0) == BST_CHECKED;
            std::wstring res;
            if (!RunOnMain([&] { res = MT_SetTime(to, middle); }, 5000))
                res = T(L"Game not responding.");
            SetStatus(res);
            break;
        }
        case ID_SPAWNCOUNT: {
            bool ok;
            int n = ReadInt(g_worldControls.spawnCount, ok);
            if (code == EN_CHANGE && ok && n >= 1 && n <= MAX_SPAWN)
                IniSet(L"SpawnCount", n);
            break;
        }
        case ID_ZOMBIE ... ID_ZOMBIE + ZOMBIES - 1: {
            int i = LOWORD(wp) - ID_ZOMBIE;
            if (code == BN_CLICKED)
                IniSet(std::wstring(L"Spawn") + kZombies[i].key,
                       SendMessageW(g_worldControls.zombieTypes[i], BM_GETCHECK, 0, 0) == BST_CHECKED);
            break;
        }
        case ID_TELEPORT: {
            std::wstring res;
            SetStatus(RunOnMain([&] { res = MT_Teleport(); }) ? res : T(L"Game not responding."));
            break;
        }
        case ID_BLUEPRINTS: {
            if (MessageBoxW(
                    g_window.main,
                    T(L"Unlock all blueprints for all players?\n\nThis cannot be undone once the game has saved. Make a copy of your save first."),
                    T(L"Unlock all blueprints"), MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) != IDYES)
                break;
            std::wstring res;
            SetStatus(RunOnMain([&] { res = MT_UnlockBlueprints(); }, 30000) ? res : T(L"Game not responding."));
            break;
        }
        case ID_MACHINE:
        case ID_KILLALL: {
            std::wstring res;
            bool ok = LOWORD(wp) == ID_MACHINE
                          ? RunOnMain([&] { res = MT_RepairMachine(); }, 30000)
                          : RunOnMain([&] { res = MT_KillAllZombies(g_optionState.values.On(O_HEADSHOT)); }, 30000);
            SetStatus(ok ? res : T(L"Game not responding."));
            break;
        }
        case ID_SECTION:
        case ID_SECTION + 1: {
            int k = LOWORD(wp) - ID_SECTION;
            g_layout.open[k] = !g_layout.open[k];
            IniSet(L"SectionOpen" + std::to_wstring(k), g_layout.open[k]);
            Layout();
            break;
        }
        case IDOK:  // Enter in an amount field
            if (GetFocus() == g_inventoryControls.amount)
                ChangeStack(false);
            else if (GetFocus() == g_inventoryControls.addAmount)
                AddItem();
            else if (GetFocus() == g_worldControls.spawnCount)
                SpawnZombies();
            break;
        case IDCANCEL:  // Esc in a search field
            if (GetFocus() == g_inventoryControls.catalogSearch || GetFocus() == g_inventoryControls.inventorySearch) {
                SetWindowTextW(GetFocus(), L"");
                if (GetFocus() == g_inventoryControls.catalogSearch)
                    FillDefs();
                else {
                    FillColls();
                    ReloadStacks();
                }
            }
            break;
        }
        return 0;
    }
    // Closing the window ends the trainer. The loader stays in the game; starting SMTrainer.exe again loads the trainer
    // anew.
    case WM_CLOSE:
        Log("Window closed");
        [[fallthrough]];
    case WM_TRAINER_STOP: {
        SaveWindow();
        for (auto& o : g_options)
            IniSet(o.key, NumberText(g_optionState.values.v[o.id]));
        if (g_optionState.running)
            RunOnMain([] { MT_ExtrasOff(); }, 3000);
        RECT wr;
        if (!IsIconic(h) && !IsZoomed(h) && GetWindowRect(h, &wr)) {
            g_app.loader->winX = wr.left;
            g_app.loader->winY = wr.top;
        }
        DestroyWindow(h);
        return 0;
    }
    case WM_EXITSIZEMOVE:
        SaveWindow();
        return 0;
    case WM_ACTIVATE:
        if (LOWORD(wp) == WA_INACTIVE && IsWindowVisible(h))
            SaveWindow();
        break;
    case WM_DESTROY:
        KillTimer(h, AUTO_TIMER);
        KillTimer(h, START_TIMER);
        KillTimer(h, EXTRAS_TIMER);
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(h, msg, wp, lp);
}

DWORD WINAPI UiThread(LPVOID ready) {
    wchar_t self[MAX_PATH] = L"";
    GetModuleFileNameW(g_app.instance, self, MAX_PATH);
    ACTCTXW ac{};
    ac.cbSize = sizeof(ac);
    ac.dwFlags = ACTCTX_FLAG_HMODULE_VALID | ACTCTX_FLAG_RESOURCE_NAME_VALID;
    ac.hModule = g_app.instance;
    ac.lpSource = self;
    ac.lpResourceName = MAKEINTRESOURCEW(2);
    HANDLE actx = CreateActCtxW(&ac);
    ULONG_PTR cookie = 0;
    if (actx != INVALID_HANDLE_VALUE)
        ActivateActCtx(actx, &cookie);
    else
        Log("Modern look not available (%lu)", GetLastError());
    HMODULE cc = LoadLibraryW(L"comctl32.dll"), ux = LoadLibraryW(L"uxtheme.dll");
    auto init = (BOOL(WINAPI*)(const INITCOMMONCONTROLSEX*))(void*)GetProcAddress(cc, "InitCommonControlsEx");
    g_comctl.setSubclass = (decltype(g_comctl.setSubclass))(void*)GetProcAddress(cc, "SetWindowSubclass");
    g_comctl.removeSubclass = (decltype(g_comctl.removeSubclass))(void*)GetProcAddress(cc, "RemoveWindowSubclass");
    g_comctl.defSubclassProc = (decltype(g_comctl.defSubclassProc))(void*)GetProcAddress(cc, "DefSubclassProc");
    if (ux)
        g_comctl.setTheme = (decltype(g_comctl.setTheme))(void*)GetProcAddress(ux, "SetWindowTheme");
    INITCOMMONCONTROLSEX ic{sizeof(ic), ICC_LISTVIEW_CLASSES | ICC_STANDARD_CLASSES};
    if (init)
        init(&ic);
    {
        HDC dc = GetDC(nullptr);
        g_theme.dpi = GetDeviceCaps(dc, LOGPIXELSY);
        ReleaseDC(nullptr, dc);
    }
    NONCLIENTMETRICSW ncm{};
    ncm.cbSize = sizeof(ncm);
    SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0);
    LOGFONTW lf = ncm.lfMessageFont;
    g_theme.font = CreateFontIndirectW(&lf);
    lf.lfWeight = FW_SEMIBOLD;
    g_theme.boldFont = CreateFontIndirectW(&lf);
    lf.lfHeight = lf.lfHeight * 5 / 4;
    g_theme.sectionFont = CreateFontIndirectW(&lf);
    lf.lfHeight = ncm.lfMessageFont.lfHeight * 2;
    g_theme.titleFont = CreateFontIndirectW(&lf);
    g_theme.backgroundBrush = CreateSolidBrush(C_BG);
    g_theme.cardBrush = CreateSolidBrush(C_CARD);
    g_theme.noticeBrush = CreateSolidBrush(C_NOTICE);

    WNDCLASSW wc{};
    wc.lpfnWndProc = TrainerProc;
    wc.hInstance = g_app.instance;
    wc.lpszClassName = L"SMTrainerWnd";
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.hbrBackground = g_theme.backgroundBrush;
    RegisterClassW(&wc);
    WNDCLASSW pc{};
    pc.lpfnWndProc = PanelProc;
    pc.hInstance = g_app.instance;
    pc.lpszClassName = L"SMTrainerPanel";
    pc.hCursor = wc.hCursor;
    RegisterClassW(&pc);
    int w = S(1360), ht = S(1050);
    w = std::max(IniInt(L"WindowW", w), S(840));
    ht = std::max(IniInt(L"WindowH", ht), S(480));
    if (!IniStr(L"WindowX").empty()) {  // last position, unless that screen is gone
        int x = IniInt(L"WindowX", 80), y = IniInt(L"WindowY", 80);
        RECT bar{x, y, x + w, y + 40};
        if (MonitorFromRect(&bar, MONITOR_DEFAULTTONULL)) {
            g_app.loader->winX = x;
            g_app.loader->winY = y;
        }
    }
    RECT at{g_app.loader->winX, g_app.loader->winY, g_app.loader->winX + w, g_app.loader->winY + ht};
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    if (GetMonitorInfoW(MonitorFromRect(&at, MONITOR_DEFAULTTONEAREST),
                        &mi)) {  // never larger than the screen, and all of it visible
        RECT& a = mi.rcWork;
        w = std::min(w, (int)(a.right - a.left));
        ht = std::min(ht, (int)(a.bottom - a.top));
        g_app.loader->winX = std::max((int)a.left, std::min((int)g_app.loader->winX, (int)a.right - w));
        g_app.loader->winY = std::max((int)a.top, std::min((int)g_app.loader->winY, (int)a.bottom - ht));
    }
    HWND wnd =
        CreateWindowExW(0, L"SMTrainerWnd", L"Survival Machine Trainer", WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
                        g_app.loader->winX, g_app.loader->winY, w, ht, nullptr, nullptr, g_app.instance, nullptr);
    ShowWindow(wnd, SW_SHOW);
    SetForegroundWindow(wnd);
    SetEvent((HANDLE)ready);
    MSG m;
    while (GetMessageW(&m, nullptr, 0, 0) > 0) {
        if (!IsDialogMessageW(wnd, &m)) {
            TranslateMessage(&m);
            DispatchMessageW(&m);
        }
    }
    UnregisterClassW(L"SMTrainerWnd", g_app.instance);
    UnregisterClassW(L"SMTrainerPanel", g_app.instance);
    for (HGDIOBJ o :
         {(HGDIOBJ)g_theme.font, (HGDIOBJ)g_theme.boldFont, (HGDIOBJ)g_theme.sectionFont, (HGDIOBJ)g_theme.titleFont,
          (HGDIOBJ)g_theme.backgroundBrush, (HGDIOBJ)g_theme.cardBrush, (HGDIOBJ)g_theme.noticeBrush})
        DeleteObject(o);
    if (actx != INVALID_HANDLE_VALUE) {
        DeactivateActCtx(0, cookie);
        ReleaseActCtx(actx);
    }
    return 0;
}
