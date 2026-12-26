// Draws the background and the buttons.
#pragma once
#include <windows.h>

void PaintPanel(HWND h, HDC dc);
LRESULT CALLBACK ButtonProc(HWND h, UINT m, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR);

// Rounded buttons: blue for the main actions, white for the rest; the title of the section has an arrow.
void DrawButton(DRAWITEMSTRUCT* d);
