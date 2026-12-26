#include "ui/theme.h"

#include <windows.h>

#include <initializer_list>

Theme g_theme;

int S(int v) {
    return MulDiv(v, g_theme.dpi, 96);
}

void CreateTheme() {
    HDC dc = GetDC(nullptr);
    g_theme.dpi = GetDeviceCaps(dc, LOGPIXELSY);
    ReleaseDC(nullptr, dc);
    NONCLIENTMETRICSW ncm{};
    ncm.cbSize = sizeof(ncm);
    SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0);
    LOGFONTW lf = ncm.lfMessageFont;
    g_theme.font = CreateFontIndirectW(&lf);
    lf.lfWeight = FW_SEMIBOLD;
    g_theme.boldFont = CreateFontIndirectW(&lf);
    lf.lfHeight = lf.lfHeight * 5 / 4;
    g_theme.sectionFont = CreateFontIndirectW(&lf);
    lf.lfHeight = ncm.lfMessageFont.lfHeight * 2;
    g_theme.titleFont = CreateFontIndirectW(&lf);
    g_theme.backgroundBrush = CreateSolidBrush(C_BG);
    g_theme.cardBrush = CreateSolidBrush(C_CARD);
    g_theme.noticeBrush = CreateSolidBrush(C_NOTICE);
}

void DeleteTheme() {
    for (HFONT f : {g_theme.font, g_theme.boldFont, g_theme.sectionFont, g_theme.titleFont})
        DeleteObject(f);
    for (HBRUSH b : {g_theme.backgroundBrush, g_theme.cardBrush, g_theme.noticeBrush})
        DeleteObject(b);
}
