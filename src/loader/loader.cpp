// SMTrainerLoader.dll - stays in the game permanently and loads the actual editor
// (SMTrainerCore.dll) from a copy. This allows replacing the editor while the game
// is running ("Reload" button or starting SMTrainer.exe again).
#include <windows.h>
#include <cstdio>
#include <memory>
#include "loader/loader_api.h"
#include "win/handles.h"

static const UINT WM_TRAINER_RUN = WM_APP + 0x3A2;

struct Loader {
    LoaderApi api = {};
    WNDPROC gameProc = nullptr;  // own window procedure of the game
    HANDLE reloadEvent = nullptr;
    HMODULE core = nullptr;
    wchar_t corePath[MAX_PATH] = {};  // copy of the DLL that is loaded
};

static Loader g_loader;

// ---------------------------------------------------------------- Main-thread calls
// State: 0 = pending, 1 = running, 2 = cancelled, 3 = done
struct MainRequest {
    void (*fn)(void*);
    void* ctx;
    volatile LONG state;
    win::Handle done;
};

static LRESULT CALLBACK GameWndHook(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_TRAINER_RUN && wp == 0x534D) {
        MainRequest* r = (MainRequest*)lp;
        if (InterlockedCompareExchange(&r->state, 1, 0) == 0) {
            r->fn(r->ctx);
            InterlockedExchange(&r->state, 3);
            SetEvent(r->done.get());
        } else {
            // Caller gave up; we clean up.
            std::unique_ptr<MainRequest> abandoned(r);
        }
        return 1;
    }
    return CallWindowProcW(g_loader.gameProc, h, msg, wp, lp);
}

static bool RunOnMain(void (*fn)(void*), void* ctx, uint32_t timeoutMs) {
    std::unique_ptr<MainRequest> r(
        new MainRequest{fn, ctx, 0, win::Handle(CreateEventW(nullptr, TRUE, FALSE, nullptr))});
    if (!r->done || !PostMessageW(g_loader.api.gameWnd, WM_TRAINER_RUN, 0x534D, (LPARAM)r.get()))
        return false;
    if (WaitForSingleObject(r->done.get(), timeoutMs) != WAIT_OBJECT_0) {
        if (InterlockedCompareExchange(&r->state, 2, 0) == 0) {
            (void)r.release();  // the hook frees it
            return false;
        }
        WaitForSingleObject(r->done.get(), INFINITE);  // currently running: wait for it
    }
    return true;
}

static void RequestReload() {
    SetEvent(g_loader.reloadEvent);
}

// ---------------------------------------------------------------- Loading/unloading the editor
static void UnloadCore() {
    if (!g_loader.core)
        return;
    auto stop = (CoreStop_t)GetProcAddress(g_loader.core, "CoreStop");
    // If it does not stop, the old version stays in memory instead of risking a crash
    if (stop && stop()) {
        win::Module(g_loader.core).reset();
        DeleteFileW(g_loader.corePath);
    }
    g_loader.core = nullptr;
}

static void LoadCore() {
    wchar_t src[MAX_PATH];
    swprintf(src, MAX_PATH, L"%lsSMTrainerCore.dll", g_loader.api.dir);
    wchar_t tmpDir[MAX_PATH];
    GetTempPathW(MAX_PATH, tmpDir);
    wcscat(tmpDir, L"SMTrainer");
    CreateDirectoryW(tmpDir, nullptr);
    swprintf(g_loader.corePath, MAX_PATH, L"%ls\\core_%lu_%lu.dll", tmpDir, GetCurrentProcessId(), GetTickCount());
    if (!CopyFileW(src, g_loader.corePath, FALSE)) {
        MessageBoxW(nullptr,
                    L"SMTrainerCore.dll was not found or is locked.\nIt must be in the same folder as SMTrainer.exe.",
                    L"SM Trainer", MB_ICONERROR | MB_TOPMOST);
        return;
    }
    win::Module core(LoadLibraryW(g_loader.corePath));
    auto start = core ? (CoreStart_t)GetProcAddress(core.get(), "CoreStart") : nullptr;
    if (!start || !start(&g_loader.api)) {
        core.reset();
        DeleteFileW(g_loader.corePath);
        MessageBoxW(nullptr, L"The editor could not be started (antivirus? Details may be in SMTrainer.log).",
                    L"SM Trainer", MB_ICONERROR | MB_TOPMOST);
        return;
    }
    g_loader.core = core.release();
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
    for (int i = 0; i < 600 && !g_loader.api.gameWnd; i++) {
        EnumWindows(FindGameWnd, (LPARAM)&g_loader.api.gameWnd);
        if (!g_loader.api.gameWnd)
            Sleep(100);
    }
    if (!ga || !g_loader.api.gameWnd) {
        MessageBoxW(nullptr, L"Survival Machine was not detected (GameAssembly.dll or game window missing).",
                    L"SM Trainer", MB_ICONERROR | MB_TOPMOST);
        return 0;
    }
    g_loader.gameProc = (WNDPROC)SetWindowLongPtrW(g_loader.api.gameWnd, GWLP_WNDPROC, (LONG_PTR)GameWndHook);
    LoadCore();
    for (;;) {
        WaitForSingleObject(g_loader.reloadEvent, INFINITE);
        UnloadCore();
        LoadCore();
    }
}

BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(inst);
        g_loader.api.version = SMTRAINER_LOADER_API_VERSION;
        g_loader.api.RunOnMain = RunOnMain;
        g_loader.api.RequestReload = RequestReload;
        g_loader.api.winX = 80;
        g_loader.api.winY = 80;
        GetModuleFileNameW(inst, g_loader.api.dir, MAX_PATH);
        wchar_t* slash = wcsrchr(g_loader.api.dir, L'\\');
        if (slash)
            slash[1] = 0;
        wchar_t name[64];
        swprintf(name, 64, L"Local\\SMTrainerReload_%lu", GetCurrentProcessId());
        g_loader.reloadEvent = CreateEventW(nullptr, FALSE, FALSE, name);  // auto-reset
        win::Handle(CreateThread(nullptr, 0, LoaderThread, nullptr, 0, nullptr));
    }
    return TRUE;
}
