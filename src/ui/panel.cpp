#include "ui/panel.h"

#include <windows.h>

#include <algorithm>

#include "ui/controls.h"
#include "ui/drawing.h"
#include "ui/layout.h"
#include "ui/theme.h"

LRESULT CALLBACK PanelProc(HWND h, UINT m, WPARAM wp, LPARAM lp) {
    switch (m) {
    case WM_COMMAND:
    case WM_NOTIFY:
    case WM_DRAWITEM:
        return SendMessageW(g_window.main, m, wp, lp);
    case WM_CTLCOLORSTATIC:
    case WM_CTLCOLORBTN: {
        HWND c = (HWND)lp;
        if (c == g_window.notice) {
            SetBkColor((HDC)wp, C_NOTICE);
            SetTextColor((HDC)wp, C_TEXT);
            return (LRESULT)g_theme.noticeBrush;
        }
        bool bg = g_controlGroups.onBackground.count(c) > 0;
        SetBkColor((HDC)wp, bg ? C_BG : C_CARD);
        SetTextColor((HDC)wp, g_controlGroups.muted.count(c) ? C_MUTED : C_TEXT);
        return (LRESULT)(bg ? g_theme.backgroundBrush : g_theme.cardBrush);
    }
    case WM_ERASEBKGND:
        return 1;
    case WM_PRINTCLIENT:
        PaintPanel(h, (HDC)wp);
        return 0;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(h, &ps);
        RECT r;
        GetClientRect(h, &r);
        HDC mem = CreateCompatibleDC(dc);
        HBITMAP bmp = CreateCompatibleBitmap(dc, std::max(1L, r.right), std::max(1L, r.bottom));
        HGDIOBJ ob = SelectObject(mem, bmp);
        PaintPanel(h, mem);
        BitBlt(dc, 0, 0, r.right, r.bottom, mem, 0, 0, SRCCOPY);
        SelectObject(mem, ob);
        DeleteObject(bmp);
        DeleteDC(mem);
        EndPaint(h, &ps);
        return 0;
    }
    case WM_VSCROLL: {
        SCROLLINFO si{};
        si.cbSize = sizeof(si);
        si.fMask = SIF_ALL;
        GetScrollInfo(h, SB_VERT, &si);
        int p = g_layout.scroll;
        switch (LOWORD(wp)) {
        case SB_LINEUP:
            p -= S(40);
            break;
        case SB_LINEDOWN:
            p += S(40);
            break;
        case SB_PAGEUP:
            p -= (int)si.nPage;
            break;
        case SB_PAGEDOWN:
            p += (int)si.nPage;
            break;
        case SB_THUMBTRACK:
        case SB_THUMBPOSITION:
            p = si.nTrackPos;
            break;
        case SB_TOP:
            p = 0;
            break;
        case SB_BOTTOM:
            p = si.nMax;
            break;
        }
        Scroll(p);
        return 0;
    }
    case WM_MOUSEWHEEL:
        if (h == g_window.content) {
            Scroll(g_layout.scroll - GET_WHEEL_DELTA_WPARAM(wp) * S(60) / WHEEL_DELTA);
            return 0;
        }
        break;
    }
    return DefWindowProcW(h, m, wp, lp);
}
