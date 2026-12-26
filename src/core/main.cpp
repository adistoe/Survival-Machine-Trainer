// SMTrainerCore.dll - the trainer window. Runs inside the game; the loader attaches and detaches it.
// Until the game is there, SMTrainer.exe shows the same window.
// All access to game objects runs on the main thread of the game, see RunOnMain().
#include <windows.h>

#include <cstdio>
#include <cwchar>

#include "core/app.h"
#include "core/settings.h"
#include "game/zombies.h"
#include "loader/loader_api.h"
#include "ui/connection.h"
#include "ui/controls.h"
#include "ui/language.h"
#include "ui/window.h"
#include "unity/il2cpp_api.h"
#include "unity/scene.h"
#include "win/handles.h"

static HANDLE g_uiThread;

static bool ConnectToGame() {
    HMODULE ga = GetModuleHandleW(L"GameAssembly.dll");
    char missing[1024];
    if (!ga || !il2cpp_load_api(ga, missing, sizeof(missing))) {
        Log("Missing exports: %s", ga ? missing : "GameAssembly.dll");
        MessageBoxW(nullptr, L"This game version is not supported (see SMTrainer.log).", L"SM Trainer",
                    MB_ICONERROR | MB_TOPMOST);
        return false;
    }
    LoadOptionalIl2Cpp(ga);
    return true;
}

extern "C" __declspec(dllexport) bool CoreStart(LoaderApi* api) {
    if (!api || api->version != SMTRAINER_LOADER_API_VERSION)
        return false;
    g_app.loader = api;
    swprintf(g_app.logPath, MAX_PATH, L"%lsSMTrainer.log", api->dir);
    Log("Editor %ls started%s", VERSION, HasGame() ? "" : ", waiting for the game");
    FindSettings(api->dir);
    RestoreUiLanguage();
    if (HasGame() && !ConnectToGame())
        return false;
    win::Handle ready(CreateEventW(nullptr, TRUE, FALSE, nullptr));
    g_uiThread = CreateThread(nullptr, 0, UiThread, ready.get(), 0, nullptr);
    WaitForSingleObject(ready.get(), 10000);
    return g_uiThread != nullptr;
}

extern "C" __declspec(dllexport) bool CoreStop() {
    if (!g_uiThread)
        return true;
    PostMessageW(g_window.main, WM_TRAINER_STOP, 0, 0);
    if (WaitForSingleObject(g_uiThread, 30000) != WAIT_OBJECT_0) {
        Log("Editor not responding, old version stays in memory");
        return false;
    }
    CloseHandle(g_uiThread);
    g_uiThread = nullptr;
    Log("Editor unloaded");
    return true;
}

BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        g_app.instance = inst;
        DisableThreadLibraryCalls(inst);
    }
    return TRUE;
}
