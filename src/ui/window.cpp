#include "ui/window.h"

#include <windows.h>
#include <commctrl.h>

#include <algorithm>
#include <cmath>
#include <cwchar>
#include <string>

#include "core/app.h"
#include "core/settings.h"
#include "game/options.h"
#include "loader/loader_api.h"
#include "ui/actions.h"
#include "ui/commands.h"
#include "ui/connection.h"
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
#include "win/handles.h"

static const wchar_t* const WINDOW_CLASS = L"SMTrainerWnd";
static const wchar_t* const PANEL_CLASS = L"SMTrainerPanel";
static const int MIN_WIDTH = 840, MIN_HEIGHT = 480;

static const UINT WM_CHECK_SELECTION = WM_APP + 0x3B1;

// A timer reloads the item table every 2 s and the inventory table every 6 s.
// Selection and scroll position are kept; nothing is redrawn if nothing changed.
static const UINT_PTR AUTO_TIMER = 1, START_TIMER = 2, EXTRAS_TIMER = 3;
static const UINT AUTO_INTERVAL_MS = 2000;

static void SaveWindow() {
    for (Table* t : {&g_tables.inventories, &g_tables.items, &g_tables.catalog}) {
        ReadColumns(*t);
        for (size_t i = 0; i < t->share.size(); i++)
            IniSet(std::wstring(t->key) + L"Column" + std::to_wstring(i), (int)std::lround(t->share[i] * 1000));
    }
    RECT r;
    if (IsIconic(g_window.main) || IsZoomed(g_window.main) || !GetWindowRect(g_window.main, &r))
        return;
    IniSet(L"WindowX", r.left);
    IniSet(L"WindowY", r.top);
    IniSet(L"WindowW", r.right - r.left);
    IniSet(L"WindowH", r.bottom - r.top);
}

static HWND CreatePanel(HWND parent, DWORD style) {
    return CreateWindowExW(WS_EX_CONTROLPARENT, PANEL_CLASS, L"", WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN | style, 0, 0,
                           10, 10, parent, nullptr, g_app.instance, nullptr);
}

static void OnCreate(HWND h) {
    g_window.main = h;
    g_window.content = CreatePanel(h, WS_VSCROLL);
    g_window.bar = CreatePanel(h, 0);
    CreateControls();
    StartLink();
    SetTimer(h, START_TIMER, 100, nullptr);
    SetTimer(h, AUTO_TIMER, AUTO_INTERVAL_MS, nullptr);
    SetTimer(h, EXTRAS_TIMER, 100, nullptr);
}

static void LimitSize(HWND h, MINMAXINFO* mm) {
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    int w = S(MIN_WIDTH), ht = S(MIN_HEIGHT);
    if (GetMonitorInfoW(MonitorFromWindow(h, MONITOR_DEFAULTTONEAREST), &mi)) {
        w = std::min(w, (int)(mi.rcWork.right - mi.rcWork.left));
        ht = std::min(ht, (int)(mi.rcWork.bottom - mi.rcWork.top));
    }
    mm->ptMinTrackSize = {w, ht};
}

static void OnTimer(HWND h, WPARAM timer) {
    if (timer == START_TIMER) {
        KillTimer(h, START_TIMER);
        BusyGuard busy;
        LookForSave();
    }
    if (timer == AUTO_TIMER) {
        if (!g_ui.busy) {
            BusyGuard busy;
            if (Ready())
                CheckSave();
            else
                WaitForSave();
            if (Ready())
                UpdateClient();
        }
        if (Ready())
            AutoRefresh();
    }
    if (timer == EXTRAS_TIMER && Ready()) {
        UpdateExtras();
        SpawnStep();
    }
}

static Table* TableOf(HWND h) {
    if (!h)
        return nullptr;
    return h == g_inventoryControls.inventories ? &g_tables.inventories
           : h == g_inventoryControls.items     ? &g_tables.items
           : h == g_inventoryControls.catalog   ? &g_tables.catalog
                                                : nullptr;
}

static void OnSelection(HWND h, const Table* t, const NMLISTVIEW* v) {
    bool is = v->uNewState & LVIS_SELECTED, was = v->uOldState & LVIS_SELECTED;
    if (!(v->uChanged & LVIF_STATE) || is == was)
        return;
    if (t == &g_tables.items)
        ShowAmount();
    if (t == &g_tables.inventories && is) {
        BusyGuard busy;
        ReloadStacks();
        SetStatus(L"");
    }
    if (t == &g_tables.inventories && !is)
        PostMessageW(h, WM_CHECK_SELECTION, 0, 0);
}

static LRESULT DrawRow(NMLVCUSTOMDRAW* d) {
    if (d->nmcd.dwDrawStage == CDDS_PREPAINT)
        return CDRF_NOTIFYITEMDRAW;
    if (d->nmcd.dwDrawStage == CDDS_ITEMPREPAINT) {
        d->clrText = C_TEXT;
        d->clrTextBk = d->nmcd.dwItemSpec % 2 ? C_ROW : C_CARD;
    }
    return CDRF_DODEFAULT;
}

static LRESULT OnNotify(HWND h, WPARAM wp, LPARAM lp) {
    const NMHDR* n = (NMHDR*)lp;
    if (Table* t = TableOf(n->hwndFrom)) {
        if (n->code == LVN_COLUMNCLICK) {
            SortBy(*t, ((NMLISTVIEW*)lp)->iSubItem);
            return 0;
        }
        if (n->code == LVN_ITEMCHANGED && !g_ui.fillingTable) {
            OnSelection(h, t, (NMLISTVIEW*)lp);
            return 0;
        }
        if (n->code == NM_CUSTOMDRAW)
            return DrawRow((NMLVCUSTOMDRAW*)lp);
    }
    return DefWindowProcW(h, WM_NOTIFY, wp, lp);
}

// Saves everything, restores the values of the game and closes the window.
static void CloseTrainer(HWND h) {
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
}

// SMTrainer.exe waits for the next game only if the player did not close the window.
static void TellClosed() {
    wchar_t name[64];
    swprintf(name, 64, CLOSED_EVENT, GetCurrentProcessId());
    if (win::Handle ev{OpenEventW(EVENT_MODIFY_STATE, FALSE, name)})
        SetEvent(ev.get());
}

// The window in the game continues where the waiting one stopped: time and whether it was minimized
static void StoreHandover(HWND h) {
    IniSet(L"Handover", std::to_wstring(GetTickCount()) + (IsIconic(h) ? L",1" : L",0"));
}

// Shows the window. After a handover it does not cover the game, which is just starting.
static void ShowFirst(HWND h) {
    DWORD at = 0;
    int minimized = 0;
    bool handover = HasGame() && swscanf(IniStr(L"Handover").c_str(), L"%lu,%d", &at, &minimized) == 2 &&
                    GetTickCount() - at < 60000;
    if (handover)
        IniSet(L"Handover", L"");
    if (!handover) {
        ShowWindow(h, SW_SHOW);
        SetForegroundWindow(h);
        return;
    }
    if (minimized) {
        ShowWindow(h, SW_SHOWMINNOACTIVE);
        return;
    }
    HWND front = GetForegroundWindow();
    SetWindowPos(h, front == g_app.loader->gameWnd ? front : HWND_TOP, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
}

static LRESULT CALLBACK TrainerProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_CREATE:
        OnCreate(h);
        return 0;
    case WM_SIZE:
        Layout();
        return 0;
    case WM_GETMINMAXINFO:
        LimitSize(h, (MINMAXINFO*)lp);
        return 0;
    case WM_DRAWITEM:
        DrawButton((DRAWITEMSTRUCT*)lp);
        return TRUE;
    case WM_TIMER:
        OnTimer(h, wp);
        return 0;
    case WM_CHECK_SELECTION:  // a click below the last row removes the selection
        if (SelColl() < 0) {
            ReloadStacks();
            SetStatus(L"");
        }
        return 0;
    case WM_NOTIFY:
        return OnNotify(h, wp, lp);
    case WM_COMMAND:
        OnCommand(LOWORD(wp), HIWORD(wp));
        return 0;
    // Closing the window ends the trainer. The loader stays in the game; starting SMTrainer.exe again loads the trainer
    // anew.
    case WM_CLOSE:
        Log("Window closed");
        TellClosed();
        CloseTrainer(h);
        return 0;
    case WM_TRAINER_STOP:
        if (!HasGame())
            StoreHandover(h);
        CloseTrainer(h);
        return 0;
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

// Modern look for the windows of this thread, as long as it exists
class ModernLook {
public:
    ModernLook() {
        wchar_t self[MAX_PATH] = L"";
        GetModuleFileNameW(g_app.instance, self, MAX_PATH);
        ACTCTXW ac{};
        ac.cbSize = sizeof(ac);
        ac.dwFlags = ACTCTX_FLAG_HMODULE_VALID | ACTCTX_FLAG_RESOURCE_NAME_VALID;
        ac.hModule = g_app.instance;
        ac.lpSource = self;
        ac.lpResourceName = MAKEINTRESOURCEW(2);
        context = CreateActCtxW(&ac);
        if (context != INVALID_HANDLE_VALUE)
            ActivateActCtx(context, &cookie);
        else
            Log("Modern look not available (%lu)", GetLastError());
    }

    ~ModernLook() {
        if (context == INVALID_HANDLE_VALUE)
            return;
        DeactivateActCtx(0, cookie);
        ReleaseActCtx(context);
    }

    ModernLook(const ModernLook&) = delete;
    ModernLook& operator=(const ModernLook&) = delete;

private:
    HANDLE context;
    ULONG_PTR cookie = 0;
};

template <class F>
static void LoadFunction(HMODULE dll, const char* name, F& target) {
    target = (F)(void*)GetProcAddress(dll, name);
}

static void LoadCommonControls() {
    HMODULE cc = LoadLibraryW(L"comctl32.dll"), ux = LoadLibraryW(L"uxtheme.dll");
    BOOL(WINAPI * init)(const INITCOMMONCONTROLSEX*);
    LoadFunction(cc, "InitCommonControlsEx", init);
    LoadFunction(cc, "SetWindowSubclass", g_comctl.setSubclass);
    LoadFunction(cc, "RemoveWindowSubclass", g_comctl.removeSubclass);
    LoadFunction(cc, "DefSubclassProc", g_comctl.defSubclassProc);
    if (ux)
        LoadFunction(ux, "SetWindowTheme", g_comctl.setTheme);
    INITCOMMONCONTROLSEX ic{sizeof(ic), ICC_LISTVIEW_CLASSES | ICC_STANDARD_CLASSES};
    if (init)
        init(&ic);
}

static void RegisterWindowClass(const wchar_t* name, WNDPROC proc, HBRUSH background) {
    WNDCLASSW wc{};
    wc.lpfnWndProc = proc;
    wc.hInstance = g_app.instance;
    wc.lpszClassName = name;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.hbrBackground = background;
    RegisterClassW(&wc);
}

// Size and position from the last time, never larger than the screen, and all of it visible
static RECT WindowPlace() {
    int &x = g_app.loader->winX, &y = g_app.loader->winY;
    int w = std::max(IniInt(L"WindowW", S(1360)), S(MIN_WIDTH));
    int ht = std::max(IniInt(L"WindowH", S(1050)), S(MIN_HEIGHT));
    if (!IniStr(L"WindowX").empty()) {  // last position, unless that screen is gone
        int lastX = IniInt(L"WindowX", 80), lastY = IniInt(L"WindowY", 80);
        RECT bar{lastX, lastY, lastX + w, lastY + 40};
        if (MonitorFromRect(&bar, MONITOR_DEFAULTTONULL)) {
            x = lastX;
            y = lastY;
        }
    }
    RECT at{x, y, x + w, y + ht};
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    if (GetMonitorInfoW(MonitorFromRect(&at, MONITOR_DEFAULTTONEAREST), &mi)) {
        RECT& a = mi.rcWork;
        w = std::min(w, (int)(a.right - a.left));
        ht = std::min(ht, (int)(a.bottom - a.top));
        x = std::max((int)a.left, std::min(x, (int)a.right - w));
        y = std::max((int)a.top, std::min(y, (int)a.bottom - ht));
    }
    return {x, y, x + w, y + ht};
}

DWORD WINAPI UiThread(LPVOID ready) {
    ModernLook look;
    LoadCommonControls();
    CreateTheme();
    RegisterWindowClass(WINDOW_CLASS, TrainerProc, g_theme.backgroundBrush);
    RegisterWindowClass(PANEL_CLASS, PanelProc, nullptr);
    RECT r = WindowPlace();
    HWND wnd =
        CreateWindowExW(0, WINDOW_CLASS, L"Survival Machine Trainer", WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, r.left,
                        r.top, r.right - r.left, r.bottom - r.top, nullptr, nullptr, g_app.instance, nullptr);
    ShowFirst(wnd);
    SetEvent((HANDLE)ready);
    MSG m;
    while (GetMessageW(&m, nullptr, 0, 0) > 0) {
        if (!IsDialogMessageW(wnd, &m)) {
            TranslateMessage(&m);
            DispatchMessageW(&m);
        }
    }
    UnregisterClassW(WINDOW_CLASS, g_app.instance);
    UnregisterClassW(PANEL_CLASS, g_app.instance);
    DeleteTheme();
    return 0;
}
