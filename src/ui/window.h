// The window and its thread.
#pragma once
#include <windows.h>

// The game does not use the modern look for its own windows. An activation context gives this thread version 6 of the
// common controls, which draws lists and fields like current Windows; the manifest is a resource of this DLL.
DWORD WINAPI UiThread(LPVOID ready);
