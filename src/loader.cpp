// SMTrainerLoader.dll - bleibt dauerhaft im Spiel und laedt den eigentlichen Editor
// (SMTrainerCore.dll) aus einer Kopie. Dadurch kann der Editor im laufenden Spiel
// ausgetauscht werden ("Neu laden" oder SMTrainer.exe erneut starten).
#define UNICODE
#define _UNICODE
#include <windows.h>
#include <cstdio>
#include "loader_api.h"

static HMODULE g_self;
static LoaderApi g_api;
static WNDPROC g_origProc;
static HANDLE g_reloadEvent;
static HMODULE g_core;
static wchar_t g_corePath[MAX_PATH];
static const UINT WM_TRAINER_RUN = WM_APP + 0x3A2;

// ---------------------------------------------------------------- Haupt-Thread-Aufrufe
// Zustand: 0 = wartet, 1 = laeuft, 2 = abgebrochen, 3 = fertig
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
            // Aufrufer hat aufgegeben; wir raeumen auf.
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
        CloseHandle(r->done); delete r; return false;
    }
    if (WaitForSingleObject(r->done, timeoutMs) != WAIT_OBJECT_0) {
        if (InterlockedCompareExchange(&r->state, 2, 0) == 0) return false;  // Hook gibt r frei
        WaitForSingleObject(r->done, INFINITE);                                // laeuft gerade: abwarten
    }
    CloseHandle(r->done);
    delete r;
    return true;
}

static void RequestReload() { SetEvent(g_reloadEvent); }

// ---------------------------------------------------------------- Editor laden/entladen
static void UnloadCore() {
    if (!g_core) return;
    auto stop = (CoreStop_t)GetProcAddress(g_core, "CoreStop");
    if (stop && stop()) {
        FreeLibrary(g_core);
        DeleteFileW(g_corePath);
    }   // sonst: alte Version im Speicher lassen statt einen Absturz zu riskieren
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
        MessageBoxW(nullptr, L"SMTrainerCore.dll wurde nicht gefunden oder ist gesperrt.\nSie muss im selben Ordner wie SMTrainer.exe liegen.",
                    L"SM Trainer", MB_ICONERROR | MB_TOPMOST);
        return;
    }
    g_core = LoadLibraryW(g_corePath);
    auto start = g_core ? (CoreStart_t)GetProcAddress(g_core, "CoreStart") : nullptr;
    if (!start || !start(&g_api)) {
        if (g_core) { FreeLibrary(g_core); g_core = nullptr; }
        DeleteFileW(g_corePath);
        MessageBoxW(nullptr, L"Der Editor konnte nicht gestartet werden (Virenscanner? Details ggf. in SMTrainer.log).",
                    L"SM Trainer", MB_ICONERROR | MB_TOPMOST);
    }
}

static BOOL CALLBACK FindGameWnd(HWND h, LPARAM lp) {
    DWORD pid = 0; GetWindowThreadProcessId(h, &pid);
    if (pid != GetCurrentProcessId()) return TRUE;
    wchar_t cls[64]; GetClassNameW(h, cls, 64);
    if (wcscmp(cls, L"UnityWndClass") == 0) { *(HWND*)lp = h; return FALSE; }
    return TRUE;
}

static DWORD WINAPI LoaderThread(LPVOID) {
    HMODULE ga = nullptr;
    for (int i = 0; i < 600 && !(ga = GetModuleHandleW(L"GameAssembly.dll")); i++) Sleep(100);
    for (int i = 0; i < 600 && !g_api.gameWnd; i++) { EnumWindows(FindGameWnd, (LPARAM)&g_api.gameWnd); if (!g_api.gameWnd) Sleep(100); }
    if (!ga || !g_api.gameWnd) {
        MessageBoxW(nullptr, L"Survival Machine wurde nicht erkannt (GameAssembly.dll oder Spielfenster fehlt).", L"SM Trainer", MB_ICONERROR | MB_TOPMOST);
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
        g_api.winX = 80; g_api.winY = 80;
        GetModuleFileNameW(inst, g_api.dir, MAX_PATH);
        wchar_t* slash = wcsrchr(g_api.dir, L'\\');
        if (slash) slash[1] = 0;
        wchar_t name[64];
        swprintf(name, 64, L"Local\\SMTrainerReload_%lu", GetCurrentProcessId());
        g_reloadEvent = CreateEventW(nullptr, FALSE, FALSE, name);   // auto-reset
        CreateThread(nullptr, 0, LoaderThread, nullptr, 0, nullptr);
    }
    return TRUE;
}
