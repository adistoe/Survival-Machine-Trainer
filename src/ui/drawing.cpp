#include "ui/drawing.h"

#include <windows.h>

#include <functional>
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

static void FillShape(HDC dc, COLORREF fill, COLORREF border, const std::function<void()>& draw) {
    HBRUSH brush = CreateSolidBrush(fill);
    HPEN pen = CreatePen(PS_SOLID, 1, border);
    HGDIOBJ oldBrush = SelectObject(dc, brush), oldPen = SelectObject(dc, pen);
    draw();
    SelectObject(dc, oldBrush);
    SelectObject(dc, oldPen);
    DeleteObject(brush);
    DeleteObject(pen);
}

static void DrawHighlight(HDC dc, const RECT& r, COLORREF color) {
    HBRUSH b = CreateSolidBrush(color);
    HGDIOBJ ob = SelectObject(dc, b), op = SelectObject(dc, GetStockObject(NULL_PEN));
    RoundRect(dc, r.left + S(4), r.top + S(4), r.right - S(4) + 1, r.bottom - S(4) + 1, S(10), S(10));
    SelectObject(dc, ob);
    SelectObject(dc, op);
    DeleteObject(b);
}

// Points down for an open section and to the right for a folded one.
static void DrawArrow(HDC dc, const RECT& r, bool open) {
    const int cx = r.left + S(26), cy = (r.top + r.bottom) / 2, a = S(5);
    const POINT down[] = {{cx - a, cy - a / 2}, {cx + a, cy - a / 2}, {cx, cy + a / 2 + 1}};
    const POINT right[] = {{cx - a / 2, cy - a}, {cx - a / 2, cy + a}, {cx + a / 2 + 1, cy}};
    FillShape(dc, C_MUTED, C_MUTED, [&] { Polygon(dc, open ? down : right, 3); });
}

static void DrawSectionTitle(HDC dc, const RECT& r, const wchar_t* text, int section, bool hot, bool down) {
    if (hot || down)
        DrawHighlight(dc, r, down ? C_DOWN : C_HOT);
    DrawArrow(dc, r, g_layout.open[section]);
    RECT t = r;
    t.left += S(44);
    SelectObject(dc, g_theme.sectionFont);
    SetTextColor(dc, C_TEXT);
    DrawTextW(dc, text, -1, &t, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    t.right -= S(20);
    SelectObject(dc, g_theme.font);
    SetTextColor(dc, C_MUTED);
    DrawTextW(dc, SectionSummary(section).c_str(), -1, &t, DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
}

static bool IsMainAction(int id) {
    return id == ID_SETAMOUNT || id == ID_ADD || id == ID_TELEPORT || id == ID_BLUEPRINTS || id == ID_SPAWN ||
           id == ID_MACHINE || id == ID_KILLALL;
}

struct ButtonColors {
    COLORREF fill, border, text;
};

static ButtonColors ColorsOf(bool main, bool off, bool hot, bool down) {
    if (off)
        return {C_BG, C_LINE, C_DISABLED};
    if (main) {
        COLORREF fill = down ? C_ACCENT_DOWN : hot ? C_ACCENT_HOT : C_ACCENT;
        return {fill, fill, RGB(255, 255, 255)};
    }
    return {down ? C_DOWN : hot ? C_HOT : C_CARD, hot ? RGB(140, 170, 205) : RGB(200, 205, 212), C_TEXT};
}

static void DrawPushButton(HDC dc, const RECT& r, const wchar_t* text, bool bold, const ButtonColors& colors) {
    FillShape(dc, colors.fill, colors.border, [&] { RoundRect(dc, r.left, r.top, r.right, r.bottom, S(12), S(12)); });
    SelectObject(dc, bold ? g_theme.boldFont : g_theme.font);
    SetTextColor(dc, colors.text);
    RECT t = r;
    InflateRect(&t, -S(6), 0);
    DrawTextW(dc, text, -1, &t, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
}

void DrawButton(DRAWITEMSTRUCT* d) {
    const int id = (int)d->CtlID;
    const HDC dc = d->hDC;
    const RECT r = d->rcItem;
    const bool down = d->itemState & ODS_SELECTED, off = d->itemState & ODS_DISABLED;
    const bool hot = g_window.hot == d->hwndItem;
    wchar_t text[128] = L"";
    GetWindowTextW(d->hwndItem, text, 128);
    FillRect(dc, &r, g_controlGroups.onBackground.count(d->hwndItem) ? g_theme.backgroundBrush : g_theme.cardBrush);
    SetBkMode(dc, TRANSPARENT);
    if (id >= ID_SECTION && id < ID_SECTION + SECTIONS) {
        DrawSectionTitle(dc, r, text, id - ID_SECTION, hot, down);
    } else {
        const bool main = !off && IsMainAction(id);
        DrawPushButton(dc, r, text, main, ColorsOf(main, off, hot, down));
    }
    if ((d->itemState & ODS_FOCUS) && !(d->itemState & ODS_NOFOCUSRECT)) {
        RECT f = r;
        InflateRect(&f, -S(4), -S(4));
        DrawFocusRect(dc, &f);
    }
}
