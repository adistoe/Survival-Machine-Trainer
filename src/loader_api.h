// Schnittstelle zwischen SMTrainerLoader.dll (bleibt im Spiel) und SMTrainerCore.dll (austauschbar).
#pragma once
#include <windows.h>
#include <cstdint>

#define SMTRAINER_LOADER_API_VERSION 1

struct LoaderApi {
    uint32_t version;
    // Fuehrt fn(ctx) auf dem Haupt-Thread des Spiels aus und wartet darauf.
    // Liefert false bei Zeitueberschreitung; fn wird dann garantiert nicht mehr ausgefuehrt.
    bool (*RunOnMain)(void (*fn)(void*), void* ctx, uint32_t timeoutMs);
    // Bittet den Lader, den Editor zu entladen und die aktuelle SMTrainerCore.dll neu zu laden.
    void (*RequestReload)();
    HWND gameWnd;
    wchar_t dir[MAX_PATH];   // Ordner mit SMTrainer.exe / Core / Log, mit abschliessendem '\'
    int winX, winY;          // Fensterposition, bleibt ueber Neuladen erhalten
};

// Exporte der Core-DLL
typedef bool (*CoreStart_t)(LoaderApi* api);   // startet den Editor (eigener UI-Thread)
typedef bool (*CoreStop_t)();                  // schliesst das Fenster; false = Editor haengt, nicht entladen
