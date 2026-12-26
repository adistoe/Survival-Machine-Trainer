// Places the controls. The content scrolls if the window is too small.
#pragma once
#include <windows.h>

#include <vector>

// White area; head: height of its title row; line: x of a divider or 0, down to lineEnd
struct Card {
    RECT r;
    int head, line, lineEnd;
    bool notice = false;
};

struct LayoutState {
    bool open[2] = {true, true};  // which sections below the tables are unfolded
    int scroll = 0;
    int contentHeight = 0;
    std::vector<Card> cards;
};

extern LayoutState g_layout;

void Layout();
void Scroll(int to);
