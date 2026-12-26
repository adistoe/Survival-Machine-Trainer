#include "ui/controls.h"

#include <windows.h>
#include <commctrl.h>

#include <cstdlib>
#include <cwchar>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "core/app.h"
#include "core/text.h"
#include "game/zombies.h"
#include "ui/drawing.h"
#include "ui/theme.h"

WindowControls g_window;
InventoryControls g_inventoryControls;
PlayerControls g_playerControls;
WorldControls g_worldControls;
ControlGroups g_controlGroups;
CommonControls g_comctl;
UiState g_ui;

void SetStatus(const std::wstring& s) {
    SetWindowTextW(g_window.status, s.c_str());
}

std::wstring SearchText(HWND edit) {
    wchar_t q[128];
    GetWindowTextW(edit, q, 128);
    return Lower(q);
}

int ReadInt(HWND edit, bool& ok) {
    wchar_t b[32];
    GetWindowTextW(edit, b, 32);
    wchar_t* end = nullptr;
    long v = wcstol(b, &end, 10);
    ok = end != b && *end == 0 && v >= 0 && v <= 1000000;
    return (int)v;
}

HWND MakeCtl(const wchar_t* cls, const wchar_t* text, DWORD style, int id, HFONT font, DWORD ex, HWND parent) {
    HWND c = CreateWindowExW(ex, cls, L"", WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | style, 0, 0, 10, 10,
                             parent ? parent : g_window.content, (HMENU)(INT_PTR)id, g_app.instance, nullptr);
    if (*text)
        g_controlGroups.translated.push_back({c, text});
    SendMessageW(c, WM_SETFONT, (WPARAM)(font ? font : g_theme.font), TRUE);
    return c;
}

HWND Label(const wchar_t* text, HFONT font, bool muted) {
    HWND h = MakeCtl(L"STATIC", text, SS_LEFT | SS_NOPREFIX | SS_ENDELLIPSIS, 0, font);
    if (muted)
        g_controlGroups.muted.insert(h);
    return h;
}

HWND Edit(int id, DWORD style) {
    return MakeCtl(L"EDIT", L"", style | ES_AUTOHSCROLL | WS_TABSTOP, id, nullptr, WS_EX_CLIENTEDGE);
}

HWND Button(const wchar_t* text, int id, HWND parent) {
    HWND h = MakeCtl(L"BUTTON", text, BS_OWNERDRAW | WS_TABSTOP, id, nullptr, 0, parent);
    g_comctl.setSubclass(h, ButtonProc, 1, 0);
    return h;
}
