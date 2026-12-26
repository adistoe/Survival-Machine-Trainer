// Language of the window. The code uses the English texts; T() looks up the translation.
#pragma once

// true = German texts from lang/german.h, false = English
extern bool g_uiDe;

const wchar_t* T(const wchar_t* en);
