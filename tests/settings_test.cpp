#include <windows.h>

#include "check.h"
#include "core/settings.h"
#include "temp_settings.h"

TEST(settings, defaults) {
    TempSettings settings;
    EQUAL(IniInt(L"Missing", 42), 42);
    EQUAL(IniStr(L"Missing"), L"");
}

TEST(settings, values) {
    TempSettings settings;
    IniSet(L"Number", 17);
    IniSet(L"Text", L"1.5");
    EQUAL(IniInt(L"Number", 0), 17);
    EQUAL(IniStr(L"Text"), L"1.5");
    IniSet(L"Number", -18);
    settings.Load();
    EQUAL(IniInt(L"Number", 0), -18);
}

TEST(settings, taken_over_once) {
    TempSettings settings;
    WritePrivateProfileStringW(L"Settings", L"Number", L"5", settings.OldFile().c_str());
    settings.Load();
    EQUAL(IniInt(L"Number", 0), 5);
    IniSet(L"Number", 6);
    settings.Load();
    EQUAL(IniInt(L"Number", 0), 6);  // the old file does not replace newer settings
}

TEST(settings, without_profile) {
    TempSettings settings;
    SetEnvironmentVariableW(L"APPDATA", nullptr);
    settings.Load();
    IniSet(L"Number", 7);
    EQUAL((int)GetPrivateProfileIntW(L"Settings", L"Number", 0, settings.OldFile().c_str()), 7);
}
