//! Places the controls.
//!
//! The window has two panels: the content, which scrolls if the window is too small, and the status
//! bar at the bottom. Controls get their places in `Arrangement`; nothing is placed when they are
//! created.

use std::cell::Cell;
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
use super::controls::{OptionControls, Search};
use super::options::OptionInfo;
use super::state::State;
use crate::game::options::Id;
use crate::settings::Settings;
use crate::win::gdi::WindowCanvas;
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

/// An area with a title row.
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

// Sizes in pixels at 100 %
/// Around the cards
const MARGIN: i32 = 10;
/// Between two cards
const CARD_GAP: i32 = 6;
/// Left and right of the content of a card
const SIDE: i32 = 12;
/// Above and below the content of a card
const PADDING: i32 = 8;
/// The title row of a table
const TABLE_HEAD: i32 = 36;
/// The height of a button
const ROW: i32 = 26;
/// From one row of controls to the next
const LINE: i32 = 30;
/// From one switch to the next
const CHECK: i32 = 22;
const TEXT: i32 = 18;
/// A field for a number with its unit
const NUMBER: i32 = 72;
/// Between two buttons
const GAP: i32 = 6;
const STATUS_BAR: i32 = 34;

fn div_ceil(a: i32, b: i32) -> i32 {
    (a + b - 1) / b
}

/// A column of options.
#[derive(Debug, PartialEq, Eq)]
struct Column {
    left: i32,
    width: i32,
    /// The width of the labels in front of the numbers
    label: i32,
}

/// Distributes switches and labels with numbers over as many columns as fit. What is left of the
/// width is shared equally.
fn fit_columns(
    (switches, labels): (&[i32], &[i32]),
    number: i32,
    gap: i32,
    width: i32,
) -> Vec<Column> {
    const MOST: usize = 6;
    let widest = |all: &[i32], column, count| {
        let column = all.iter().skip(column).step_by(count);
        column.copied().max().unwrap_or(0)
    };
    let columns = |count: usize| -> Vec<Column> {
        (0..count)
            .map(|column| {
                let label = widest(labels, column, count);
                Column {
                    left: 0,
                    width: widest(switches, column, count).max(label + number),
                    label,
                }
            })
            .collect()
    };
    let needed = |columns: &[Column]| {
        let widths: i32 = columns.iter().map(|column| column.width).sum();
        widths + gap * (columns.len() as i32 - 1)
    };
    let mut columns = (2..=MOST)
        .rev()
        .map(columns)
        .find(|columns| needed(columns) <= width)
        .unwrap_or_else(|| columns(1));
    let spare = (width - needed(&columns)).max(0) / columns.len() as i32;
    let mut left = 0;
    for column in &mut columns {
        column.left = left;
        left += column.width + gap + spare;
    }
    columns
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
    /// Left and right inside a card
    side: i32,
}

impl<'a> Arrangement<'a> {
    fn new(ui: &'a Ui, panel: i32, moves: Option<HDWP>) -> Self {
        Self {
            ui,
            moves: moves.map(Cell::new),
            panel,
            margin: ui.s(MARGIN),
            side: ui.s(SIDE),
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

    /// A button in a row that starts at `y`.
    fn button(&self, window: Window, x: i32, y: i32, width: i32) {
        self.put(window, x, y, width, self.s(ROW));
    }

    /// A text in a row that starts at `y`.
    fn text(&self, window: Window, x: i32, y: i32, width: i32) {
        self.put(window, x, y + self.s(5), width, self.s(TEXT));
    }

    /// A switch in a row that starts at `y`.
    fn check(&self, window: Window, x: i32, y: i32, width: i32) {
        self.put(window, x, y + self.s(3), width, self.s(20));
    }

    /// An input field in a row that starts at `y`.
    fn field(&self, window: Window, x: i32, y: i32, width: i32) {
        self.put(window, x, y + self.s(2), width, self.s(22));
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

    /// A drop-down list in a row that starts at `y`. The height includes the open list.
    fn combo(&self, combo: Combo, x: i32, y: i32, width: i32) {
        self.put(combo.0, x, y + self.s(1), width, self.s(200));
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
        y + self.s(2) - top
    }

    fn title_bar(&self, top: i32) -> i32 {
        let bar = &self.ui.controls.title;
        let y = top + self.s(6);
        let mut right = self.panel - self.margin;
        for button in [bar.reload, bar.diagnostics] {
            right -= self.s(100);
            self.button(button, right, y, self.s(100));
            right -= self.s(GAP);
        }
        right -= self.s(136);
        self.combo(bar.language, right, y, self.s(136));
        if self.panel >= self.s(960) {
            right -= self.s(66);
            self.text(bar.language_label, right, y, self.s(60));
        } else {
            // No room for the label in a narrow window
            self.hide(bar.language_label);
        }
        let title = {
            let screen = WindowCanvas::new(self.ui.content);
            let _font = screen.canvas.select(&self.ui.theme.title);
            screen.canvas.text_size(&bar.title.text()).cx + self.s(4)
        };
        let left = self.margin + self.s(2);
        self.put(bar.title, left, y, title, self.s(ROW));
        let version = left + title + self.s(8);
        let width = right - version - self.s(12);
        self.put(bar.version, version, y + self.s(7), width, self.s(TEXT));
        y + self.s(ROW + 6)
    }

    /// Tells guests why something is greyed out.
    fn notice(&self, y: i32, cards: &mut Vec<Card>) -> i32 {
        let notice = self.ui.controls.notice;
        if self.ui.options.guest.get().is_none() {
            self.hide(notice);
            return y;
        }
        let height = self.s(28);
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
        let width = self.inner() - 2 * self.side;
        self.text(notice, self.margin + self.side, y, width);
        y + height + self.s(CARD_GAP)
    }

    fn table_card(&self, area: Area, table_height: i32) -> Card {
        let Area { x, y, width } = area;
        let head = self.s(TABLE_HEAD);
        Card {
            rect: RECT {
                left: x,
                top: y,
                right: x + width,
                bottom: y + head + table_height,
            },
            head,
            divider: None,
            is_notice: false,
        }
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
        let buttons = self.s(LINE + ROW + 2 * PADDING);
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
        let height = table_height - self.s(ROW + 2 * PADDING);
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

    /// Three cards side by side, or the third one below the others in a narrow window.
    fn tables(&self, y: i32, table_height: i32, cards: &mut Vec<Card>) -> i32 {
        let is_wide = self.panel >= self.s(1080);
        let (inner, gap) = (self.inner(), self.s(CARD_GAP));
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
        let head = self.s(TABLE_HEAD);
        let (third, height) = if is_wide {
            let area = Area {
                x: second.x + width + gap,
                width: inner - 2 * gap - 2 * width,
                y,
            };
            (area, table_height)
        } else {
            let area = Area {
                x: self.margin,
                y: y + head + table_height + gap,
                width: inner,
            };
            (area, self.s(200))
        };
        self.catalog(third, height);
        cards.push(self.table_card(third, height));
        third.y + head + height + gap
    }

    /// The hint is next to the title if there is room, otherwise below it.
    fn main_action(&self, title: Window, hint: Window, button: Window, area: Area) -> i32 {
        let Area { x, mut y, width } = area;
        let height = self.s(TEXT);
        let beside = self.s(72);
        if width >= self.s(480) {
            self.put(title, x, y, beside, height);
            self.put(hint, x + beside, y, width - beside, height);
        } else {
            self.put(title, x, y, width, height);
            y += self.s(TEXT + 2);
            self.put(hint, x, y, width, height);
        }
        y += self.s(TEXT + 4);
        self.button(button, x, y, self.s(180));
        y + self.s(LINE)
    }

    /// Button and number are next to "Kill all zombies" if there is room, otherwise below the types.
    fn spawning(&self, area: Area) -> i32 {
        let controls = &self.ui.controls.world;
        let Area { x, y, width } = area;
        let columns = (width / self.s(125)).clamp(1, 4);
        let column = width / columns;
        let count = controls.zombie_types.len() as i32;
        for (index, check) in (0..).zip(controls.zombie_types) {
            let left = x + index % columns * column;
            let top = y + index / columns * self.s(CHECK);
            self.check(check, left, top, column - self.s(6));
        }
        let mut end = y + div_ceil(count, columns) * self.s(CHECK) + self.s(4);
        let is_beside = width >= self.s(480);
        let (left, top) = if is_beside {
            (x + self.s(180 + GAP), y - self.s(LINE))
        } else {
            (x, end)
        };
        self.button(controls.spawn, left, top, self.s(160));
        self.text(controls.spawn_label, left + self.s(172), top, self.s(54));
        self.field(controls.spawn_count, left + self.s(228), top, self.s(50));
        if !is_beside {
            end += self.s(LINE);
        }
        if let Some(calm) = self.ui.controls.option(Id::Calm) {
            self.check(calm.field, x, end, width);
        }
        end + self.s(ROW)
    }

    /// The options of a section without those that have a place of their own.
    fn section_options(
        &self,
        section: Section,
        are_checks: bool,
    ) -> impl Iterator<Item = &'a OptionControls> {
        let options = self.ui.controls.options().filter(move |(option, _)| {
            option.section == section && option.is_check() == are_checks && !is_placed_apart(option)
        });
        options.map(|(_, controls)| controls)
    }

    /// As many columns as fit, each as wide as its longest text needs. Switches and numbers share
    /// them.
    fn columns(&self, section: Section, width: i32) -> Vec<Column> {
        let switches: Vec<i32> = self
            .section_options(section, true)
            .map(|controls| self.ui.switch_width(controls.field))
            .collect();
        let labels: Vec<i32> = self
            .section_options(section, false)
            .filter_map(|controls| controls.label)
            .map(|label| self.ui.text_size(&label.text()).cx + self.s(10))
            .collect();
        let widths = (&switches[..], &labels[..]);
        fit_columns(widths, self.s(NUMBER), self.s(14), width)
    }

    /// Switches or numbers of a section.
    fn options(&self, section: Section, are_checks: bool, area: Area) -> i32 {
        let Area { x, y, width } = area;
        let row = self.s(if are_checks { CHECK } else { LINE });
        let columns = self.columns(section, width);
        let mut count = 0;
        for (index, controls) in self.section_options(section, are_checks).enumerate() {
            count = index as i32 + 1;
            let column = &columns[index % columns.len()];
            let (left, top) = (x + column.left, y + (index / columns.len()) as i32 * row);
            if are_checks {
                self.check(controls.field, left, top, column.width);
                continue;
            }
            if let Some(control) = controls.label {
                self.text(control, left, top, column.label - self.s(2));
            }
            let field = left + column.label;
            self.field(controls.field, field, top, self.s(50));
            if let Some(unit) = controls.unit {
                self.text(unit, field + self.s(54), top, self.s(18));
            }
        }
        if count == 0 {
            return y;
        }
        y + div_ceil(count, columns.len() as i32) * row + self.s(4)
    }

    fn player_action(&self, button: Window, hint: Window, area: Area) {
        let Area { x, y, width } = area;
        self.button(button, x, y, self.s(210));
        let left = self.s(220);
        self.text(hint, x + left, y, width - left);
    }

    /// The two buttons are side by side if there is room.
    fn player_section(&self, mut area: Area) -> i32 {
        let controls = &self.ui.controls.player;
        area.y = self.options(Section::Player, true, area);
        area.y = self.options(Section::Player, false, area);
        let mut second = area;
        if area.width >= self.s(1160) {
            area.width /= 2;
            second.x += area.width;
            second.width -= area.width;
        } else {
            second.y += self.s(LINE);
        }
        self.player_action(controls.teleport, controls.teleport_hint, area);
        self.player_action(controls.blueprints, controls.blueprints_hint, second);
        second.y + self.s(ROW)
    }

    /// The weather is next to the time if there is room, otherwise below it.
    fn time_and_weather(&self, area: Area, middle: i32) -> i32 {
        let controls = &self.ui.controls.world;
        let Area { x, mut y, width } = area;
        let label = self.s(84);
        self.text(controls.time_label, x, y, label);
        let mut left = x + label;
        for button in controls.times {
            self.button(button, left, y, self.s(84));
            left += self.s(84 + GAP);
        }
        left += self.s(6);
        let switch = self.ui.switch_width(controls.middle);
        self.check(controls.middle, left, y, switch);
        left += switch + self.s(12);
        if let Some(freeze) = self.ui.controls.option(Id::FreezeTime) {
            let switch = self.ui.switch_width(freeze.field);
            self.check(freeze.field, left, y, switch);
            left += switch;
        }
        left = middle.max(left + self.s(12));
        let list = self.s(206);
        if left + label + list > x + width {
            y += self.s(LINE);
            left = x;
        }
        if let Some(weather) = self.ui.controls.option(Id::Weather) {
            if let Some(control) = weather.label {
                self.text(control, left, y, label);
            }
            self.combo(Combo(weather.field), left + label, y, list);
        }
        y + self.s(ROW)
    }

    fn world_section(&self, area: Area, card: &mut Card) -> i32 {
        let controls = &self.ui.controls.world;
        let half = self.inner() / 2;
        let mut left = Area {
            width: half - 2 * self.side,
            ..area
        };
        let mut right = Area {
            x: left.x + half,
            ..left
        };
        left.y = self.main_action(
            controls.machine_title,
            controls.machine_hint,
            controls.machine,
            left,
        );
        right.y = self.main_action(
            controls.zombies_title,
            controls.zombies_hint,
            controls.kill_all,
            right,
        );
        let spawning = self.spawning(right);
        left.y = self.options(Section::World, true, left);
        let y = self.options(Section::World, false, left).max(spawning);
        card.divider = Some((self.margin + half, y - self.s(4)));
        self.time_and_weather(Area { y, ..area }, right.x)
    }

    /// The list fills the card below its title.
    fn activity_section(&self, y: i32) -> i32 {
        let list = self.ui.controls.activity;
        let (width, height) = (self.inner() - 2, self.s(124));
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
        let head = self.s(30);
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
        if self.ui.layout.is_open(section) {
            let area = Area {
                x: self.margin + self.side,
                y: y + head + self.s(PADDING),
                width: self.inner() - 2 * self.side,
            };
            card.rect.bottom = match section {
                Section::Player => self.player_section(area) + self.s(PADDING),
                Section::World => self.world_section(area, &mut card) + self.s(PADDING),
                Section::Activity => self.activity_section(y + head + 1) + self.s(4),
            };
        } else {
            for &control in &self.ui.controls.groups.sections[section as usize] {
                self.hide(control);
            }
        }
        let bottom = card.rect.bottom;
        cards.push(card);
        bottom + self.s(CARD_GAP)
    }
}

impl Ui {
    fn arrange_panels(&self, window: RECT) {
        let bar = self.s(STATUS_BAR);
        self.bar.move_to(0, window.bottom - bar, window.right, bar);
        let height = (window.bottom - bar).max(0);
        self.content.move_to(0, 0, window.right, height);
        let controls = &self.controls.bar;
        let width = window.right - self.s(224);
        controls
            .status
            .move_to(self.s(SIDE), self.s(9), width, self.s(TEXT));
        let reset = window.right - self.s(200);
        controls
            .reset
            .move_to(reset, self.s(4), self.s(190), self.s(ROW));
    }

    /// Measures everything and sets the scroll bar. Returns the height of the table of the
    /// inventories, which fills the free space.
    fn fit_content(&self) -> i32 {
        let mut table_height = 0;
        // The scroll bar takes width, so measure again once it shows.
        for _ in 0..2 {
            let content = self.content.client_rect();
            let fixed = Arrangement::new(self, content.right, None).arrange(0);
            table_height = (content.bottom - fixed).max(self.s(220));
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
        // Everything moves at once at the end.
        self.content.set_redraw(false);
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
        self.content.set_redraw(true);
        self.content.redraw_all(RDW_FRAME | RDW_UPDATENOW);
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
        self.layout.cards.update(|cards| {
            for card in cards {
                card.rect.top += distance;
                card.rect.bottom += distance;
                if let Some((_, end)) = &mut card.divider {
                    *end += distance;
                }
            }
        });
        self.content.scroll_content(distance);
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn lefts(width: i32) -> Vec<i32> {
        let columns = fit_columns((&[50, 90, 50], &[30, 30, 30, 40]), 20, 10, width);
        columns.iter().map(|column| column.left).collect()
    }

    #[test]
    fn columns() {
        // 50 + 90 + 50 + 60 with three gaps
        assert_eq!(lefts(280), [0, 60, 160, 220]);
        // The fourth number is below the first switch, which makes this column wider.
        assert_eq!(lefts(279), [0, 89, 208]);
        assert_eq!(lefts(100), [0]);
        assert_eq!(lefts(10), [0]);
    }

    #[test]
    fn labels_are_as_wide_as_needed() {
        let columns = fit_columns((&[50, 90], &[30, 30, 40]), 20, 10, 160);
        let labels: Vec<i32> = columns.iter().map(|column| column.label).collect();
        assert_eq!(labels, [40, 30]);
        assert_eq!(columns[0].width, 60);
    }
}
