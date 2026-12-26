// Places the controls. The content scrolls if the window is too small.
#pragma once
#include <windows.h>

#include <vector>

extern bool g_open[2];  // which sections below the tables are unfolded
extern int g_scroll, g_contentH;

// White area; head: height of its title row; line: x of a divider or 0, down to lineEnd
struct Card {
    RECT r;
    int head, line, lineEnd;
    bool notice = false;
};

extern std::vector<Card> g_cards;

void Layout();
void Scroll(int to);
