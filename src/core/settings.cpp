#include "core/settings.h"

#include <windows.h>

#include <cstdio>
#include <cstdlib>
#include <cwchar>
#include <string>

#include "core/app.h"

static wchar_t g_iniPath[MAX_PATH + 32];

std::wstring IniStr(const std::wstring& key) {
    wchar_t b[128];
    GetPrivateProfileStringW(L"Settings", key.c_str(), L"", b, 128, g_iniPath);
    return b;
}

int IniInt(const std::wstring& key, int def) {
    std::wstring v = IniStr(key);
    return v.empty() ? def : _wtoi(v.c_str());
}

void IniSet(const std::wstring& key, const std::wstring& v) {
    WritePrivateProfileStringW(L"Settings", key.c_str(), v.c_str(), g_iniPath);
}

void IniSet(const std::wstring& key, int v) {
    IniSet(key, std::to_wstring(v));
}

void FindSettings(const wchar_t* dir) {
    wchar_t old[MAX_PATH + 32], base[MAX_PATH];
    swprintf(old, MAX_PATH + 32, L"%lsSMTrainer.ini", dir);
    wcscpy(g_iniPath, old);
    DWORD n = GetEnvironmentVariableW(L"APPDATA", base, MAX_PATH);
    if (!n || n > MAX_PATH - 40)
        return;
    std::wstring folder = std::wstring(base) + L"\\Survival Machine Trainer", file = folder + L"\\SMTrainer.ini";
    if (!CreateDirectoryW(folder.c_str(), nullptr) && GetLastError() != ERROR_ALREADY_EXISTS) {
        Log("Settings folder not available (%lu)", GetLastError());
        return;
    }
    if (CopyFileW(old, file.c_str(), TRUE))
        Log("Settings taken over from the folder of the trainer");
    wcscpy(g_iniPath, file.c_str());
}
