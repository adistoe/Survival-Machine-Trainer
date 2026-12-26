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

HWND g_wnd, g_content, g_bar, hColls, hCollSearch, hItems, hAmount, hSearch, hDefs, hAddAmount, hStatus, hLang,
    hSection[2];

HWND hTitle, hSub, hNames, hCollsTitle, hItemsTitle, hItemsOf, hDefsTitle, hAmountLabel, hAddLabel, hMachineHead,
    hMachineHint, hZombieHead, hZombieHint, hTeleport, hBlueprints, hSpawnLabel, hSpawnCount, hZombie[ZOMBIES],
    hTimeLabel, hMiddle, hNotice;

bool g_busy = false;
bool g_programmatic = false;
std::set<HWND> g_onBg, g_muted;
BOOL(WINAPI* pSetWindowSubclass)(HWND, SUBCLASSPROC, UINT_PTR, DWORD_PTR);
BOOL(WINAPI* pRemoveWindowSubclass)(HWND, SUBCLASSPROC, UINT_PTR);
LRESULT(WINAPI* pDefSubclassProc)(HWND, UINT, WPARAM, LPARAM);
HRESULT(WINAPI* pSetWindowTheme)(HWND, LPCWSTR, LPCWSTR);

void SetStatus(const std::wstring& s) {
    SetWindowTextW(hStatus, s.c_str());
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

std::vector<std::pair<HWND, const wchar_t*>> g_captions;

HWND MakeCtl(const wchar_t* cls, const wchar_t* text, DWORD style, int id, HFONT font, DWORD ex, HWND parent) {
    HWND c = CreateWindowExW(ex, cls, L"", WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | style, 0, 0, 10, 10,
                             parent ? parent : g_content, (HMENU)(INT_PTR)id, g_self, nullptr);
    if (*text)
        g_captions.push_back({c, text});
    SendMessageW(c, WM_SETFONT, (WPARAM)(font ? font : g_font), TRUE);
    return c;
}

HWND Label(const wchar_t* text, HFONT font, bool muted) {
    HWND h = MakeCtl(L"STATIC", text, SS_LEFT | SS_NOPREFIX | SS_ENDELLIPSIS, 0, font);
    if (muted)
        g_muted.insert(h);
    return h;
}

HWND Edit(int id, DWORD style) {
    return MakeCtl(L"EDIT", L"", style | ES_AUTOHSCROLL | WS_TABSTOP, id, nullptr, WS_EX_CLIENTEDGE);
}

HWND Button(const wchar_t* text, int id, HWND parent) {
    HWND h = MakeCtl(L"BUTTON", text, BS_OWNERDRAW | WS_TABSTOP, id, nullptr, 0, parent);
    pSetWindowSubclass(h, ButtonProc, 1, 0);
    return h;
}
