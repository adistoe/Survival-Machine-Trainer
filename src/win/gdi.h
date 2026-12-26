// Owners for drawing objects. Declare a Selected after its object, so that it is deselected before it is deleted.
#pragma once
#include <windows.h>

#include <memory>

namespace win {

template <class T>
struct GdiDeleter {
    using pointer = T;

    void operator()(T o) const { DeleteObject(o); }
};

using Pen = std::unique_ptr<void, GdiDeleter<HPEN>>;
using Brush = std::unique_ptr<void, GdiDeleter<HBRUSH>>;
using Bitmap = std::unique_ptr<void, GdiDeleter<HBITMAP>>;

struct DcDeleter {
    using pointer = HDC;

    void operator()(HDC dc) const { DeleteDC(dc); }
};

using MemoryDc = std::unique_ptr<void, DcDeleter>;

// Selects an object and brings the previous one back at the end.
class Selected {
public:
    Selected(HDC dc, HGDIOBJ o) : dc(dc), before(SelectObject(dc, o)) {}

    ~Selected() { SelectObject(dc, before); }

    Selected(const Selected&) = delete;
    Selected& operator=(const Selected&) = delete;

private:
    HDC dc;
    HGDIOBJ before;
};

// The device context of a window, or of the screen for null
class WindowDc {
public:
    explicit WindowDc(HWND h) : window(h), dc(GetDC(h)) {}

    ~WindowDc() { ReleaseDC(window, dc); }

    WindowDc(const WindowDc&) = delete;
    WindowDc& operator=(const WindowDc&) = delete;

    HDC get() const { return dc; }

private:
    HWND window;
    HDC dc;
};

}  // namespace win
