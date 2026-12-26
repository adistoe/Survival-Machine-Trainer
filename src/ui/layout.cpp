#include "ui/layout.h"

#include <windows.h>

#include <algorithm>
#include <vector>

#include "game/options.h"
#include "game/zombies.h"
#include "ui/controls.h"
#include "ui/options.h"
#include "ui/table.h"
#include "ui/theme.h"

LayoutState g_layout;

// The window has two panels: the content, which scrolls if the window is too small, and the status bar at the bottom.
// Controls get their places in Arrange(); nothing is placed in CreateControls().
static HDWP g_dwp;

static void Put(HWND h, int x, int y, int w, int ht) {
    if (g_dwp)
        g_dwp = DeferWindowPos(g_dwp, h, nullptr, x, y, w, ht, SWP_NOZORDER | SWP_NOACTIVATE | SWP_SHOWWINDOW);
}

static void Put(int id, int x, int y, int w, int ht) {
    Put(GetDlgItem(g_window.content, id), x, y, w, ht);
}

static void Hide(HWND h) {
    if (g_dwp)
        g_dwp = DeferWindowPos(g_dwp, h, nullptr, 0, 0, 0, 0,
                               SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOMOVE | SWP_NOSIZE | SWP_HIDEWINDOW);
}

// Returns the height of everything for this width; places the controls only if apply is set.
// tableH is the height of the inventory table; the other tables leave room for their buttons.
static int Arrange(int cw, int tableH, bool apply) {
    HDWP keep = g_dwp;
    if (!apply)
        g_dwp = nullptr;
    std::vector<Card> cards;
    const int M = S(16), P = S(18), G = S(14), HEAD = S(50), ROW = S(34), top = apply ? -g_layout.scroll : 0;
    int y = top;
    // Title bar
    int bx = cw - M;
    for (int id : {(int)ID_RELOAD, (int)ID_DIAG, (int)ID_REFRESH}) {
        bx -= S(110);
        Put(id, bx, y + S(20), S(110), ROW);
        bx -= S(8);
    }
    bx -= S(142);
    Put(g_window.language, bx, y + S(24), S(136), S(200));
    if (cw >= S(960)) {
        bx -= S(66);
        Put(g_window.languageLabel, bx, y + S(28), S(60), S(20));
    } else
        Hide(g_window.languageLabel);  // no room for the label in a narrow window
    int tw = bx - M - S(12);
    Put(g_window.title, M + S(2), y + S(12), tw, S(32));
    Put(g_window.version, M + S(3), y + S(44), tw, S(18));
    y += S(74);
    if (g_optionState.client) {
        cards.push_back({{M, y, cw - M, y + S(40)}, S(40), 0, 0, true});
        Put(g_window.notice, M + P, y + S(11), cw - 2 * M - 2 * P, S(20));
        y += S(40) + G;
    } else
        Hide(g_window.notice);
    // Tables: three cards side by side, or the third one below the others in a narrow window
    const bool wide = cw >= S(1080);
    const int iw = cw - 2 * M, w0 = wide ? (iw - 2 * G) * 36 / 100 : (iw - G) / 2, w2 = wide ? iw - 2 * G - 2 * w0 : iw,
              x1 = M + w0 + G;
    const int below = S(108), belowAdd = S(66), h2 = wide ? tableH : S(290);
    cards.push_back({{M, y, M + w0, y + HEAD + tableH}, HEAD, 0, 0});
    Put(g_inventoryControls.inventoriesTitle, M + P, y + S(14), S(186), S(24));
    Put(g_inventoryControls.inventorySearch, M + S(210), y + S(13), w0 - S(210) - P, S(24));
    Put(g_inventoryControls.inventories, M + 1, y + HEAD + 1, w0 - 2, tableH - S(8));

    cards.push_back({{x1, y, x1 + w0, y + HEAD + tableH}, HEAD, 0, 0});
    Put(g_inventoryControls.itemsTitle, x1 + P, y + S(14), S(60), S(24));
    Put(g_inventoryControls.itemsOf, x1 + P + S(64), y + S(18), w0 - 2 * P - S(64), S(18));
    Put(g_inventoryControls.items, x1 + 1, y + HEAD + 1, w0 - 2, tableH - below);
    {
        int x = x1 + P, w = w0 - 2 * P, ry = y + HEAD + tableH - below + S(16), bw = (w - S(182) - S(8)) / 2,
            half = (w - S(8)) / 3;
        Put(g_inventoryControls.amountLabel, x, ry + S(8), S(96), S(20));
        Put(g_inventoryControls.amount, x + S(98), ry + S(5), S(74), S(24));
        Put(ID_SETAMOUNT, x + S(182), ry, bw, ROW);
        Put(ID_DELETE, x + S(190) + bw, ry, w - S(190) - bw, ROW);
        ry += ROW + S(8);
        Put(ID_REPAIR, x, ry, half, ROW);
        Put(ID_REPAIRALL, x + half + S(8), ry, w - half - S(8), ROW);
    }
    int x2 = wide ? x1 + w0 + G : M, y2 = wide ? y : y + HEAD + tableH + G;
    cards.push_back({{x2, y2, x2 + w2, y2 + HEAD + h2}, HEAD, 0, 0});
    Put(g_inventoryControls.catalogTitle, x2 + P, y2 + S(14), S(130), S(24));
    {
        int sx = S(wide ? 152 : 210);
        Put(g_inventoryControls.catalogSearch, x2 + sx, y2 + S(13), w2 - sx - P, S(24));
    }
    Put(g_inventoryControls.catalog, x2 + 1, y2 + HEAD + 1, w2 - 2, h2 - belowAdd);
    {
        int x = x2 + P, w = std::min(w2 - 2 * P, S(420)), ry = y2 + HEAD + h2 - belowAdd + S(16),
            bw = (w - S(144) - S(8)) / 2;
        Put(g_inventoryControls.addAmountLabel, x, ry + S(8), S(60), S(20));
        Put(g_inventoryControls.addAmount, x + S(62), ry + S(5), S(72), S(24));
        Put(ID_ADD, x + S(144), ry, bw, ROW);
        Put(ID_FIND, x + S(152) + bw, ry, w - S(152) - bw, ROW);
    }
    y = y2 + HEAD + h2 + G;
    // Foldable sections
    HWND parts[SECTIONS][6] = {{},
                               {g_worldControls.machineTitle, g_worldControls.machineHint,
                                GetDlgItem(g_window.content, ID_MACHINE), g_worldControls.zombiesTitle,
                                g_worldControls.zombiesHint, GetDlgItem(g_window.content, ID_KILLALL)}};
    HWND tele[] = {g_playerControls.teleportHint, GetDlgItem(g_window.content, ID_TELEPORT),
                   g_playerControls.blueprintsHint, GetDlgItem(g_window.content, ID_BLUEPRINTS)};
    for (int k = 0; k < SECTIONS; k++) {
        const int head = S(48), x0 = M + P;
        int w = iw - 2 * P;
        Card c{{M, y, cw - M, y + head}, head, 0, 0};
        Put(g_window.sections[k], M + 1, y + 1, iw - 2, head - 2);
        int b = y + head + S(14);
        if (g_layout.open[k]) {
            int spawnEnd = 0;
            if (k == SEC_WORLD) {
                int half = iw / 2;
                c.line = M + half;
                for (int i = 0; i < 2; i++) {
                    int x = x0 + i * half, pw = half - 2 * P;
                    Put(parts[k][3 * i], x, b, pw, S(22));
                    Put(parts[k][3 * i + 1], x, b + S(26), pw, S(20));
                    Put(parts[k][3 * i + 2], x, b + S(54), std::min(S(210), pw), S(36));
                }
                b += S(104);
                // Spawning in the right half: button and number next to the other one if there is room, types below
                int x = x0 + half, pw = half - 2 * P, n = std::max(1, std::min(4, pw / S(145)));
                for (int i = 0; i < ZOMBIES; i++)
                    Put(g_worldControls.zombieTypes[i], x + (i % n) * (pw / n), b + i / n * S(28), pw / n - S(6),
                        S(24));
                spawnEnd = b + (ZOMBIES + n - 1) / n * S(28) + S(6);
                bool beside = pw >= S(560);
                int sx = beside ? x + S(218) : x, sy = beside ? b - S(50) : spawnEnd;
                Put(ID_SPAWN, sx, sy, S(190), S(36));
                Put(g_worldControls.spawnLabel, sx + S(202), sy + S(9), S(60), S(20));
                Put(g_worldControls.spawnCount, sx + S(264), sy + S(6), S(54), S(24));
                if (!beside)
                    spawnEnd += S(44);
                for (auto& o : g_options)
                    if (o.id == O_CALM)
                        Put(o.h, x, spawnEnd + S(2), pw, S(24));
                spawnEnd += S(34);
                w = half - 2 * P;
            }
            // Check boxes first, then the numbers, each in as many columns as fit
            const int lw = k == SEC_WORLD ? S(114) : S(132);  // three numbers have to fit into the left half
            for (bool check : {true, false}) {
                int n = std::max(1, std::min(k == SEC_WORLD ? 3 : 5, w / (check ? S(250) : lw + S(74)))), i = 0;
                for (auto& o : g_options) {
                    if (o.section != k || o.check != check || o.id == O_CALM || o.id == O_TIME || o.List())
                        continue;
                    int x = x0 + (i % n) * (w / n), yy = b + i / n * S(check ? 28 : 34);
                    i++;
                    if (check)
                        Put(o.h, x, yy, w / n - S(8), S(24));
                    else {
                        Put(o.hLabel, x, yy + S(6), lw - S(2), S(20));
                        Put(o.h, x + lw, yy + S(2), S(50), S(24));
                        Put(o.hUnit, x + lw + S(54), yy + S(6), S(18), S(20));
                    }
                }
                if (i)
                    b += (i + n - 1) / n * S(check ? 28 : 34) + S(6);
            }
            if (k == SEC_PLAYER)
                for (int i : {0, 2}) {
                    Put(tele[i + 1], x0, b + S(2), S(240), S(36));
                    Put(tele[i], x0 + S(254), b + S(11), w - S(254), S(20));
                    b += S(44);
                }
            b = std::max(b, spawnEnd);
            c.lineEnd = b - S(4);
            if (k == SEC_WORLD) {
                const int half = iw / 2;
                b += S(8);
                Put(g_worldControls.timeLabel, x0, b + S(8), S(84), S(20));
                int x = x0 + S(86);
                for (int id : {(int)ID_DAY, (int)ID_DUSK, (int)ID_NIGHT}) {
                    Put(id, x, b, S(86), S(34));
                    x += S(92);
                }
                Put(g_worldControls.middle, x + S(8), b + S(5), S(112), S(24));
                for (auto& o : g_options)
                    if (o.id == O_TIME)
                        Put(o.h, x + S(122), b + S(5), S(126), S(24));
                bool beside = half - 2 * P >= S(612);  // the weather in the right half if there is room
                x = beside ? x0 + half : x0;
                if (!beside)
                    b += S(42);
                for (auto& o : g_options)
                    if (o.List()) {
                        Put(o.hLabel, x, b + S(8), S(84), S(20));
                        Put(o.h, x + S(86), b + S(5), S(206), S(200));
                    }
                b += S(42);
            }
            c.r.bottom = b + S(8);
        } else {
            for (HWND h : parts[k])
                if (h)
                    Hide(h);
            if (k == SEC_WORLD) {
                for (HWND h : g_worldControls.zombieTypes)
                    Hide(h);
                for (HWND h : {g_worldControls.spawnLabel, g_worldControls.spawnCount, g_worldControls.timeLabel,
                               g_worldControls.middle})
                    Hide(h);
                for (int id : {(int)ID_SPAWN, (int)ID_DAY, (int)ID_DUSK, (int)ID_NIGHT})
                    Hide(GetDlgItem(g_window.content, id));
            }
            for (auto& o : g_options)
                if (o.section == k)
                    for (HWND h : {o.h, o.hLabel, o.hUnit})
                        if (h)
                            Hide(h);
            if (k == SEC_PLAYER)
                for (HWND h : tele)
                    Hide(h);
        }
        cards.push_back(c);
        y = c.r.bottom + S(12);
    }
    int total = y + S(4) - top;
    if (apply)
        g_layout.cards = cards;
    else
        g_dwp = keep;
    return total;
}

void Layout() {
    static bool inside;
    if (!g_window.sections[SECTIONS - 1] || inside)
        return;
    RECT rc;
    GetClientRect(g_window.main, &rc);
    if (rc.right <= 0 || rc.bottom <= 0)
        return;  // minimized
    inside = true;
    int barH = S(46);
    MoveWindow(g_window.bar, 0, rc.bottom - barH, rc.right, barH, TRUE);
    MoveWindow(g_window.content, 0, 0, rc.right, std::max(0, (int)rc.bottom - barH), TRUE);
    MoveWindow(g_window.status, S(18), S(14), rc.right - S(240), S(20), TRUE);
    MoveWindow(GetDlgItem(g_window.bar, ID_RESET), rc.right - S(206), S(8), S(190), S(30), TRUE);
    int tableH = 0;
    for (int pass = 0; pass < 2; pass++) {  // the scroll bar takes width, so measure again once it shows
        RECT cr;
        GetClientRect(g_window.content, &cr);
        int fixed = Arrange(cr.right, 0, false);
        tableH = std::max(S(230), (int)cr.bottom - fixed);
        g_layout.contentHeight = fixed + tableH;
        g_layout.scroll = std::max(0, std::min(g_layout.scroll, g_layout.contentHeight - (int)cr.bottom));
        SCROLLINFO si{};
        si.cbSize = sizeof(si);
        si.fMask = SIF_RANGE | SIF_PAGE | SIF_POS;
        si.nMax = g_layout.contentHeight - 1;
        si.nPage = (UINT)std::max(1L, cr.bottom);
        si.nPos = g_layout.scroll;
        SetScrollInfo(g_window.content, SB_VERT, &si, TRUE);
    }
    RECT cr;
    GetClientRect(g_window.content, &cr);
    for (Table* t : {&g_tables.inventories, &g_tables.items, &g_tables.catalog})
        ReadColumns(*t);
    g_dwp = BeginDeferWindowPos(140);
    Arrange(cr.right, tableH, true);
    if (g_dwp)
        EndDeferWindowPos(g_dwp);
    g_dwp = nullptr;
    for (Table* t : {&g_tables.inventories, &g_tables.items, &g_tables.catalog})
        FitColumns(*t);
    RedrawWindow(g_window.content, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
    inside = false;
}

void Scroll(int to) {
    RECT cr;
    GetClientRect(g_window.content, &cr);
    int old = g_layout.scroll;
    g_layout.scroll = std::max(0, std::min(to, g_layout.contentHeight - (int)cr.bottom));
    if (g_layout.scroll != old)
        Layout();
}
