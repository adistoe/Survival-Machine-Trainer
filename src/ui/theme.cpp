#include "ui/theme.h"

#include <windows.h>

int g_dpi = 96;

int S(int v) {
    return MulDiv(v, g_dpi, 96);
}

HBRUSH g_bgBrush, g_cardBrush, g_noticeBrush;
HFONT g_font, g_fontBold, g_fontSec, g_fontTitle;
