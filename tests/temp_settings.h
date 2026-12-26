// Points the settings to an empty temporary folder, which is deleted at the end.
#pragma once
#include <windows.h>

#include <string>

#include "core/settings.h"

class TempSettings {
public:
    TempSettings() {
        wchar_t temp[MAX_PATH], name[MAX_PATH];
        GetTempPathW(MAX_PATH, temp);
        GetTempFileNameW(temp, L"smt", 0, name);
        DeleteFileW(name);  // only the unique name is needed
        folder = name;
        CreateDirectoryW(name, nullptr);
        CreateDirectoryW((folder + L"\\profile").c_str(), nullptr);
        SetEnvironmentVariableW(L"APPDATA", (folder + L"\\profile").c_str());
        Load();
    }

    ~TempSettings() {
        DeleteFileW(OldFile().c_str());
        DeleteFileW((folder + L"\\profile\\Survival Machine Trainer\\SMTrainer.ini").c_str());
        RemoveDirectoryW((folder + L"\\profile\\Survival Machine Trainer").c_str());
        RemoveDirectoryW((folder + L"\\profile").c_str());
        RemoveDirectoryW(folder.c_str());
    }

    TempSettings(const TempSettings&) = delete;
    TempSettings& operator=(const TempSettings&) = delete;

    // As at the start of the trainer
    void Load() const { FindSettings((folder + L"\\").c_str()); }

    // Settings of older versions, in the folder of the trainer
    std::wstring OldFile() const { return folder + L"\\SMTrainer.ini"; }

private:
    std::wstring folder;
};
