#include "ui/drawing.h"

#include <windows.h>

#include <string>

#include "game/options.h"
#include "lang/lang.h"
#include "ui/controls.h"
#include "ui/layout.h"
#include "ui/options.h"
#include "ui/theme.h"

void PaintPanel(HWND h, HDC dc) {
    RECT r;
    GetClientRect(h, &r);
    FillRect(dc, &r, h == g_window.bar ? g_theme.cardBrush : g_theme.backgroundBrush);
    HPEN line = CreatePen(PS_SOLID, 1, C_LINE);
    HGDIOBJ op = SelectObject(dc, line);
    if (h == g_window.bar) {
        MoveToEx(dc, 0, 0, nullptr);
        LineTo(dc, r.right, 0);
    } else {
        HGDIOBJ ob = SelectObject(dc, g_theme.cardBrush);
        for (auto& c : g_layout.cards) {
            SelectObject(dc, c.notice ? g_theme.noticeBrush : g_theme.cardBrush);
            RoundRect(dc, c.r.left, c.r.top, c.r.right, c.r.bottom, S(14), S(14));
            if (c.r.bottom - c.r.top <= c.head + 2)
                continue;
            MoveToEx(dc, c.r.left + 1, c.r.top + c.head, nullptr);
            LineTo(dc, c.r.right - 1, c.r.top + c.head);
            if (c.line) {
                MoveToEx(dc, c.line, c.r.top + c.head + S(18), nullptr);
                LineTo(dc, c.line, c.lineEnd);
            }
        }
        SelectObject(dc, ob);
    }
    SelectObject(dc, op);
    DeleteObject(line);
}

LRESULT CALLBACK ButtonProc(HWND h, UINT m, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR) {
    if (m == WM_MOUSEMOVE && g_window.hot != h) {
        g_window.hot = h;
        InvalidateRect(h, nullptr, FALSE);
        TRACKMOUSEEVENT t{};
        t.cbSize = sizeof(t);
        t.dwFlags = TME_LEAVE;
        t.hwndTrack = h;
        TrackMouseEvent(&t);
    }
    if (m == WM_MOUSELEAVE) {
        if (g_window.hot == h)
            g_window.hot = nullptr;
        InvalidateRect(h, nullptr, FALSE);
    }
    if (m == WM_ERASEBKGND)
        return 1;
    if (m == WM_NCDESTROY)
        g_comctl.removeSubclass(h, ButtonProc, id);
    return g_comctl.defSubclassProc(h, m, wp, lp);
}

static std::wstring SectionSummary(int k) {
    const Extras x = ActiveExtras();
    int n = 0;
    for (auto& o : g_options)
        n += o.section == k && x.On(o.id);
    std::wstring s = g_optionState.client ? T(L"Greyed out: only for the host") : L"";
    if (n)
        s += (s.empty() ? L"" : L" \u00B7 ") + std::to_wstring(n) + T(L" active");
    return s;
}

void DrawButton(DRAWITEMSTRUCT* d) {
    int id = (int)d->CtlID;
    HDC dc = d->hDC;
    RECT r = d->rcItem;
    bool down = d->itemState & ODS_SELECTED;
    bool hot = g_window.hot == d->hwndItem, off = d->itemState & ODS_DISABLED;
    wchar_t text[128] = L"";
    GetWindowTextW(d->hwndItem, text, 128);
    FillRect(dc, &r, g_controlGroups.onBackground.count(d->hwndItem) ? g_theme.backgroundBrush : g_theme.cardBrush);
    SetBkMode(dc, TRANSPARENT);
    if (id >= ID_SECTION && id < ID_SECTION + SECTIONS) {
        int k = id - ID_SECTION;
        if (hot || down) {
            HBRUSH b = CreateSolidBrush(down ? C_DOWN : C_HOT);
            HGDIOBJ ob = SelectObject(dc, b), op = SelectObject(dc, GetStockObject(NULL_PEN));
            RoundRect(dc, r.left + S(4), r.top + S(4), r.right - S(4) + 1, r.bottom - S(4) + 1, S(10), S(10));
            SelectObject(dc, ob);
            SelectObject(dc, op);
            DeleteObject(b);
        }
        int cx = r.left + S(26), cy = (r.top + r.bottom) / 2, a = S(5);
        POINT q[3];
        if (g_layout.open[k]) {
            q[0] = {cx - a, cy - a / 2};
            q[1] = {cx + a, cy - a / 2};
            q[2] = {cx, cy + a / 2 + 1};
        } else {
            q[0] = {cx - a / 2, cy - a};
            q[1] = {cx - a / 2, cy + a};
            q[2] = {cx + a / 2 + 1, cy};
        }
        HBRUSH b = CreateSolidBrush(C_MUTED);
        HPEN n = CreatePen(PS_SOLID, 1, C_MUTED);
        HGDIOBJ ob = SelectObject(dc, b), op = SelectObject(dc, n);
        Polygon(dc, q, 3);
        SelectObject(dc, ob);
        SelectObject(dc, op);
        DeleteObject(b);
        DeleteObject(n);
        RECT t = r;
        t.left += S(44);
        SelectObject(dc, g_theme.sectionFont);
        SetTextColor(dc, C_TEXT);
        DrawTextW(dc, text, -1, &t, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        t.right -= S(20);
        SelectObject(dc, g_theme.font);
        SetTextColor(dc, C_MUTED);
        DrawTextW(dc, SectionSummary(k).c_str(), -1, &t, DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    } else {
        bool on = !off && (id == ID_SETAMOUNT || id == ID_ADD || id == ID_TELEPORT || id == ID_BLUEPRINTS ||
                           id == ID_SPAWN || id == ID_MACHINE || id == ID_KILLALL);
        COLORREF fill = off  ? C_BG
                        : on ? (down  ? C_ACCENT_DOWN
                                : hot ? C_ACCENT_HOT
                                      : C_ACCENT)
                             : (down  ? C_DOWN
                                : hot ? C_HOT
                                      : C_CARD);
        HPEN pen = CreatePen(PS_SOLID, 1, off ? C_LINE : on ? fill : hot ? RGB(140, 170, 205) : RGB(200, 205, 212));
        HBRUSH br = CreateSolidBrush(fill);
        HGDIOBJ op = SelectObject(dc, pen), ob = SelectObject(dc, br);
        RoundRect(dc, r.left, r.top, r.right, r.bottom, S(12), S(12));
        SelectObject(dc, op);
        SelectObject(dc, ob);
        DeleteObject(pen);
        DeleteObject(br);
        SelectObject(dc, on ? g_theme.boldFont : g_theme.font);
        SetTextColor(dc, off ? C_DISABLED : on ? RGB(255, 255, 255) : C_TEXT);
        RECT t = r;
        InflateRect(&t, -S(6), 0);
        DrawTextW(dc, text, -1, &t, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
    }
    if ((d->itemState & ODS_FOCUS) && !(d->itemState & ODS_NOFOCUSRECT)) {
        RECT f = r;
        InflateRect(&f, -S(4), -S(4));
        DrawFocusRect(dc, &f);
    }
}
