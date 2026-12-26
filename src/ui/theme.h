// Colors, fonts and sizes.
#pragma once
#include <windows.h>

// Pixels for a size at 100 % display scaling
int S(int v);

// Colors of Windows 11
inline constexpr COLORREF C_BG = RGB(243, 244, 246), C_CARD = RGB(255, 255, 255), C_LINE = RGB(223, 226, 231),
                          C_TEXT = RGB(31, 35, 40), C_MUTED = RGB(98, 106, 116), C_ACCENT = RGB(0, 103, 192),
                          C_ACCENT_DOWN = RGB(0, 78, 148), C_DOWN = RGB(217, 230, 244),
                          C_ACCENT_HOT = RGB(26, 124, 212), C_HOT = RGB(236, 243, 251), C_ROW = RGB(248, 249, 251),
                          C_DISABLED = RGB(160, 166, 174), C_NOTICE = RGB(255, 244, 206);

struct Theme {
    int dpi = 96;
    HBRUSH backgroundBrush = nullptr;
    HBRUSH cardBrush = nullptr;
    HBRUSH noticeBrush = nullptr;
    HFONT font = nullptr;
    HFONT boldFont = nullptr;
    HFONT sectionFont = nullptr;
    HFONT titleFont = nullptr;
};

extern Theme g_theme;

void CreateTheme();
void DeleteTheme();
