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

// The window, its two panels and what does not belong to a section
struct WindowControls {
    HWND main = nullptr;
    HWND content = nullptr;  // scrolls if the window is too small
    HWND bar = nullptr;      // status bar at the bottom
    HWND title = nullptr;
    HWND version = nullptr;
    HWND languageLabel = nullptr;
    HWND language = nullptr;
    HWND notice = nullptr;  // shown to guests
    HWND sections[2] = {};  // title rows of the sections
    HWND status = nullptr;
    HWND hot = nullptr;  // button under the mouse
};

extern WindowControls g_window;

// The three tables: inventories, items of the selected one and all items that can be added
struct InventoryControls {
    HWND inventoriesTitle = nullptr;
    HWND inventorySearch = nullptr;
    HWND inventories = nullptr;
    HWND itemsTitle = nullptr;
    HWND itemsOf = nullptr;  // name of the selected inventory
    HWND items = nullptr;
    HWND amountLabel = nullptr;
    HWND amount = nullptr;
    HWND catalogTitle = nullptr;
    HWND catalogSearch = nullptr;
    HWND catalog = nullptr;
    HWND addAmountLabel = nullptr;
    HWND addAmount = nullptr;
};

extern InventoryControls g_inventoryControls;

// Section "Player and weapons", without its options
struct PlayerControls {
    HWND teleportHint = nullptr;
    HWND blueprintsHint = nullptr;
};

extern PlayerControls g_playerControls;

// Section "Machine, zombies and time", without its options
struct WorldControls {
    HWND machineTitle = nullptr;
    HWND machineHint = nullptr;
    HWND zombiesTitle = nullptr;
    HWND zombiesHint = nullptr;
    HWND spawnLabel = nullptr;
    HWND spawnCount = nullptr;
    HWND zombieTypes[ZOMBIES] = {};
    HWND timeLabel = nullptr;
    HWND middle = nullptr;  // check box "To the middle"
};

extern WorldControls g_worldControls;

// Controls that are treated alike
struct ControlGroups {
    std::set<HWND> onBackground;                              // controls on the window background
    std::set<HWND> muted;                                     // texts in grey
    std::vector<std::pair<HWND, const wchar_t*>> translated;  // their English texts, to switch the language
};

extern ControlGroups g_controlGroups;

// Functions of the common controls, version 6. setTheme can be missing.
struct CommonControls {
    BOOL(WINAPI* setSubclass)(HWND, SUBCLASSPROC, UINT_PTR, DWORD_PTR) = nullptr;
    BOOL(WINAPI* removeSubclass)(HWND, SUBCLASSPROC, UINT_PTR) = nullptr;
    LRESULT(WINAPI* defSubclassProc)(HWND, UINT, WPARAM, LPARAM) = nullptr;
    HRESULT(WINAPI* setTheme)(HWND, LPCWSTR, LPCWSTR) = nullptr;
};

extern CommonControls g_comctl;

struct UiState {
    bool busy = false;          // a user action (or its message box) is in progress
    bool fillingTable = false;  // a table is being refilled by code, ignore selection events
    bool findActive = false;    // inventory table restricted to the locations of an item
};

extern UiState g_ui;

void SetStatus(const std::wstring& s);
std::wstring SearchText(HWND edit);
int ReadInt(HWND edit, bool& ok);

HWND MakeCtl(const wchar_t* cls, const wchar_t* text, DWORD style, int id = 0, HFONT font = nullptr, DWORD ex = 0,
             HWND parent = nullptr);

HWND Label(const wchar_t* text, HFONT font = nullptr, bool muted = false);
HWND Edit(int id, DWORD style);
HWND Button(const wchar_t* text, int id, HWND parent = nullptr);

struct BusyGuard {
    bool prev;

    BusyGuard() : prev(g_ui.busy) { g_ui.busy = true; }

    ~BusyGuard() { g_ui.busy = prev; }
};
