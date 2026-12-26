// SMTrainerCore.dll - the trainer window. Runs inside the game; the loader attaches and detaches it.
// All access to game objects runs on the main thread of the game, see RunOnMain().
#include <windows.h>

#include <cstdio>
#include <cwchar>

#include "core/app.h"
#include "core/settings.h"
#include "game/zombies.h"
#include "loader/loader_api.h"
#include "ui/controls.h"
#include "ui/window.h"
#include "unity/il2cpp_api.h"
#include "unity/scene.h"

static HANDLE g_uiThread;
static DWORD g_uiThreadId;

extern "C" __declspec(dllexport) bool CoreStart(LoaderApi* api) {
    if (!api || api->version != SMTRAINER_LOADER_API_VERSION)
        return false;
    g_api = api;
    swprintf(g_logPath, MAX_PATH, L"%lsSMTrainer.log", api->dir);
    Log("Editor %ls started", VERSION);
    FindSettings(api->dir);
    HMODULE ga = GetModuleHandleW(L"GameAssembly.dll");
    char missing[1024];
    if (!ga || !il2cpp_load_api(ga, missing, sizeof(missing))) {
        Log("Missing exports: %s", ga ? missing : "GameAssembly.dll");
        MessageBoxW(nullptr, L"This game version is not supported (see SMTrainer.log).", L"SM Trainer",
                    MB_ICONERROR | MB_TOPMOST);
        return false;
    }
    pHandleNew = (decltype(pHandleNew))(void*)GetProcAddress(ga, "il2cpp_gchandle_new");
    pFieldSet = (decltype(pFieldSet))(void*)GetProcAddress(ga, "il2cpp_field_set_value_object");
    pHandleFree = (decltype(pHandleFree))(void*)GetProcAddress(ga, "il2cpp_gchandle_free");
    HANDLE ready = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    g_uiThread = CreateThread(nullptr, 0, UiThread, ready, 0, &g_uiThreadId);
    WaitForSingleObject(ready, 10000);
    CloseHandle(ready);
    return g_uiThread != nullptr;
}

extern "C" __declspec(dllexport) bool CoreStop() {
    if (!g_uiThread)
        return true;
    PostMessageW(g_wnd, WM_TRAINER_STOP, 0, 0);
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
        g_self = inst;
        DisableThreadLibraryCalls(inst);
    }
    return TRUE;
}
