#include "ui/theme.h"

#include <windows.h>

Theme g_theme;

int S(int v) {
    return MulDiv(v, g_theme.dpi, 96);
}
