// The controls of the window and helpers to create them.
#pragma once
#include <windows.h>
#include <commctrl.h>

#include <set>
#include <string>
#include <utility>
#include <vector>

#include "game/zombies.h"

enum {
    ID_COLLS = 100,
    ID_ITEMS,
    ID_REFRESH,
    ID_AMOUNT,
    ID_SETAMOUNT,
    ID_DELETE,
    ID_SEARCH,
    ID_DEFS,
    ID_ADDAMOUNT,
    ID_ADD,
    ID_COLLSEARCH,
    ID_DIAG,
    ID_RELOAD,
    ID_FIND,
    ID_REPAIR,
    ID_REPAIRALL,
    ID_LANG,
    ID_MACHINE,
    ID_KILLALL,
    ID_TELEPORT,
    ID_BLUEPRINTS,
    ID_RESET,
    ID_MIDDLE,
    ID_DAY,
    ID_DUSK,
    ID_NIGHT,
    ID_SPAWN,
    ID_SPAWNCOUNT,
    ID_ZOMBIE,
    ID_SECTION = ID_ZOMBIE + 20,
    ID_OPTION = ID_SECTION + 10
};

extern HWND g_wnd, g_content, g_bar, hColls, hCollSearch, hItems, hAmount, hSearch, hDefs, hAddAmount, hStatus, hLang,
    hSection[2];

extern HWND hTitle, hSub, hNames, hCollsTitle, hItemsTitle, hItemsOf, hDefsTitle, hAmountLabel, hAddLabel, hMachineHead,
    hMachineHint, hZombieHead, hZombieHint, hTeleport, hBlueprints, hSpawnLabel, hSpawnCount, hZombie[ZOMBIES],
    hTimeLabel, hMiddle, hNotice;

extern bool g_busy;                     // a user action (or its message box) is in progress
extern bool g_programmatic;             // a table is being refilled by code, ignore selection events
extern std::set<HWND> g_onBg, g_muted;  // controls on the window background / texts in grey
extern BOOL(WINAPI* pSetWindowSubclass)(HWND, SUBCLASSPROC, UINT_PTR, DWORD_PTR);
extern BOOL(WINAPI* pRemoveWindowSubclass)(HWND, SUBCLASSPROC, UINT_PTR);
extern LRESULT(WINAPI* pDefSubclassProc)(HWND, UINT, WPARAM, LPARAM);
extern HRESULT(WINAPI* pSetWindowTheme)(HWND, LPCWSTR, LPCWSTR);

void SetStatus(const std::wstring& s);
std::wstring SearchText(HWND edit);
int ReadInt(HWND edit, bool& ok);

// Controls with a translatable caption (English source text) for switching the UI language.
extern std::vector<std::pair<HWND, const wchar_t*>> g_captions;

HWND MakeCtl(const wchar_t* cls, const wchar_t* text, DWORD style, int id = 0, HFONT font = nullptr, DWORD ex = 0,
             HWND parent = nullptr);

HWND Label(const wchar_t* text, HFONT font = nullptr, bool muted = false);
HWND Edit(int id, DWORD style);
HWND Button(const wchar_t* text, int id, HWND parent = nullptr);

struct BusyGuard {
    bool prev;

    BusyGuard() : prev(g_busy) { g_busy = true; }

    ~BusyGuard() { g_busy = prev; }
};
