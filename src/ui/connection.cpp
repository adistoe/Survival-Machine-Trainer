#include "ui/connection.h"

#include <windows.h>

#include <optional>
#include <string>

#include "core/app.h"
#include "core/text.h"
#include "game/inventories.h"
#include "game/options.h"
#include "game/player.h"
#include "lang/lang.h"
#include "ui/actions.h"
#include "ui/controls.h"
#include "ui/host.h"
#include "ui/inventory_tables.h"
#include "ui/refresh.h"

static const DWORD SETTLE_MS = 5000;  // the game sets up the player and the inventories first
static const DWORD ERROR_MS = 30000;  // errors while the game starts are normal
static const int MISSES = 2;          // the player can be missing for a moment

static Link g_link = Link::NO_GAME;
static std::string g_error;     // why no save was found, empty in the main menu
static DWORD g_errorSince;      // 0 = no error
static DWORD g_loadedSince;     // 0 = no save loaded
static int g_misses;            // checks in a row without a save
static std::wstring g_waiting;  // the last status text

bool HasGame() {
    return g_app.loader && g_app.loader->RunOnMain != nullptr;
}

bool Ready() {
    return g_link == Link::READY;
}

static void Enable(int id, bool on) {
    HWND h = GetDlgItem(g_window.content, id);
    if (!on && h && GetFocus() == h)
        SetFocus(g_window.main);  // a disabled button would keep the keyboard
    EnableWindow(h, on);
}

static void EnableControls() {
    for (int id : {ID_REFRESH, ID_SETAMOUNT, ID_DELETE, ID_REPAIR, ID_REPAIRALL, ID_ADD, ID_FIND, ID_MACHINE,
                   ID_KILLALL, ID_TELEPORT, ID_BLUEPRINTS, ID_SPAWN, ID_DAY, ID_DUSK, ID_NIGHT})
        Enable(id, Ready());
    for (int id : {ID_DIAG, ID_RELOAD})
        Enable(id, HasGame());
}

// Nothing of the last save stays in the window.
static void ForgetSave() {
    RunOnMain([] { MT_ExtrasOff(); }, 3000);
    StopSpawning();
    ForgetGuest();
    ForgetInventories();
    g_ui.findActive = false;
    FillColls();
    FillItems();
    FillDefs();
    ShowAmount();
}

void StartLink() {
    g_link = HasGame() ? Link::NO_SAVE : Link::NO_GAME;
    EnableControls();
}

void SetLink(Link link) {
    if (link == g_link)
        return;
    if (Ready())
        ForgetSave();
    g_link = link;
    g_errorSince = g_loadedSince = 0;
    g_misses = 0;
    g_waiting.clear();
    EnableControls();
}

static std::wstring WaitingText() {
    if (!HasGame())
        return T(L"Waiting for Survival Machine. Start the game and the trainer connects by itself.");
    if (g_loadedSince)
        return T(L"Save found, reading the inventories \u2026");
    if (g_errorSince && GetTickCount() - g_errorSince > ERROR_MS)
        return T(W(g_error).c_str());
    return T(L"Connected to the game. Load a save and the trainer continues by itself.");
}

static void ShowWaiting() {
    if (WaitingText() == g_waiting)
        return;
    g_waiting = WaitingText();
    SetStatus(g_waiting);
}

// Asks the game; empty if it does not answer.
static std::optional<bool> SaveIsLoaded() {
    bool loaded = false;
    std::string err;
    if (!RunOnMain([&] { loaded = MT_SaveLoaded(err); }, 500))
        return std::nullopt;  // the game is loading
    if (err.empty())
        g_errorSince = 0;
    else if (!g_errorSince || err != g_error) {
        g_errorSince = GetTickCount() | 1;
        Log("%s", err.c_str());
    }
    g_error = err;
    return loaded;
}

static void UseSave() {
    Log("Save loaded");
    SetLink(Link::READY);
    Refresh();
}

void LookForSave() {
    if (SaveIsLoaded().value_or(false))
        UseSave();
    else
        ShowWaiting();
}

void WaitForSave() {
    if (HasGame()) {
        const DWORD now = GetTickCount();
        if (!SaveIsLoaded().value_or(false))
            g_loadedSince = 0;
        else if (!g_loadedSince)
            g_loadedSince = now | 1;
        else if (now - g_loadedSince >= SETTLE_MS) {
            UseSave();
            return;
        }
    }
    ShowWaiting();
}

void CheckSave() {
    const std::optional<bool> loaded = SaveIsLoaded();
    if (!loaded)
        return;
    g_misses = *loaded ? 0 : g_misses + 1;
    if (g_misses < MISSES)
        return;
    Log("Save left");
    SetLink(Link::NO_SAVE);
    ShowWaiting();
}
