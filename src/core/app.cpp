#include "core/app.h"

#include <windows.h>

#include <cstdarg>
#include <cstdio>
#include <functional>

#include "loader/loader_api.h"

wchar_t g_logPath[MAX_PATH];
HMODULE g_self;

void Log(const char* fmt, ...) {
    FILE* f = _wfopen(g_logPath, L"a");
    if (!f)
        return;
    SYSTEMTIME st;
    GetLocalTime(&st);
    fprintf(f, "[%02d:%02d:%02d] ", st.wHour, st.wMinute, st.wSecond);
    va_list ap;
    va_start(ap, fmt);
    vfprintf(f, fmt, ap);
    va_end(ap);
    fputc('\n', f);
    fclose(f);
}

LoaderApi* g_api;

static void RunTrampoline(void* ctx) {
    (*(std::function<void()>*)ctx)();
}

bool RunOnMain(std::function<void()> fn, UINT timeoutMs) {
    return g_api->RunOnMain(RunTrampoline, &fn, timeoutMs);
}
