// SMTrainerLoader.dll - stays in the game permanently and loads the actual editor
// (SMTrainerCore.dll) from a copy. This allows replacing the editor while the game
// is running ("Reload" button or starting SMTrainer.exe again).
#include <windows.h>
#include <cstdio>
#include "loader/loader_api.h"

static HMODULE g_self;
static LoaderApi g_api;
static WNDPROC g_origProc;
static HANDLE g_reloadEvent;
static HMODULE g_core;
static wchar_t g_corePath[MAX_PATH];
static const UINT WM_TRAINER_RUN = WM_APP + 0x3A2;

// ---------------------------------------------------------------- Main-thread calls
// State: 0 = pending, 1 = running, 2 = cancelled, 3 = done
struct MainRequest {
    void (*fn)(void*);
    void* ctx;
    volatile LONG state;
    HANDLE done;
};

static LRESULT CALLBACK GameWndHook(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_TRAINER_RUN && wp == 0x534D) {
        MainRequest* r = (MainRequest*)lp;
        if (InterlockedCompareExchange(&r->state, 1, 0) == 0) {
            r->fn(r->ctx);
            InterlockedExchange(&r->state, 3);
            SetEvent(r->done);
        } else {
            // Caller gave up; we clean up.
            CloseHandle(r->done);
            delete r;
        }
        return 1;
    }
    return CallWindowProcW(g_origProc, h, msg, wp, lp);
}

static bool RunOnMain(void (*fn)(void*), void* ctx, uint32_t timeoutMs) {
    MainRequest* r = new MainRequest{fn, ctx, 0, CreateEventW(nullptr, TRUE, FALSE, nullptr)};
    if (!PostMessageW(g_api.gameWnd, WM_TRAINER_RUN, 0x534D, (LPARAM)r)) {
        CloseHandle(r->done);
        delete r;
        return false;
    }
    if (WaitForSingleObject(r->done, timeoutMs) != WAIT_OBJECT_0) {
        if (InterlockedCompareExchange(&r->state, 2, 0) == 0)
            return false;                        // the hook frees r
        WaitForSingleObject(r->done, INFINITE);  // currently running: wait for it
    }
    CloseHandle(r->done);
    delete r;
    return true;
}

static void RequestReload() {
    SetEvent(g_reloadEvent);
}

// ---------------------------------------------------------------- Loading/unloading the editor
static void UnloadCore() {
    if (!g_core)
        return;
    auto stop = (CoreStop_t)GetProcAddress(g_core, "CoreStop");
    // If it does not stop, the old version stays in memory instead of risking a crash
    if (stop && stop()) {
        FreeLibrary(g_core);
        DeleteFileW(g_corePath);
    }
    g_core = nullptr;
}

static void LoadCore() {
    wchar_t src[MAX_PATH];
    swprintf(src, MAX_PATH, L"%lsSMTrainerCore.dll", g_api.dir);
    wchar_t tmpDir[MAX_PATH];
    GetTempPathW(MAX_PATH, tmpDir);
    wcscat(tmpDir, L"SMTrainer");
    CreateDirectoryW(tmpDir, nullptr);
    swprintf(g_corePath, MAX_PATH, L"%ls\\core_%lu_%lu.dll", tmpDir, GetCurrentProcessId(), GetTickCount());
    if (!CopyFileW(src, g_corePath, FALSE)) {
        MessageBoxW(nullptr,
                    L"SMTrainerCore.dll was not found or is locked.\nIt must be in the same folder as SMTrainer.exe.",
                    L"SM Trainer", MB_ICONERROR | MB_TOPMOST);
        return;
    }
    g_core = LoadLibraryW(g_corePath);
    auto start = g_core ? (CoreStart_t)GetProcAddress(g_core, "CoreStart") : nullptr;
    if (!start || !start(&g_api)) {
        if (g_core) {
            FreeLibrary(g_core);
            g_core = nullptr;
        }
        DeleteFileW(g_corePath);
        MessageBoxW(nullptr, L"The editor could not be started (antivirus? Details may be in SMTrainer.log).",
                    L"SM Trainer", MB_ICONERROR | MB_TOPMOST);
    }
}

static BOOL CALLBACK FindGameWnd(HWND h, LPARAM lp) {
    DWORD pid = 0;
    GetWindowThreadProcessId(h, &pid);
    if (pid != GetCurrentProcessId())
        return TRUE;
    wchar_t cls[64];
    GetClassNameW(h, cls, 64);
    if (wcscmp(cls, L"UnityWndClass") == 0) {
        *(HWND*)lp = h;
        return FALSE;
    }
    return TRUE;
}

static DWORD WINAPI LoaderThread(LPVOID) {
    HMODULE ga = nullptr;
    for (int i = 0; i < 600 && !(ga = GetModuleHandleW(L"GameAssembly.dll")); i++)
        Sleep(100);
    for (int i = 0; i < 600 && !g_api.gameWnd; i++) {
        EnumWindows(FindGameWnd, (LPARAM)&g_api.gameWnd);
        if (!g_api.gameWnd)
            Sleep(100);
    }
    if (!ga || !g_api.gameWnd) {
        MessageBoxW(nullptr, L"Survival Machine was not detected (GameAssembly.dll or game window missing).",
                    L"SM Trainer", MB_ICONERROR | MB_TOPMOST);
        return 0;
    }
    g_origProc = (WNDPROC)SetWindowLongPtrW(g_api.gameWnd, GWLP_WNDPROC, (LONG_PTR)GameWndHook);
    LoadCore();
    for (;;) {
        WaitForSingleObject(g_reloadEvent, INFINITE);
        UnloadCore();
        LoadCore();
    }
}

BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        g_self = inst;
        DisableThreadLibraryCalls(inst);
        g_api.version = SMTRAINER_LOADER_API_VERSION;
        g_api.RunOnMain = RunOnMain;
        g_api.RequestReload = RequestReload;
        g_api.winX = 80;
        g_api.winY = 80;
        GetModuleFileNameW(inst, g_api.dir, MAX_PATH);
        wchar_t* slash = wcsrchr(g_api.dir, L'\\');
        if (slash)
            slash[1] = 0;
        wchar_t name[64];
        swprintf(name, 64, L"Local\\SMTrainerReload_%lu", GetCurrentProcessId());
        g_reloadEvent = CreateEventW(nullptr, FALSE, FALSE, name);  // auto-reset
        CreateThread(nullptr, 0, LoaderThread, nullptr, 0, nullptr);
    }
    return TRUE;
}
