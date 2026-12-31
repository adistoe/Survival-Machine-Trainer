//! Places the controls.
//!
//! The window has three panels: the sidebar, the content, which scrolls if the window is too small,
//! and the status bar at the bottom. Controls get their places in `Arrangement`; nothing is placed
//! when they are created.

use std::cell::{Cell, RefCell};
use std::ptr::null_mut;

use windows_sys::Win32::Foundation::RECT;
use windows_sys::Win32::Graphics::Gdi::{RDW_FRAME, RDW_UPDATENOW};
use windows_sys::Win32::UI::Controls::SetScrollInfo;
use windows_sys::Win32::UI::WindowsAndMessaging::{
    BeginDeferWindowPos, DeferWindowPos, EndDeferWindowPos, GetSystemMetrics, HDWP, SB_VERT,
    SCROLLINFO, SET_WINDOW_POS_FLAGS, SIF_PAGE, SIF_POS, SIF_RANGE, SM_CXVSCROLL, SWP_HIDEWINDOW,
    SWP_NOACTIVATE, SWP_NOMOVE, SWP_NOSIZE, SWP_NOZORDER, SWP_SHOWWINDOW,
};

use super::Ui;
use super::controls::{OptionControls, Row, Search};
use super::pages::{Page, Section};
use super::state::State;
use crate::lang::t;
use crate::settings::Settings;
use crate::win::{Combo, Window};

/// An area with a border.
#[derive(Clone)]
pub struct Card {
    pub rect: RECT,
    /// The height of the title row, 0 without one
    pub head: i32,
    pub is_notice: bool,
}

pub struct Layout {
    /// The page that was clicked last. It gives way to the next one unless it is pinned.
    pub page: Cell<Page>,
    pub pinned: [Cell<bool>; Page::COUNT],
    /// The mouse button was released on the pin of a page
    pub on_pin: Cell<bool>,
    pub cards: State<Vec<Card>>,
    /// Between the rows of the cards
    pub lines: State<Vec<RECT>>,
    /// The visible pages with their places in the whole content
    tops: State<Vec<(Page, i32)>>,
    scroll: Cell<i32>,
    content_height: Cell<i32>,
    is_arranging: Cell<bool>,
}

impl Layout {
    pub fn load(settings: &Settings) -> Self {
        let page = usize::try_from(settings.int("Page", 0)).ok();
        let page = page.and_then(|index| Page::ALL.get(index).copied());
        Self {
            page: Cell::new(page.unwrap_or(Page::Inventories)),
            pinned: Page::ALL.map(|page| Cell::new(settings.flag(&page.key(), false))),
            on_pin: Cell::new(false),
            cards: State::default(),
            lines: State::default(),
            tops: State::default(),
            scroll: Cell::new(0),
            content_height: Cell::new(0),
            is_arranging: Cell::new(false),
        }
    }

    pub fn is_pinned(&self, page: Page) -> bool {
        self.pinned[page as usize].get()
    }

    pub fn is_visible(&self, page: Page) -> bool {
        self.page.get() == page || self.is_pinned(page)
    }

    fn visible_pages(&self) -> Vec<Page> {
        let pages = Page::ALL.into_iter();
        pages.filter(|&page| self.is_visible(page)).collect()
    }
}

// Sizes in pixels at 100 %
const SIDEBAR: i32 = 184;
/// Around the content
const MARGIN: i32 = 14;
/// Between two cards
const CARD_GAP: i32 = 12;
/// Between two tables
const TABLE_GAP: i32 = 6;
/// Left and right of the content of a card
const SIDE: i32 = 12;
/// Above and below the buttons of a table
const PADDING: i32 = 8;
/// The title row of a table
const TABLE_HEAD: i32 = 36;
/// The height of a button
const BUTTON: i32 = 26;
/// The height of a row in a card
const ROW: i32 = 36;
/// From one row of buttons below a table to the next
const LINE: i32 = 30;
const TEXT: i32 = 18;
/// Between two buttons
const GAP: i32 = 6;
const STATUS_BAR: i32 = 34;
/// The least width for two columns of cards
const TWO_COLUMNS: i32 = 820;
/// The least height of the first table
const TABLE: i32 = 220;

/// The top left corner and the width of an area.
#[derive(Clone, Copy)]
struct Area {
    x: i32,
    y: i32,
    width: i32,
}

/// Places everything for one width of the content, or only measures it. Functions that return a
/// number return the y below their controls.
struct Arrangement<'a> {
    ui: &'a Ui,
    /// `None` only measures.
    moves: Option<Cell<HDWP>>,
    /// The width of the panel
    panel: i32,
    /// The height that is left for the table of the page
    extra: i32,
    /// Left and right inside a card
    side: i32,
    cards: RefCell<Vec<Card>>,
    lines: RefCell<Vec<RECT>>,
    tops: RefCell<Vec<(Page, i32)>>,
}

/// The rows of a card: a name at the left and its control at the right.
struct Rows<'a, 'b> {
    on: &'a Arrangement<'b>,
    left: i32,
    top: i32,
    width: i32,
    count: i32,
}

impl Rows<'_, '_> {
    /// Returns the y of the next row.
    fn next(&mut self) -> i32 {
        let y = self.bottom();
        if self.count > 0 {
            self.on.lines.borrow_mut().push(RECT {
                left: self.left,
                top: y,
                right: self.left + self.width,
                bottom: y + 1,
            });
        }
        self.count += 1;
        y
    }

    fn bottom(&self) -> i32 {
        self.top + self.count * self.on.s(ROW)
    }

    /// The width of a list or a number field.
    fn control(&self) -> i32 {
        (self.width * 46 / 100).clamp(self.on.s(150), self.on.s(260))
    }

    /// The name of a row, with the icon for its explanation.
    fn name(&self, row: &Row, y: i32, room: i32) {
        let on = self.on;
        let icon = if row.hint.is_some() {
            on.s(TEXT + 4)
        } else {
            0
        };
        let text = on.ui.text_size(&row.label.text()).cx + on.s(2);
        let width = text.min(room - icon);
        on.put(row.label, self.left, y + on.s(9), width, on.s(TEXT));
        if let Some(hint) = row.hint {
            let x = self.left + width + on.s(4);
            on.put(hint, x, y + on.s(9), on.s(TEXT), on.s(TEXT));
        }
    }

    fn check(&mut self, window: Window) {
        let y = self.next();
        let on = self.on;
        on.put(window, self.left, y + on.s(4), self.width, on.s(ROW - 8));
    }

    fn combo(&mut self, row: &Row, combo: Combo) {
        let y = self.next();
        let (on, width) = (self.on, self.control());
        self.name(row, y, self.width - width - on.s(8));
        let x = self.left + self.width - width;
        on.combo(combo, x, y + on.s(5), width);
    }

    /// A field between minus and plus, with its unit in front.
    fn number(&mut self, row: &Row, unit: Option<Window>, field: Window, steps: [Window; 2]) {
        let y = self.next();
        let (on, width) = (self.on, self.control());
        self.name(row, y, self.width - width - on.s(24));
        let (x, y) = (self.left + self.width - width, y + on.s(5));
        if let Some(unit) = unit {
            on.text(unit, x - on.s(18), y, on.s(16));
        }
        let (step, gap) = (on.s(BUTTON), on.s(4));
        let [minus, plus] = steps;
        on.button(minus, x, y, step);
        on.field(field, x + step + gap, y, width - 2 * (step + gap));
        on.button(plus, x + width - step, y, step);
    }

    fn option(&mut self, controls: &OptionControls) {
        match (&controls.row, controls.steps) {
            (Some(row), Some(steps)) => self.number(row, controls.unit, controls.field, steps),
            (Some(row), None) => self.combo(row, Combo(controls.field)),
            (None, _) => self.check(controls.field),
        }
    }

    /// Buttons side by side at the right end of the row, with their least width.
    fn buttons(&mut self, row: &Row, buttons: &[Window], least: i32) {
        let y = self.next();
        let left = self.right_buttons(y, buttons, least);
        self.name(row, y, left - self.left - self.on.s(8));
    }

    /// Returns the left end.
    fn right_buttons(&self, y: i32, buttons: &[Window], least: i32) -> i32 {
        let on = self.on;
        let mut right = self.left + self.width;
        let mut left = right;
        for &button in buttons.iter().rev() {
            let text = on.ui.text_size(&button.text()).cx;
            left = right - on.s(least).max(text + on.s(28));
            on.button(button, left, y + on.s(5), right - left);
            right = left - on.s(4);
        }
        left
    }

    /// The button for everything above it, in a row of its own.
    fn action(&mut self, button: Window) {
        let y = self.next();
        self.right_buttons(y, &[button], 160);
    }
}

impl<'a> Arrangement<'a> {
    fn new(ui: &'a Ui, panel: i32, extra: i32, moves: Option<HDWP>) -> Self {
        Self {
            ui,
            moves: moves.map(Cell::new),
            panel,
            extra,
            side: ui.s(SIDE),
            cards: RefCell::default(),
            lines: RefCell::default(),
            tops: RefCell::default(),
        }
    }

    fn s(&self, size: i32) -> i32 {
        self.ui.s(size)
    }

    fn defer(&self, window: Window, place: (i32, i32, i32, i32), flags: SET_WINDOW_POS_FLAGS) {
        let Some(moves) = self.moves.as_ref().filter(|moves| !moves.get().is_null()) else {
            return;
        };
        let (x, y, width, height) = place;
        let flags = flags | SWP_NOZORDER | SWP_NOACTIVATE;
        // SAFETY: The list of moves is valid until it is null.
        moves.set(unsafe {
            DeferWindowPos(
                moves.get(),
                window.0,
                null_mut(),
                x,
                y,
                width,
                height,
                flags,
            )
        });
    }

    fn put(&self, window: Window, x: i32, y: i32, width: i32, height: i32) {
        self.defer(window, (x, y, width, height), SWP_SHOWWINDOW);
    }

    fn button(&self, window: Window, x: i32, y: i32, width: i32) {
        self.put(window, x, y, width, self.s(BUTTON));
    }

    /// A text next to a button that starts at `y`.
    fn text(&self, window: Window, x: i32, y: i32, width: i32) {
        self.put(window, x, y + self.s(5), width, self.s(TEXT));
    }

    /// An input field next to a button that starts at `y`.
    fn field(&self, window: Window, x: i32, y: i32, width: i32) {
        self.put(window, x, y + self.s(1), width, self.s(24));
    }

    fn search(&self, search: Search, x: i32, y: i32, width: i32) {
        self.field(search.field, x, y, width);
        let flags = if search.has_text() {
            SWP_SHOWWINDOW
        } else {
            SWP_HIDEWINDOW
        };
        let place = (
            x + width - self.s(21),
            y + self.s(5),
            self.s(18),
            self.s(16),
        );
        self.defer(search.cross, place, flags);
    }

    /// A drop-down list next to a button that starts at `y`. The height includes the open list.
    fn combo(&self, combo: Combo, x: i32, y: i32, width: i32) {
        self.put(combo.0, x, y + self.s(1), width, self.s(200));
    }

    fn hide(&self, window: Window) {
        let flags = SWP_NOMOVE | SWP_NOSIZE | SWP_HIDEWINDOW;
        self.defer(window, (0, 0, 0, 0), flags);
    }

    /// Places parts below each other, each in the column that ends first.
    fn flow<T: Copy>(
        &self,
        parts: &[T],
        area: Area,
        columns: usize,
        place: impl Fn(T, Area) -> i32,
    ) -> i32 {
        let gap = self.s(CARD_GAP);
        let count = columns as i32;
        let width = (area.width - (count - 1) * gap) / count;
        let mut bottoms = vec![area.y; columns];
        for &part in parts {
            let column = (0..columns).min_by_key(|&column| bottoms[column]);
            let column = column.unwrap_or(0);
            let x = area.x + column as i32 * (width + gap);
            let y = bottoms[column];
            bottoms[column] = place(part, Area { x, y, width });
        }
        bottoms.into_iter().max().unwrap_or(area.y)
    }

    fn hide_closed_pages(&self) {
        let controls = &self.ui.controls;
        for page in Page::ALL {
            if self.ui.layout.is_visible(page) {
                continue;
            }
            self.hide(controls.heads[page as usize]);
            for &section in page.sections() {
                for &control in &controls.groups.sections[section as usize] {
                    self.hide(control);
                }
            }
        }
    }

    /// Everything from top to bottom. Returns the height.
    fn arrange(&self) -> i32 {
        let layout = &self.ui.layout;
        let is_measuring = self.moves.is_none();
        let top = if is_measuring {
            0
        } else {
            -layout.scroll.get()
        };
        self.hide_closed_pages();
        let margin = self.s(MARGIN);
        let mut area = Area {
            x: margin,
            y: top + self.s(8),
            width: self.panel - 2 * margin,
        };
        area.y = self.notice(area);
        let columns = if area.width >= self.s(TWO_COLUMNS) {
            2
        } else {
            1
        };
        let mut pages = layout.visible_pages();
        if pages.first() == Some(&Page::Inventories) {
            // The tables need the whole width.
            pages.remove(0);
            area.y = self.page(Page::Inventories, area, 1, top);
        }
        area.y = match pages[..] {
            [page] => self.page(page, area, columns, top),
            _ => self.flow(&pages, area, columns, |page, area| {
                self.page(page, area, 1, top)
            }),
        };
        if !is_measuring {
            layout.cards.set(self.cards.take());
            layout.lines.set(self.lines.take());
            layout.tops.set(self.tops.take());
        }
        area.y - top
    }

    /// Tells guests why something is greyed out.
    fn notice(&self, area: Area) -> i32 {
        let notice = self.ui.controls.notice;
        if self.ui.options.guest.get().is_none() {
            self.hide(notice);
            return area.y;
        }
        let bottom = area.y + self.s(28);
        self.card(area, bottom, 0, true);
        self.text(
            notice,
            area.x + self.side,
            area.y,
            area.width - 2 * self.side,
        );
        bottom + self.s(4)
    }

    fn card(&self, area: Area, bottom: i32, head: i32, is_notice: bool) {
        self.cards.borrow_mut().push(Card {
            rect: RECT {
                left: area.x,
                top: area.y,
                right: area.x + area.width,
                bottom,
            },
            head,
            is_notice,
        });
    }

    fn page(&self, page: Page, mut area: Area, columns: usize, start: i32) -> i32 {
        self.tops.borrow_mut().push((page, area.y - start));
        let head = self.ui.controls.heads[page as usize];
        self.put(head, area.x, area.y + self.s(4), area.width, self.s(28));
        area.y += self.s(38);
        match page {
            Page::Inventories => self.tables(area),
            Page::Activity => self.activity(area),
            _ => self.flow(page.sections(), area, columns, |section, area| {
                self.section(section, area)
            }),
        }
    }

    /// A card with rows below its title.
    fn section(&self, section: Section, mut area: Area) -> i32 {
        let ui = self.ui;
        if let Some(title) = ui.controls.titles[section as usize] {
            let left = area.x + self.s(2);
            self.put(title, left, area.y, area.width - self.s(2), self.s(TEXT));
            area.y += self.s(TEXT + 5);
        }
        let mut rows = Rows {
            on: self,
            left: area.x + self.side,
            top: area.y + self.s(2),
            width: area.width - 2 * self.side,
            count: 0,
        };
        self.fill(section, &mut rows);
        let bottom = rows.bottom() + self.s(2);
        self.card(area, bottom, 0, false);
        bottom + self.s(CARD_GAP)
    }

    fn fill(&self, section: Section, rows: &mut Rows) {
        let controls = &self.ui.controls;
        let (player, world, settings) = (&controls.player, &controls.world, &controls.settings);
        if section == Section::World {
            rows.buttons(&world.time, &world.times, 70);
            rows.check(world.middle);
        }
        for (option, controls) in controls.options() {
            if option.section == section {
                rows.option(controls);
            }
        }
        match section {
            Section::Movement => rows.buttons(&player.teleport_row, &[player.teleport], 130),
            Section::Blueprints => rows.buttons(&player.blueprints_row, &[player.blueprints], 130),
            Section::Condition => rows.buttons(&world.machine_row, &[world.machine], 130),
            Section::Nearby => rows.buttons(&world.kill_row, &[world.kill_all], 130),
            Section::Spawn => {
                world.zombie_types.iter().for_each(|&kind| rows.check(kind));
                let steps = world.spawn_steps;
                rows.number(&world.spawn_row, None, world.spawn_count, steps);
                rows.action(world.spawn);
            }
            Section::Settings => {
                rows.combo(&settings.language_row, settings.language);
                rows.buttons(&settings.reset_row, &[settings.reset], 130);
                rows.buttons(&settings.reload_row, &[settings.reload], 130);
                rows.buttons(&settings.diagnostics_row, &[settings.diagnostics], 130);
            }
            _ => {}
        }
    }

    /// Whether no other page is visible.
    fn is_alone(&self, page: Page) -> bool {
        self.ui.layout.visible_pages() == [page]
    }

    fn activity(&self, area: Area) -> i32 {
        let list = self.ui.controls.activity;
        let extra = if self.is_alone(Page::Activity) {
            self.extra
        } else {
            0
        };
        let (width, height) = (area.width - 2, self.s(200) + extra);
        self.put(list.0, area.x + 1, area.y + 1, width, height);
        if self.moves.is_some() {
            // SAFETY: Has no requirements.
            let scroll_bar = unsafe { GetSystemMetrics(SM_CXVSCROLL) };
            let time = self.s(70);
            list.set_column_width(0, time);
            list.set_column_width(1, width - time - scroll_bar - self.s(2));
        }
        let bottom = area.y + height + self.s(4);
        self.card(area, bottom, 0, false);
        bottom + self.s(CARD_GAP)
    }

    /// The card of a table, `height` high without its title row. Returns its bottom.
    fn table_card(&self, area: Area, height: i32) -> i32 {
        let head = self.s(TABLE_HEAD);
        let bottom = area.y + head + height;
        self.card(area, bottom, head, false);
        bottom
    }

    /// The title of a table and the table itself, which leaves some room below it.
    fn table(&self, title: Window, title_width: i32, list: Window, area: Area, height: i32) {
        let Area { x, y, width } = area;
        let (top, line) = (y + self.s(7), self.s(22));
        self.put(title, x + self.side, top, title_width, line);
        let top = y + self.s(TABLE_HEAD) + 1;
        self.put(list, x + 1, top, width - 2, height);
    }

    fn inventories(&self, area: Area, table_height: i32) {
        let controls = &self.ui.controls.inventories;
        let list = controls.inventories.list.0;
        let height = table_height - self.s(6);
        let title = self.s(168);
        self.table(controls.inventories_title, title, list, area, height);
        let search = self.side + title + self.s(8);
        let width = area.width - search - self.side;
        let y = area.y + self.s(5);
        self.search(controls.inventory_search, area.x + search, y, width);
    }

    fn items(&self, area: Area, table_height: i32) {
        let controls = &self.ui.controls.inventories;
        let buttons = self.s(LINE + BUTTON + 2 * PADDING);
        let (title, list) = (self.s(48), controls.items.list.0);
        let height = table_height - buttons;
        self.table(controls.items_title, title, list, area, height);
        let (left, inner) = (area.x + self.side, area.width - 2 * self.side);
        let (search, y) = (self.s(150), area.y + self.s(5));
        let of = inner - title - search - self.s(8);
        self.text(controls.items_of, left + title, y, of);
        self.search(controls.item_search, left + inner - search, y, search);

        let gap = self.s(GAP);
        let mut y = area.y + self.s(TABLE_HEAD + PADDING) + height;
        self.text(controls.amount_label, left, y, self.s(84));
        self.field(controls.amount, left + self.s(86), y, self.s(60));
        let start = self.s(154);
        let half = (inner - start - gap) / 2;
        self.button(controls.set_amount, left + start, y, half);
        self.button(controls.delete, left + inner - half, y, half);
        y += self.s(LINE);
        let third = (inner - gap) / 3;
        self.button(controls.repair, left, y, third);
        let all = third + gap;
        self.button(controls.repair_all, left + all, y, inner - all);
    }

    fn catalog(&self, area: Area, table_height: i32) {
        let controls = &self.ui.controls.inventories;
        let (title, list) = (self.s(130), controls.catalog.list.0);
        let height = table_height - self.s(BUTTON + 2 * PADDING);
        self.table(controls.catalog_title, title, list, area, height);
        let left = area.x + self.side;
        let search = title + self.s(8);
        let width = area.width - 2 * self.side - search;
        let y = area.y + self.s(5);
        self.search(controls.catalog_search, left + search, y, width);

        let gap = self.s(GAP);
        let inner = (area.width - 2 * self.side).min(self.s(420));
        let y = area.y + self.s(TABLE_HEAD + PADDING) + height;
        self.text(controls.add_amount_label, left, y, self.s(54));
        self.field(controls.add_amount, left + self.s(56), y, self.s(54));
        let start = self.s(118);
        let add = (inner - start - gap) * 3 / 5;
        self.button(controls.add, left + start, y, add);
        let find = start + add + gap;
        self.button(controls.find, left + find, y, inner - find);
    }

    /// The three tables side by side, or in rows if the window is narrow.
    fn tables(&self, area: Area) -> i32 {
        let gap = self.s(TABLE_GAP);
        let height = self.s(TABLE) + self.extra;
        let third = self.s(200);
        let part = |x, y, width| Area { x, y, width };
        let half = (area.width - gap) / 2;
        let below = |bottom: i32| bottom + gap;
        let (items, catalog, catalog_height, first_width);
        if area.width >= self.s(1060) {
            first_width = (area.width - 2 * gap) * 36 / 100;
            items = part(area.x + first_width + gap, area.y, first_width);
            let left = items.x + first_width + gap;
            catalog = part(left, area.y, area.x + area.width - left);
            catalog_height = height;
        } else {
            let row = self.s(TABLE_HEAD) + height;
            let is_narrow = area.width < self.s(760);
            first_width = if is_narrow { area.width } else { half };
            items = if is_narrow {
                part(area.x, below(area.y + row), area.width)
            } else {
                part(area.x + half + gap, area.y, area.width - half - gap)
            };
            let row = self.s(TABLE_HEAD + TABLE);
            let bottom = if is_narrow {
                items.y + row
            } else {
                area.y + self.s(TABLE_HEAD) + height
            };
            catalog = part(area.x, below(bottom), area.width);
            catalog_height = third;
        }
        // Below the first table it keeps its height.
        let items_height = if items.y == area.y {
            height
        } else {
            self.s(TABLE)
        };
        let first = part(area.x, area.y, first_width);
        self.inventories(first, height);
        self.items(items, items_height);
        self.catalog(catalog, catalog_height);
        self.table_card(first, height);
        self.table_card(items, items_height);
        self.table_card(catalog, catalog_height) + self.s(CARD_GAP)
    }
}

impl Ui {
    fn arrange_panels(&self, window: RECT) {
        let (bar, side) = (self.s(STATUS_BAR), self.s(SIDEBAR));
        let height = (window.bottom - bar).max(0);
        self.bar.move_to(0, window.bottom - bar, window.right, bar);
        self.side.move_to(0, 0, side, height);
        self.content
            .move_to(side, 0, (window.right - side).max(0), height);

        let status = &self.controls.bar;
        let width = (window.right - self.s(2 * MARGIN)).max(0);
        status
            .status
            .move_to(self.s(MARGIN), self.s(9), width, self.s(TEXT));
        status
            .tip
            .set(t("Show the activity"), status.status.client_rect());

        let bar = &self.controls.title;
        let left = self.s(MARGIN);
        bar.title
            .move_to(left, self.s(12), side - left, self.s(BUTTON));
        bar.version
            .move_to(left, self.s(38), side - left, self.s(TEXT));
        for (button, index) in bar.nav.into_iter().zip(0..) {
            let y = self.s(70) + index * self.s(36);
            button.move_to(self.s(8), y, side - self.s(16), self.s(33));
        }
    }

    /// Only one table takes the free height, so that the whole content fits exactly.
    fn has_growing_table(&self) -> bool {
        self.layout.is_visible(Page::Inventories) || self.layout.visible_pages() == [Page::Activity]
    }

    /// Measures everything and sets the scroll bar. Returns the height that is left for a table.
    fn fit_content(&self) -> i32 {
        let mut extra = 0;
        // The scroll bar takes width, so measure again once it shows.
        for _ in 0..2 {
            let content = self.content.client_rect();
            let fixed = Arrangement::new(self, content.right, 0, None).arrange();
            extra = if self.has_growing_table() {
                (content.bottom - fixed).max(0)
            } else {
                0
            };
            self.set_scroll_bar(fixed + extra, content.bottom);
        }
        extra
    }

    fn set_scroll_bar(&self, total: i32, visible: i32) {
        self.layout.content_height.set(total);
        let position = self.layout.scroll.get().min(total - visible).max(0);
        self.layout.scroll.set(position);
        let info = SCROLLINFO {
            cbSize: size_of::<SCROLLINFO>() as u32,
            fMask: SIF_RANGE | SIF_PAGE | SIF_POS,
            nMax: total - 1,
            nPage: visible.max(1) as u32,
            nPos: position,
            ..Default::default()
        };
        // SAFETY: The structure is complete.
        unsafe { SetScrollInfo(self.content.0, SB_VERT, &info, 1) };
    }

    pub fn arrange(&self) {
        const MANY_CONTROLS: i32 = 160;
        let window = self.main.client_rect();
        let is_minimized = window.right <= 0 || window.bottom <= 0;
        if is_minimized || self.layout.is_arranging.replace(true) {
            return;
        }
        // Everything moves at once at the end.
        self.content.set_redraw(false);
        self.arrange_panels(window);
        let extra = self.fit_content();
        for table in self.tables() {
            table.read_columns();
        }
        // SAFETY: The list is passed on through every call and ended once.
        unsafe {
            let moves = BeginDeferWindowPos(MANY_CONTROLS);
            let width = self.content.client_rect().right;
            let arrangement = Arrangement::new(self, width, extra, Some(moves));
            arrangement.arrange();
            let moves = arrangement.moves.map_or(null_mut(), Cell::into_inner);
            if !moves.is_null() {
                EndDeferWindowPos(moves);
            }
        }
        for table in self.tables() {
            table.fit_columns(&self.theme);
        }
        self.show_hints();
        self.content.set_redraw(true);
        self.content.redraw_all(RDW_FRAME | RDW_UPDATENOW);
        self.layout.is_arranging.set(false);
    }

    /// Scrolls until the title of the page is visible.
    pub fn scroll_to_page(&self, page: Page) {
        let tops = self.layout.tops.get();
        let Some(&(_, top)) = tops.iter().find(|(other, _)| *other == page) else {
            return;
        };
        let position = self.scroll_position();
        let visible = position..position + self.content.client_rect().bottom / 2;
        if !visible.contains(&top) {
            self.scroll_to(top);
        }
    }

    pub fn scroll_position(&self) -> i32 {
        self.layout.scroll.get()
    }

    pub fn scroll_to(&self, position: i32) {
        let most = self.layout.content_height.get() - self.content.client_rect().bottom;
        let position = position.min(most).max(0);
        let distance = self.layout.scroll.replace(position) - position;
        if distance == 0 {
            return;
        }
        let info = SCROLLINFO {
            cbSize: size_of::<SCROLLINFO>() as u32,
            fMask: SIF_POS,
            nPos: position,
            ..Default::default()
        };
        // SAFETY: The structure is complete.
        unsafe { SetScrollInfo(self.content.0, SB_VERT, &info, 1) };
        let shift = |rect: &mut RECT| {
            rect.top += distance;
            rect.bottom += distance;
        };
        let layout = &self.layout;
        layout
            .cards
            .update(|cards| cards.iter_mut().for_each(|card| shift(&mut card.rect)));
        layout
            .lines
            .update(|lines| lines.iter_mut().for_each(shift));
        self.content.scroll_content(distance);
    }
}
