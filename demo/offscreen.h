// Included before every source file of the demo: keeps its window outside the screen and in the background.
#pragma once
#include <windows.h>

inline BOOL ShowOffscreen(HWND w, int s) {
    if (GetParent(w))
        return ShowWindow(w, s);
    SetWindowPos(w, nullptr, -20000, -20000, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    return ShowWindow(w, SW_SHOWNOACTIVATE);
}

#define ShowWindow(w, s) ShowOffscreen(w, s)
#define SetForegroundWindow(w) ((void)(w))
