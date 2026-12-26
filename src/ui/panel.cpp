#include "ui/panel.h"

#include <windows.h>

#include <algorithm>

#include "ui/controls.h"
#include "ui/drawing.h"
#include "ui/layout.h"
#include "ui/theme.h"
#include "win/gdi.h"

// Colors of texts, check boxes and the notice
static LRESULT ControlColor(HWND control, HDC dc) {
    if (control == g_window.notice) {
        SetBkColor(dc, C_NOTICE);
        SetTextColor(dc, C_TEXT);
        return (LRESULT)g_theme.noticeBrush;
    }
    bool background = g_controlGroups.onBackground.count(control) > 0;
    SetBkColor(dc, background ? C_BG : C_CARD);
    SetTextColor(dc, g_controlGroups.muted.count(control) ? C_MUTED : C_TEXT);
    return (LRESULT)(background ? g_theme.backgroundBrush : g_theme.cardBrush);
}

// Paints into a bitmap first, so that nothing flickers.
static void OnPaint(HWND h) {
    PAINTSTRUCT ps;
    HDC dc = BeginPaint(h, &ps);
    RECT r;
    GetClientRect(h, &r);
    {
        win::MemoryDc mem(CreateCompatibleDC(dc));
        win::Bitmap bmp(CreateCompatibleBitmap(dc, std::max(1L, r.right), std::max(1L, r.bottom)));
        win::Selected bitmap(mem.get(), bmp.get());
        PaintPanel(h, mem.get());
        BitBlt(dc, 0, 0, r.right, r.bottom, mem.get(), 0, 0, SRCCOPY);
    }
    EndPaint(h, &ps);
}

// New position after an action of the scroll bar
static int ScrollTarget(HWND h, int action) {
    SCROLLINFO si{};
    si.cbSize = sizeof(si);
    si.fMask = SIF_ALL;
    GetScrollInfo(h, SB_VERT, &si);
    switch (action) {
    case SB_LINEUP:
        return g_layout.scroll - S(40);
    case SB_LINEDOWN:
        return g_layout.scroll + S(40);
    case SB_PAGEUP:
        return g_layout.scroll - (int)si.nPage;
    case SB_PAGEDOWN:
        return g_layout.scroll + (int)si.nPage;
    case SB_THUMBTRACK:
    case SB_THUMBPOSITION:
        return si.nTrackPos;
    case SB_TOP:
        return 0;
    case SB_BOTTOM:
        return si.nMax;
    }
    return g_layout.scroll;
}

LRESULT CALLBACK PanelProc(HWND h, UINT m, WPARAM wp, LPARAM lp) {
    switch (m) {
    case WM_COMMAND:
    case WM_NOTIFY:
    case WM_DRAWITEM:
        return SendMessageW(g_window.main, m, wp, lp);
    case WM_CTLCOLORSTATIC:
    case WM_CTLCOLORBTN:
        return ControlColor((HWND)lp, (HDC)wp);
    case WM_ERASEBKGND:
        return 1;
    case WM_PRINTCLIENT:
        PaintPanel(h, (HDC)wp);
        return 0;
    case WM_PAINT:
        OnPaint(h);
        return 0;
    case WM_VSCROLL:
        Scroll(ScrollTarget(h, LOWORD(wp)));
        return 0;
    case WM_MOUSEWHEEL:
        if (h == g_window.content) {
            Scroll(g_layout.scroll - GET_WHEEL_DELTA_WPARAM(wp) * S(60) / WHEEL_DELTA);
            return 0;
        }
        break;
    }
    return DefWindowProcW(h, m, wp, lp);
}
