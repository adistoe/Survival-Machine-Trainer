#include "core/app.h"

#include <windows.h>

#include <cstdarg>
#include <cstdio>
#include <functional>

#include "loader/loader_api.h"
#include "win/handles.h"

App g_app;

void Log(const char* fmt, ...) {
    win::File file(_wfopen(g_app.logPath, L"a"));
    FILE* f = file.get();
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
}

static void RunTrampoline(void* ctx) {
    (*(std::function<void()>*)ctx)();
}

bool RunOnMain(std::function<void()> fn, UINT timeoutMs) {
    return g_app.loader->RunOnMain && g_app.loader->RunOnMain(RunTrampoline, &fn, timeoutMs);
}
