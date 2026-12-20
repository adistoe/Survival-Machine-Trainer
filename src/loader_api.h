// Interface between SMTrainerLoader.dll (stays in the game) and SMTrainerCore.dll (replaceable).
#pragma once
#include <windows.h>
#include <cstdint>

#define SMTRAINER_LOADER_API_VERSION 1

struct LoaderApi {
    uint32_t version;
    // Runs fn(ctx) on the game's main thread and waits for it.
    // Returns false on timeout; fn is then guaranteed not to run anymore.
    bool (*RunOnMain)(void (*fn)(void*), void* ctx, uint32_t timeoutMs);
    // Asks the loader to unload the editor and load the current SMTrainerCore.dll again.
    void (*RequestReload)();
    HWND gameWnd;
    wchar_t dir[MAX_PATH];   // folder containing SMTrainer.exe / core / log, with trailing '\'
    int winX, winY;          // window position, kept across reloads
};

// Exports of the core DLL
typedef bool (*CoreStart_t)(LoaderApi* api);   // starts the editor (own UI thread)
typedef bool (*CoreStop_t)();                  // closes the window; false = editor hangs, do not unload
