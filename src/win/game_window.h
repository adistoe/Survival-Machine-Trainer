// Finds the window of the game.
#pragma once
#include <windows.h>

#include <cwchar>

namespace win {

struct WindowSearch {
    DWORD pid;
    HWND best;
    long area;
};

inline BOOL CALLBACK CheckGameWindow(HWND h, LPARAM lp) {
    WindowSearch* s = (WindowSearch*)lp;
    DWORD pid = 0;
    GetWindowThreadProcessId(h, &pid);
    if (pid != s->pid || !IsWindowVisible(h) || GetWindow(h, GW_OWNER))
        return TRUE;
    wchar_t cls[64] = L"";
    GetClassNameW(h, cls, 64);
    if (wcscmp(cls, L"UnityWndClass") != 0)
        return TRUE;
    RECT r{};
    GetWindowRect(h, &r);
    long a = (r.right - r.left) * (r.bottom - r.top);
    if (!s->best || a > s->area) {
        s->best = h;
        s->area = a;
    }
    return TRUE;
}

// The largest visible window of the engine, null while the game is still starting
inline HWND GameWindow(DWORD pid) {
    WindowSearch s{pid, nullptr, 0};
    EnumWindows(CheckGameWindow, (LPARAM)&s);
    return s.best;
}

}  // namespace win
