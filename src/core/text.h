// Conversion of texts.
#pragma once
#include <string>

std::string Narrow(const std::wstring& w);
std::wstring W(const std::string& s);
std::string Lower8(std::string s);
std::wstring Lower(std::wstring s);
