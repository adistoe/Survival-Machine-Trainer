// Basics of the trainer: loader, log and access to the main thread of the game.
#pragma once
#include <windows.h>

#include <functional>

#include "loader/loader_api.h"

inline const wchar_t* const VERSION = L"v1.1.0";
extern wchar_t g_logPath[MAX_PATH];
extern HMODULE g_self;

void Log(const char* fmt, ...);

// The loader (SMTrainerLoader.dll) hooks the game window and runs our functions
// on the game's main thread.
extern LoaderApi* g_api;

bool RunOnMain(std::function<void()> fn, UINT timeoutMs = 15000);

inline constexpr UINT WM_TRAINER_STOP = WM_APP + 0x3B0;
