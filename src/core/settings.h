// Settings, stored in SMTrainer.ini.
#pragma once
#include <string>

std::wstring IniStr(const std::wstring& key);
int IniInt(const std::wstring& key, int def);
void IniSet(const std::wstring& key, const std::wstring& v);
void IniSet(const std::wstring& key, int v);

// The settings are kept in the user profile, so that they survive replacing the folder of the trainer.
// Settings of older versions, which were in that folder, are taken over.
void FindSettings(const wchar_t* dir);
