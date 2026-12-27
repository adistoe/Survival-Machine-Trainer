//! Places the controls.
//!
//! The window has two panels: the content, which scrolls if the window is too small, and the status
//! bar at the bottom. Controls get their places in `Arrangement`; nothing is placed when they are
//! created.

use std::cell::Cell;
use std::ptr::null_mut;

use windows_sys::Win32::Foundation::RECT;
use windows_sys::Win32::UI::Controls::SetScrollInfo;
use windows_sys::Win32::UI::WindowsAndMessaging::{
    BeginDeferWindowPos, DeferWindowPos, EndDeferWindowPos, GetSystemMetrics, HDWP, SB_VERT,
    SCROLLINFO, SET_WINDOW_POS_FLAGS, SIF_PAGE, SIF_POS, SIF_RANGE, SM_CXVSCROLL, SWP_HIDEWINDOW,
    SWP_NOACTIVATE, SWP_NOMOVE, SWP_NOSIZE, SWP_NOZORDER, SWP_SHOWWINDOW,
};

use super::Ui;
use super::controls::Search;
use super::options::{Kind, OptionInfo};
use super::state::State;
use crate::game::options::Id;
use crate::settings::Settings;
use crate::win::{Combo, Window};

/// The sections below the tables.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Section {
    Player,
    World,
    Activity,
}

impl Section {
    pub const ALL: [Self; 3] = [Self::Player, Self::World, Self::Activity];

    /// Name in the settings
    fn key(self) -> String {
        format!("SectionOpen{}", self as usize)
    }
}

/// A white area.
#[derive(Clone)]
pub struct Card {
    pub rect: RECT,
    /// The height of the title row
    pub head: i32,
    /// The position of a vertical line and its end
    pub divider: Option<(i32, i32)>,
    pub is_notice: bool,
}

pub struct Layout {
    /// The unfolded sections
    open: [Cell<bool>; Section::ALL.len()],
    pub cards: State<Vec<Card>>,
    scroll: Cell<i32>,
    content_height: Cell<i32>,
    is_arranging: Cell<bool>,
}

impl Layout {
    pub fn load(settings: &Settings) -> Self {
        Self {
            open: Section::ALL.map(|section| Cell::new(settings.flag(&section.key(), true))),
            cards: State::default(),
            scroll: Cell::new(0),
            content_height: Cell::new(0),
            is_arranging: Cell::new(false),
        }
    }

    pub fn is_open(&self, section: Section) -> bool {
        self.open[section as usize].get()
    }
}

/// Options with a place of their own.
fn is_placed_apart(option: &OptionInfo) -> bool {
    matches!(option.id, Id::Calm | Id::FreezeTime | Id::Weather)
}

fn div_ceil(a: i32, b: i32) -> i32 {
    (a + b - 1) / b
}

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
    margin: i32,
    /// Inside a card
    padding: i32,
    gap: i32,
    /// The title row of a table
    head: i32,
    /// The height of a button
    row: i32,
}

impl<'a> Arrangement<'a> {
    fn new(ui: &'a Ui, panel: i32, moves: Option<HDWP>) -> Self {
        Self {
            ui,
            moves: moves.map(Cell::new),
            panel,
            margin: ui.s(16),
            padding: ui.s(18),
            gap: ui.s(14),
            head: ui.s(50),
            row: ui.s(34),
        }
    }

    fn s(&self, size: i32) -> i32 {
        self.ui.s(size)
    }

    /// The width between the margins.
    fn inner(&self) -> i32 {
        self.panel - 2 * self.margin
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

    fn put_search(&self, search: Search, x: i32, y: i32, width: i32, height: i32) {
        self.put(search.field, x, y, width, height);
        let flags = if search.has_text() {
            SWP_SHOWWINDOW
        } else {
            SWP_HIDEWINDOW
        };
        let place = (
            x + width - self.s(21),
            y + self.s(3),
            self.s(18),
            height - self.s(6),
        );
        self.defer(search.cross, place, flags);
    }

    /// The height of a drop-down list includes its open list.
    fn put_combo(&self, combo: Combo, x: i32, y: i32, width: i32) {
        self.put(combo.0, x, y, width, self.s(200));
    }

    fn hide(&self, window: Window) {
        let flags = SWP_NOMOVE | SWP_NOSIZE | SWP_HIDEWINDOW;
        self.defer(window, (0, 0, 0, 0), flags);
    }

    /// Everything from top to bottom. Returns the height. The table of the inventories gets the
    /// given height; the others leave room for their buttons.
    fn arrange(&self, table_height: i32) -> i32 {
        let is_measuring = self.moves.is_none();
        let top = if is_measuring {
            0
        } else {
            -self.ui.layout.scroll.get()
        };
        let mut cards = Vec::new();
        let mut y = self.title_bar(top);
        y = self.notice(y, &mut cards);
        y = self.tables(y, table_height, &mut cards);
        for section in Section::ALL {
            y = self.section(y, section, &mut cards);
        }
        if !is_measuring {
            self.ui.layout.cards.set(cards);
        }
        y + self.s(4) - top
    }

    fn title_bar(&self, y: i32) -> i32 {
        let bar = &self.ui.controls.title;
        let mut x = self.panel - self.margin;
        for button in [bar.reload, bar.diagnostics, bar.refresh] {
            x -= self.s(110);
            self.put(button, x, y + self.s(20), self.s(110), self.row);
            x -= self.s(8);
        }
        x -= self.s(142);
        self.put_combo(bar.language, x, y + self.s(24), self.s(136));
        if self.panel >= self.s(960) {
            x -= self.s(66);
            let (width, height) = (self.s(60), self.s(20));
            self.put(bar.language_label, x, y + self.s(28), width, height);
        } else {
            // No room for the label in a narrow window
            self.hide(bar.language_label);
        }
        let width = x - self.margin - self.s(12);
        let title = self.margin + self.s(2);
        self.put(bar.title, title, y + self.s(12), width, self.s(32));
        let version = self.margin + self.s(3);
        self.put(bar.version, version, y + self.s(44), width, self.s(18));
        y + self.s(74)
    }

    /// Tells guests why something is greyed out.
    fn notice(&self, y: i32, cards: &mut Vec<Card>) -> i32 {
        let notice = self.ui.controls.notice;
        if self.ui.options.guest.get().is_none() {
            self.hide(notice);
            return y;
        }
        let height = self.s(40);
        cards.push(Card {
            rect: RECT {
                left: self.margin,
                top: y,
                right: self.panel - self.margin,
                bottom: y + height,
            },
            head: height,
            divider: None,
            is_notice: true,
        });
        let width = self.inner() - 2 * self.padding;
        let x = self.margin + self.padding;
        self.put(notice, x, y + self.s(11), width, self.s(20));
        y + height + self.gap
    }

    fn table_card(&self, area: Area, table_height: i32) -> Card {
        let Area { x, y, width } = area;
        Card {
            rect: RECT {
                left: x,
                top: y,
                right: x + width,
                bottom: y + self.head + table_height,
            },
            head: self.head,
            divider: None,
            is_notice: false,
        }
    }

    fn inventories(&self, area: Area, table_height: i32) {
        let controls = &self.ui.controls.inventories;
        let Area { x, y, width } = area;
        let title = x + self.padding;
        let (top, height) = (y + self.s(14), self.s(24));
        self.put(controls.inventories_title, title, top, self.s(186), height);
        let search = self.s(210);
        self.put_search(
            controls.inventory_search,
            x + search,
            y + self.s(13),
            width - search - self.padding,
            height,
        );
        self.put(
            controls.inventories.list.0,
            x + 1,
            y + self.head + 1,
            width - 2,
            table_height - self.s(8),
        );
    }

    fn items(&self, area: Area, table_height: i32) {
        let controls = &self.ui.controls.inventories;
        let Area { x, y, width } = area;
        let buttons = self.s(108);
        let (left, inner) = (x + self.padding, width - 2 * self.padding);
        let title = self.s(60);
        self.put(
            controls.items_title,
            left,
            y + self.s(14),
            title,
            self.s(24),
        );
        self.put(
            controls.items_of,
            left + self.s(64),
            y + self.s(18),
            inner - self.s(222),
            self.s(18),
        );
        self.put_search(
            controls.item_search,
            left + inner - self.s(150),
            y + self.s(13),
            self.s(150),
            self.s(24),
        );
        self.put(
            controls.items.list.0,
            x + 1,
            y + self.head + 1,
            width - 2,
            table_height - buttons,
        );

        let mut y = y + self.head + table_height - buttons + self.s(16);
        let gap = self.s(8);
        let half = (inner - self.s(182) - gap) / 2;
        let label = (self.s(96), self.s(20));
        self.put(controls.amount_label, left, y + gap, label.0, label.1);
        let field = left + self.s(98);
        self.put(
            controls.amount,
            field,
            y + self.s(5),
            self.s(74),
            self.s(24),
        );
        self.put(controls.set_amount, left + self.s(182), y, half, self.row);
        self.put(
            controls.delete,
            left + self.s(190) + half,
            y,
            inner - self.s(190) - half,
            self.row,
        );
        y += self.row + gap;
        let third = (inner - gap) / 3;
        self.put(controls.repair, left, y, third, self.row);
        self.put(
            controls.repair_all,
            left + third + gap,
            y,
            inner - third - gap,
            self.row,
        );
    }

    fn catalog(&self, area: Area, table_height: i32, search: i32) {
        let controls = &self.ui.controls.inventories;
        let Area { x, y, width } = area;
        let buttons = self.s(66);
        let left = x + self.padding;
        self.put(
            controls.catalog_title,
            left,
            y + self.s(14),
            self.s(130),
            self.s(24),
        );
        self.put_search(
            controls.catalog_search,
            x + search,
            y + self.s(13),
            width - search - self.padding,
            self.s(24),
        );
        self.put(
            controls.catalog.list.0,
            x + 1,
            y + self.head + 1,
            width - 2,
            table_height - buttons,
        );

        let inner = (width - 2 * self.padding).min(self.s(420));
        let y = y + self.head + table_height - buttons + self.s(16);
        let half = (inner - self.s(144) - self.s(8)) / 2;
        let label = (self.s(60), self.s(20));
        self.put(
            controls.add_amount_label,
            left,
            y + self.s(8),
            label.0,
            label.1,
        );
        self.put(
            controls.add_amount,
            left + self.s(62),
            y + self.s(5),
            self.s(72),
            self.s(24),
        );
        self.put(controls.add, left + self.s(144), y, half, self.row);
        self.put(
            controls.find,
            left + self.s(152) + half,
            y,
            inner - self.s(152) - half,
            self.row,
        );
    }

    /// Three cards side by side, or the third one below the others in a narrow window.
    fn tables(&self, y: i32, table_height: i32, cards: &mut Vec<Card>) -> i32 {
        let is_wide = self.panel >= self.s(1080);
        let (inner, gap) = (self.inner(), self.gap);
        let width = if is_wide {
            (inner - 2 * gap) * 36 / 100
        } else {
            (inner - gap) / 2
        };
        let first = Area {
            x: self.margin,
            y,
            width,
        };
        let second = Area {
            x: first.x + width + gap,
            ..first
        };
        self.inventories(first, table_height);
        self.items(second, table_height);
        cards.push(self.table_card(first, table_height));
        cards.push(self.table_card(second, table_height));
        let below = y + self.head + table_height + gap;
        let (third, height, search) = if is_wide {
            let area = Area {
                x: second.x + width + gap,
                width: inner - 2 * gap - 2 * width,
                y,
            };
            (area, table_height, self.s(152))
        } else {
            let area = Area {
                x: self.margin,
                y: below,
                width: inner,
            };
            (area, self.s(290), self.s(210))
        };
        self.catalog(third, height, search);
        cards.push(self.table_card(third, height));
        third.y + self.head + height + gap
    }

    fn main_action(&self, title: Window, hint: Window, button: Window, area: Area) {
        let Area { x, y, width } = area;
        self.put(title, x, y, width, self.s(22));
        self.put(hint, x, y + self.s(26), width, self.s(20));
        let button_width = self.s(210).min(width);
        self.put(button, x, y + self.s(54), button_width, self.s(36));
    }

    /// Button and number are next to "Kill all zombies" if there is room, otherwise below the types.
    fn spawning(&self, area: Area) -> i32 {
        let controls = &self.ui.controls.world;
        let Area { x, y, width } = area;
        let columns = (width / self.s(145)).clamp(1, 4);
        let column = width / columns;
        let count = controls.zombie_types.len() as i32;
        for (index, check) in (0..).zip(controls.zombie_types) {
            let left = x + index % columns * column;
            let top = y + index / columns * self.s(28);
            self.put(check, left, top, column - self.s(6), self.s(24));
        }
        let mut end = y + div_ceil(count, columns) * self.s(28) + self.s(6);
        let is_beside = width >= self.s(560);
        let (left, top) = if is_beside {
            (x + self.s(218), y - self.s(50))
        } else {
            (x, end)
        };
        self.put(controls.spawn, left, top, self.s(190), self.s(36));
        let label = left + self.s(202);
        self.put(
            controls.spawn_label,
            label,
            top + self.s(9),
            self.s(60),
            self.s(20),
        );
        let count = left + self.s(264);
        self.put(
            controls.spawn_count,
            count,
            top + self.s(6),
            self.s(54),
            self.s(24),
        );
        if !is_beside {
            end += self.s(44);
        }
        if let Some(calm) = self.ui.controls.option(Id::Calm) {
            self.put(calm.field, x, end + self.s(2), width, self.s(24));
        }
        end + self.s(34)
    }

    /// Check boxes or numbers of a section, in as many columns as fit.
    fn options(&self, section: Section, are_checks: bool, area: Area) -> i32 {
        let Area { x, y, width } = area;
        // Three numbers have to fit into the left half.
        let (label, most) = match section {
            Section::World => (self.s(114), 3),
            Section::Player | Section::Activity => (self.s(132), 5),
        };
        let (row, least) = if are_checks {
            (self.s(28), self.s(250))
        } else {
            (self.s(34), label + self.s(74))
        };
        let columns = (width / least).clamp(1, most);
        let column = width / columns;
        let options = self.ui.controls.options().filter(|(option, _)| {
            option.section == section && option.is_check() == are_checks && !is_placed_apart(option)
        });
        let mut count = 0;
        for (index, (option, controls)) in (0..).zip(options) {
            count = index + 1;
            let (left, top) = (x + index % columns * column, y + index / columns * row);
            if matches!(option.kind, Kind::Check) {
                self.put(controls.field, left, top, column - self.s(8), self.s(24));
                continue;
            }
            let text = top + self.s(6);
            if let Some(control) = controls.label {
                self.put(control, left, text, label - self.s(2), self.s(20));
            }
            let field = left + label;
            self.put(
                controls.field,
                field,
                top + self.s(2),
                self.s(50),
                self.s(24),
            );
            if let Some(unit) = controls.unit {
                self.put(unit, field + self.s(54), text, self.s(18), self.s(20));
            }
        }
        if count == 0 {
            return y;
        }
        y + div_ceil(count, columns) * row + self.s(6)
    }

    fn player_action(&self, button: Window, hint: Window, area: Area) -> i32 {
        let Area { x, y, width } = area;
        self.put(button, x, y + self.s(2), self.s(240), self.s(36));
        let left = self.s(254);
        self.put(hint, x + left, y + self.s(11), width - left, self.s(20));
        y + self.s(44)
    }

    fn player_section(&self, mut area: Area) -> i32 {
        let controls = &self.ui.controls.player;
        area.y = self.options(Section::Player, true, area);
        area.y = self.options(Section::Player, false, area);
        area.y = self.player_action(controls.teleport, controls.teleport_hint, area);
        self.player_action(controls.blueprints, controls.blueprints_hint, area)
    }

    /// The weather is in the right half if there is room, otherwise below the time.
    fn time_and_weather(&self, area: Area, right: i32) -> i32 {
        let controls = &self.ui.controls.world;
        let Area { x, mut y, width } = area;
        let label = (self.s(84), self.s(20));
        self.put(controls.time_label, x, y + self.s(8), label.0, label.1);
        let mut left = x + self.s(86);
        for button in controls.times {
            self.put(button, left, y, self.s(86), self.row);
            left += self.s(92);
        }
        let top = y + self.s(5);
        self.put(
            controls.middle,
            left + self.s(8),
            top,
            self.s(112),
            self.s(24),
        );
        if let Some(freeze) = self.ui.controls.option(Id::FreezeTime) {
            let left = left + self.s(122);
            self.put(freeze.field, left, top, self.s(126), self.s(24));
        }
        let is_beside = width >= self.s(612);
        if !is_beside {
            y += self.s(42);
        }
        let left = if is_beside { right } else { x };
        if let Some(weather) = self.ui.controls.option(Id::Weather) {
            if let Some(control) = weather.label {
                self.put(control, left, y + self.s(8), label.0, label.1);
            }
            let combo = Combo(weather.field);
            self.put_combo(combo, left + self.s(86), y + self.s(5), self.s(206));
        }
        y + self.s(42)
    }

    fn world_section(&self, y: i32, card: &mut Card) -> i32 {
        let controls = &self.ui.controls.world;
        let half = self.inner() / 2;
        let mut left = Area {
            x: self.margin + self.padding,
            y,
            width: half - 2 * self.padding,
        };
        let mut right = Area {
            x: left.x + half,
            ..left
        };
        self.main_action(
            controls.machine_title,
            controls.machine_hint,
            controls.machine,
            left,
        );
        self.main_action(
            controls.zombies_title,
            controls.zombies_hint,
            controls.kill_all,
            right,
        );
        left.y += self.s(104);
        right.y = left.y;
        let spawning = self.spawning(right);
        left.y = self.options(Section::World, true, left);
        left.y = self.options(Section::World, false, left).max(spawning);
        card.divider = Some((self.margin + half, left.y - self.s(4)));
        left.y += self.s(8);
        self.time_and_weather(left, right.x)
    }

    /// The list fills the card below its title.
    fn activity_section(&self, y: i32) -> i32 {
        let list = self.ui.controls.activity;
        let (width, height) = (self.inner() - 2, self.s(150));
        self.put(list.0, self.margin + 1, y, width, height);
        if self.moves.is_some() {
            // SAFETY: Has no requirements.
            let scroll_bar = unsafe { GetSystemMetrics(SM_CXVSCROLL) };
            let time = self.s(70);
            list.set_column_width(0, time);
            list.set_column_width(1, width - time - scroll_bar - self.s(2));
        }
        y + height
    }

    fn section(&self, y: i32, section: Section, cards: &mut Vec<Card>) -> i32 {
        let head = self.s(48);
        let mut card = Card {
            rect: RECT {
                left: self.margin,
                top: y,
                right: self.panel - self.margin,
                bottom: y + head,
            },
            head,
            divider: None,
            is_notice: false,
        };
        let title = self.ui.controls.heads[section as usize];
        self.put(title, self.margin + 1, y + 1, self.inner() - 2, head - 2);
        let mut y = y + head;
        if self.ui.layout.is_open(section) {
            y += self.s(14);
            y = match section {
                Section::Player => self.player_section(Area {
                    x: self.margin + self.padding,
                    y,
                    width: self.inner() - 2 * self.padding,
                }),
                Section::World => self.world_section(y, &mut card),
                Section::Activity => self.activity_section(card.rect.bottom + 1),
            };
            y += self.s(8);
            card.rect.bottom = y;
        } else {
            for &control in &self.ui.controls.groups.sections[section as usize] {
                self.hide(control);
            }
        }
        cards.push(card);
        y + self.s(12)
    }
}

impl Ui {
    fn arrange_panels(&self, window: RECT) {
        let bar = self.s(46);
        self.bar.move_to(0, window.bottom - bar, window.right, bar);
        let height = (window.bottom - bar).max(0);
        self.content.move_to(0, 0, window.right, height);
        let controls = &self.controls.bar;
        let width = window.right - self.s(240);
        controls
            .status
            .move_to(self.s(18), self.s(14), width, self.s(20));
        let reset = window.right - self.s(206);
        controls
            .reset
            .move_to(reset, self.s(8), self.s(190), self.s(30));
    }

    /// Measures everything and sets the scroll bar. Returns the height of the table of the
    /// inventories, which fills the free space.
    fn fit_content(&self) -> i32 {
        let mut table_height = 0;
        // The scroll bar takes width, so measure again once it shows.
        for _ in 0..2 {
            let content = self.content.client_rect();
            let fixed = Arrangement::new(self, content.right, None).arrange(0);
            table_height = (content.bottom - fixed).max(self.s(230));
            self.set_scroll_bar(fixed + table_height, content.bottom);
        }
        table_height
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
        const MANY_CONTROLS: i32 = 140;
        let window = self.main.client_rect();
        let is_minimized = window.right <= 0 || window.bottom <= 0;
        if is_minimized || self.layout.is_arranging.replace(true) {
            return;
        }
        self.arrange_panels(window);
        let table_height = self.fit_content();
        for table in self.tables() {
            table.read_columns();
        }
        // SAFETY: The list is passed on through every call and ended once.
        unsafe {
            let moves = BeginDeferWindowPos(MANY_CONTROLS);
            let arrangement = Arrangement::new(self, self.content.client_rect().right, Some(moves));
            arrangement.arrange(table_height);
            let moves = arrangement.moves.map_or(null_mut(), Cell::into_inner);
            if !moves.is_null() {
                EndDeferWindowPos(moves);
            }
        }
        for table in self.tables() {
            table.fit_columns(&self.theme);
        }
        self.content.redraw_all(0);
        self.layout.is_arranging.set(false);
    }

    pub fn toggle_section(&self, section: Section) {
        let open = &self.layout.open[section as usize];
        open.set(!open.get());
        self.settings.set_flag(&section.key(), open.get());
        self.arrange();
    }

    pub fn scroll_position(&self) -> i32 {
        self.layout.scroll.get()
    }

    pub fn scroll_to(&self, position: i32) {
        let most = self.layout.content_height.get() - self.content.client_rect().bottom;
        let position = position.min(most).max(0);
        if self.layout.scroll.replace(position) != position {
            self.arrange();
        }
    }
}
