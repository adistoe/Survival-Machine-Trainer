// Owners for Windows resources: each is released at the end of its scope.
#pragma once
#include <windows.h>

#include <cstdio>
#include <memory>

namespace win {

struct HandleCloser {
    using pointer = HANDLE;

    void operator()(HANDLE h) const { CloseHandle(h); }
};

using Handle = std::unique_ptr<void, HandleCloser>;

// For functions that report errors with INVALID_HANDLE_VALUE instead of null
inline Handle Valid(HANDLE h) {
    return Handle(h == INVALID_HANDLE_VALUE ? nullptr : h);
}

struct ModuleFreer {
    using pointer = HMODULE;

    void operator()(HMODULE m) const { FreeLibrary(m); }
};

using Module = std::unique_ptr<void, ModuleFreer>;

struct FileCloser {
    void operator()(FILE* f) const { fclose(f); }
};

using File = std::unique_ptr<FILE, FileCloser>;

}  // namespace win
