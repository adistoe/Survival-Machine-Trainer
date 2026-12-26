// A real control without a visible window.
#pragma once
#include <windows.h>

class TempControl {
public:
    explicit TempControl(const wchar_t* cls, DWORD style = 0, const wchar_t* text = L"")
        : h(CreateWindowExW(0, cls, text, WS_CHILD | style, 0, 0, 400, 400, HWND_MESSAGE, nullptr, nullptr, nullptr)) {}

    ~TempControl() { DestroyWindow(h); }

    TempControl(const TempControl&) = delete;
    TempControl& operator=(const TempControl&) = delete;

    HWND get() const { return h; }

private:
    HWND h;
};
