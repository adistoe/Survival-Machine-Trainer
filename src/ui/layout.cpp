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

// Measures of the content and its cards
struct Page {
    explicit Page(int w) : width(w) {}

    int width;
    int margin = S(16);
    int padding = S(18);  // inside a card
    int gap = S(14);
    int head = S(50);  // title row of a table
    int row = S(34);   // height of a button
    std::vector<Card> cards;

    int Inner() const { return width - 2 * margin; }
};

// The Place functions put controls below y. Those that return an int return the y below them.
static int PlaceTitleBar(const Page& p, int y) {
    int x = p.width - p.margin;
    for (int id : {(int)ID_RELOAD, (int)ID_DIAG, (int)ID_REFRESH}) {
        x -= S(110);
        Put(id, x, y + S(20), S(110), p.row);
        x -= S(8);
    }
    x -= S(142);
    Put(g_window.language, x, y + S(24), S(136), S(200));
    if (p.width >= S(960)) {
        x -= S(66);
        Put(g_window.languageLabel, x, y + S(28), S(60), S(20));
    } else
        Hide(g_window.languageLabel);  // no room for the label in a narrow window
    int w = x - p.margin - S(12);
    Put(g_window.title, p.margin + S(2), y + S(12), w, S(32));
    Put(g_window.version, p.margin + S(3), y + S(44), w, S(18));
    return y + S(74);
}

static int PlaceNotice(Page& p, int y) {
    if (!g_optionState.client) {
        Hide(g_window.notice);
        return y;
    }
    p.cards.push_back({{p.margin, y, p.width - p.margin, y + S(40)}, S(40), 0, 0, true});
    Put(g_window.notice, p.margin + p.padding, y + S(11), p.Inner() - 2 * p.padding, S(20));
    return y + S(40) + p.gap;
}

static void PlaceInventories(Page& p, int x, int y, int w, int tableH) {
    const InventoryControls& c = g_inventoryControls;
    p.cards.push_back({{x, y, x + w, y + p.head + tableH}, p.head, 0, 0});
    Put(c.inventoriesTitle, x + p.padding, y + S(14), S(186), S(24));
    Put(c.inventorySearch, x + S(210), y + S(13), w - S(210) - p.padding, S(24));
    Put(c.inventories, x + 1, y + p.head + 1, w - 2, tableH - S(8));
}

static void PlaceItems(Page& p, int x, int y, int w, int tableH) {
    const InventoryControls& c = g_inventoryControls;
    const int below = S(108);  // room for the buttons
    p.cards.push_back({{x, y, x + w, y + p.head + tableH}, p.head, 0, 0});
    Put(c.itemsTitle, x + p.padding, y + S(14), S(60), S(24));
    Put(c.itemsOf, x + p.padding + S(64), y + S(18), w - 2 * p.padding - S(64), S(18));
    Put(c.items, x + 1, y + p.head + 1, w - 2, tableH - below);

    x += p.padding;
    w -= 2 * p.padding;
    y += p.head + tableH - below + S(16);
    const int button = (w - S(182) - S(8)) / 2, repair = (w - S(8)) / 3;
    Put(c.amountLabel, x, y + S(8), S(96), S(20));
    Put(c.amount, x + S(98), y + S(5), S(74), S(24));
    Put(ID_SETAMOUNT, x + S(182), y, button, p.row);
    Put(ID_DELETE, x + S(190) + button, y, w - S(190) - button, p.row);
    y += p.row + S(8);
    Put(ID_REPAIR, x, y, repair, p.row);
    Put(ID_REPAIRALL, x + repair + S(8), y, w - repair - S(8), p.row);
}

static void PlaceCatalog(Page& p, int x, int y, int w, int tableH, int searchX) {
    const InventoryControls& c = g_inventoryControls;
    const int below = S(66);  // room for the buttons
    p.cards.push_back({{x, y, x + w, y + p.head + tableH}, p.head, 0, 0});
    Put(c.catalogTitle, x + p.padding, y + S(14), S(130), S(24));
    Put(c.catalogSearch, x + searchX, y + S(13), w - searchX - p.padding, S(24));
    Put(c.catalog, x + 1, y + p.head + 1, w - 2, tableH - below);

    x += p.padding;
    w = std::min(w - 2 * p.padding, S(420));
    y += p.head + tableH - below + S(16);
    const int button = (w - S(144) - S(8)) / 2;
    Put(c.addAmountLabel, x, y + S(8), S(60), S(20));
    Put(c.addAmount, x + S(62), y + S(5), S(72), S(24));
    Put(ID_ADD, x + S(144), y, button, p.row);
    Put(ID_FIND, x + S(152) + button, y, w - S(152) - button, p.row);
}

// Three cards side by side, or the third one below the others in a narrow window
static int PlaceTables(Page& p, int y, int tableH) {
    const bool wide = p.width >= S(1080);
    const int w = wide ? (p.Inner() - 2 * p.gap) * 36 / 100 : (p.Inner() - p.gap) / 2;
    const int second = p.margin + w + p.gap;
    PlaceInventories(p, p.margin, y, w, tableH);
    PlaceItems(p, second, y, w, tableH);
    if (wide) {
        PlaceCatalog(p, second + w + p.gap, y, p.Inner() - 2 * p.gap - 2 * w, tableH, S(152));
        return y + p.head + tableH + p.gap;
    }
    y += p.head + tableH + p.gap;
    const int catalogH = S(290);
    PlaceCatalog(p, p.margin, y, p.Inner(), catalogH, S(210));
    return y + p.head + catalogH + p.gap;
}

static void PlaceMainAction(HWND title, HWND hint, int button, int x, int y, int w) {
    Put(title, x, y, w, S(22));
    Put(hint, x, y + S(26), w, S(20));
    Put(button, x, y + S(54), std::min(S(210), w), S(36));
}

// Button and number next to "Kill all zombies" if there is room, otherwise below the types
static int PlaceSpawning(int x, int y, int w) {
    const WorldControls& c = g_worldControls;
    const int columns = std::max(1, std::min(4, w / S(145)));
    for (int i = 0; i < ZOMBIES; i++)
        Put(c.zombieTypes[i], x + (i % columns) * (w / columns), y + i / columns * S(28), w / columns - S(6), S(24));
    int end = y + (ZOMBIES + columns - 1) / columns * S(28) + S(6);
    const bool beside = w >= S(560);
    const int bx = beside ? x + S(218) : x, by = beside ? y - S(50) : end;
    Put(ID_SPAWN, bx, by, S(190), S(36));
    Put(c.spawnLabel, bx + S(202), by + S(9), S(60), S(20));
    Put(c.spawnCount, bx + S(264), by + S(6), S(54), S(24));
    if (!beside)
        end += S(44);
    Put(FindOption(O_CALM).h, x, end + S(2), w, S(24));
    return end + S(34);
}

// Options with a place of their own
static bool PlacedApart(const Option& o) {
    return o.id == O_CALM || o.id == O_TIME || o.List();
}

// Check boxes or numbers of a section, in as many columns as fit
static int PlaceOptions(int section, bool check, int x, int y, int w) {
    const int label = section == SEC_WORLD ? S(114) : S(132);  // three numbers have to fit into the left half
    const int most = section == SEC_WORLD ? 3 : 5, rowH = S(check ? 28 : 34);
    const int columns = std::max(1, std::min(most, w / (check ? S(250) : label + S(74))));
    int i = 0;
    for (auto& o : g_options) {
        if (o.section != section || o.check != check || PlacedApart(o))
            continue;
        const int ox = x + (i % columns) * (w / columns), oy = y + i / columns * rowH;
        i++;
        if (check)
            Put(o.h, ox, oy, w / columns - S(8), S(24));
        else {
            Put(o.hLabel, ox, oy + S(6), label - S(2), S(20));
            Put(o.h, ox + label, oy + S(2), S(50), S(24));
            Put(o.hUnit, ox + label + S(54), oy + S(6), S(18), S(20));
        }
    }
    return i ? y + (i + columns - 1) / columns * rowH + S(6) : y;
}

static int PlacePlayerAction(int button, HWND hint, int x, int y, int w) {
    Put(button, x, y + S(2), S(240), S(36));
    Put(hint, x + S(254), y + S(11), w - S(254), S(20));
    return y + S(44);
}

static int PlacePlayerSection(int x, int y, int w) {
    y = PlaceOptions(SEC_PLAYER, true, x, y, w);
    y = PlaceOptions(SEC_PLAYER, false, x, y, w);
    y = PlacePlayerAction(ID_TELEPORT, g_playerControls.teleportHint, x, y, w);
    return PlacePlayerAction(ID_BLUEPRINTS, g_playerControls.blueprintsHint, x, y, w);
}

// The weather is in the right half if there is room, otherwise below the time.
static int PlaceTimeAndWeather(int x, int right, int y, int w) {
    Put(g_worldControls.timeLabel, x, y + S(8), S(84), S(20));
    int bx = x + S(86);
    for (int id : {(int)ID_DAY, (int)ID_DUSK, (int)ID_NIGHT}) {
        Put(id, bx, y, S(86), S(34));
        bx += S(92);
    }
    Put(g_worldControls.middle, bx + S(8), y + S(5), S(112), S(24));
    Put(FindOption(O_TIME).h, bx + S(122), y + S(5), S(126), S(24));
    const bool beside = w >= S(612);
    if (!beside)
        y += S(42);
    const int wx = beside ? right : x;
    const Option& weather = FindOption(O_WEATHER);
    Put(weather.hLabel, wx, y + S(8), S(84), S(20));
    Put(weather.h, wx + S(86), y + S(5), S(206), S(200));
    return y + S(42);
}

static int PlaceWorldSection(const Page& p, Card& card, int y) {
    const int half = p.Inner() / 2, w = half - 2 * p.padding;
    const int left = p.margin + p.padding, right = left + half;
    const WorldControls& c = g_worldControls;
    PlaceMainAction(c.machineTitle, c.machineHint, ID_MACHINE, left, y, w);
    PlaceMainAction(c.zombiesTitle, c.zombiesHint, ID_KILLALL, right, y, w);
    y += S(104);
    const int spawnEnd = PlaceSpawning(right, y, w);
    y = PlaceOptions(SEC_WORLD, true, left, y, w);
    y = PlaceOptions(SEC_WORLD, false, left, y, w);
    y = std::max(y, spawnEnd);
    card.line = p.margin + half;
    card.lineEnd = y - S(4);
    return PlaceTimeAndWeather(left, right, y + S(8), w);
}

static void HideSection(int section) {
    for (auto& o : g_options)
        if (o.section == section)
            for (HWND h : {o.h, o.hLabel, o.hUnit})
                if (h)
                    Hide(h);
    if (section == SEC_PLAYER) {
        for (HWND h : {g_playerControls.teleportHint, g_playerControls.blueprintsHint})
            Hide(h);
        for (int id : {(int)ID_TELEPORT, (int)ID_BLUEPRINTS})
            Hide(GetDlgItem(g_window.content, id));
        return;
    }
    const WorldControls& c = g_worldControls;
    for (HWND h : {c.machineTitle, c.machineHint, c.zombiesTitle, c.zombiesHint, c.spawnLabel, c.spawnCount,
                   c.timeLabel, c.middle})
        Hide(h);
    for (HWND h : c.zombieTypes)
        Hide(h);
    for (int id : {(int)ID_MACHINE, (int)ID_KILLALL, (int)ID_SPAWN, (int)ID_DAY, (int)ID_DUSK, (int)ID_NIGHT})
        Hide(GetDlgItem(g_window.content, id));
}

static int PlaceSection(Page& p, int section, int y) {
    const int head = S(48);
    Card card{{p.margin, y, p.width - p.margin, y + head}, head, 0, 0};
    Put(g_window.sections[section], p.margin + 1, y + 1, p.Inner() - 2, head - 2);
    y += head;
    if (g_layout.open[section]) {
        y += S(14);
        y = section == SEC_WORLD ? PlaceWorldSection(p, card, y)
                                 : PlacePlayerSection(p.margin + p.padding, y, p.Inner() - 2 * p.padding);
        y += S(8);
        card.r.bottom = y;
    } else
        HideSection(section);
    p.cards.push_back(card);
    return y + S(12);
}

// Returns the height of everything for this width; places the controls only if apply is set.
// tableH is the height of the inventory table; the other tables leave room for their buttons.
static int Arrange(int width, int tableH, bool apply) {
    HDWP keep = g_dwp;
    if (!apply)
        g_dwp = nullptr;
    Page p(width);
    const int top = apply ? -g_layout.scroll : 0;
    int y = PlaceTitleBar(p, top);
    y = PlaceNotice(p, y);
    y = PlaceTables(p, y, tableH);
    for (int k = 0; k < SECTIONS; k++)
        y = PlaceSection(p, k, y);
    if (apply)
        g_layout.cards = p.cards;
    else
        g_dwp = keep;
    return y + S(4) - top;
}

// Measures everything and sets the scroll bar. Returns the height of the inventory table, which fills the free space.
static int FitContent() {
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
    return tableH;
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
    const int tableH = FitContent();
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
