//! The controls of the window. They get their places from the layout.

use std::collections::BTreeSet;
use std::ops::Deref;
use std::ptr::null;

use trainer_common::wide::wide;
use windows_sys::Win32::Foundation::HINSTANCE;
use windows_sys::Win32::System::SystemServices::{
    SS_ENDELLIPSIS, SS_LEFT, SS_NOPREFIX, SS_NOTIFY, SS_OWNERDRAW,
};
use windows_sys::Win32::UI::Controls::{
    EM_SETLIMITTEXT, EM_SETMARGINS, LVS_EX_DOUBLEBUFFER, LVS_EX_FULLROWSELECT, LVS_EX_INFOTIP,
    LVS_EX_LABELTIP, LVS_NOSORTHEADER, LVS_REPORT, LVS_SHOWSELALWAYS, LVS_SINGLESEL, WC_LISTVIEWW,
};
use windows_sys::Win32::UI::WindowsAndMessaging::{
    BS_AUTOCHECKBOX, BS_OWNERDRAW, CBS_DROPDOWNLIST, CBS_HASSTRINGS, CBS_OWNERDRAWFIXED,
    CreateWindowExW, EC_RIGHTMARGIN, ES_AUTOHSCROLL, ES_CENTER, ES_NUMBER, SW_HIDE, SW_SHOWNA,
    WS_CHILD, WS_CLIPSIBLINGS, WS_TABSTOP, WS_VISIBLE, WS_VSCROLL,
};
use windows_sys::core::{PCWSTR, w};

use super::actions::key;
use super::drawing::{on_button, on_status};
use super::options::{Kind, OPTIONS, OptionInfo, number_text};
use super::pages::{Page, Section};
use super::skin::{on_combo, on_field, on_list, on_switch, on_text, on_titles};
use super::table::{Content, Table};
use super::theme::{self, Theme};
use crate::app::VERSION;
use crate::game::options::Id;
use crate::game::zombies::{DEFAULT_SPAWN, MAX_SPAWN, TYPES};
use crate::settings::Settings;
use crate::win::common_controls::{subclass, use_dark_theme};
use crate::win::{Combo, List, Tooltip, Window};

pub mod id {
    pub const NONE: u16 = 0;
    pub const TABLE: u16 = 100;
    pub const ITEM_SEARCH: u16 = 101;
    pub const DIAGNOSTICS: u16 = 102;
    pub const RELOAD: u16 = 103;
    pub const LANGUAGE: u16 = 104;
    pub const RESET: u16 = 105;
    /// The text in the status bar
    pub const STATUS: u16 = 106;
    pub const ACTIVITY: u16 = 109;

    pub const INVENTORY_SEARCH: u16 = 110;
    pub const AMOUNT: u16 = 111;
    pub const SET_AMOUNT: u16 = 112;
    pub const DELETE: u16 = 113;
    pub const REPAIR: u16 = 114;
    pub const REPAIR_ALL: u16 = 115;
    pub const CATALOG_SEARCH: u16 = 116;
    pub const ADD: u16 = 117;
    pub const FIND: u16 = 118;

    pub const CLEAR_INVENTORY_SEARCH: u16 = 130;
    pub const CLEAR_ITEM_SEARCH: u16 = 131;
    pub const CLEAR_CATALOG_SEARCH: u16 = 132;

    pub const TELEPORT: u16 = 120;
    pub const BLUEPRINTS: u16 = 121;
    pub const REPAIR_MACHINE: u16 = 122;
    pub const KILL_ALL: u16 = 123;
    pub const SPAWN: u16 = 124;
    pub const SPAWN_COUNT: u16 = 125;
    pub const DAY: u16 = 126;
    pub const DUSK: u16 = 127;
    pub const NIGHT: u16 = 128;
    pub const MIDDLE: u16 = 129;

    /// One for each type of zombie
    pub const ZOMBIE: u16 = 150;
    /// One for each option
    pub const OPTION: u16 = 200;
    /// Minus and plus of each option
    pub const STEP: u16 = 300;
    /// Minus and plus of the number of zombies
    pub const SPAWN_STEP: u16 = 390;
    /// One for each page
    pub const PAGE: u16 = 400;
}

/// The sidebar.
pub struct TitleBar {
    pub title: Window,
    pub version: Window,
    /// One button for each page
    pub nav: [Window; Page::COUNT],
    /// Explain the pins
    pub nav_tips: [Tooltip; Page::COUNT],
    /// Below the pages, shown to guests
    pub notice: Window,
    pub notice_tip: Tooltip,
}

/// The left part of a row in a card.
pub struct Row {
    pub label: Window,
    /// An icon with an explanation
    pub hint: Option<Window>,
}

/// The page "Settings".
pub struct SettingsControls {
    pub language_row: Row,
    pub language: Combo,
    pub reset_row: Row,
    pub reset: Window,
    pub reload_row: Row,
    pub reload: Window,
    pub diagnostics_row: Row,
    pub diagnostics: Window,
}

/// A search field with a cross that clears it.
#[derive(Clone, Copy)]
pub struct Search {
    pub field: Window,
    /// Lies on the end of the field and is only there while the field has a text
    pub cross: Window,
}

impl Deref for Search {
    type Target = Window;

    fn deref(&self) -> &Window {
        &self.field
    }
}

impl Search {
    pub fn has_text(self) -> bool {
        !self.field.text().is_empty()
    }

    pub fn update_cross(self) {
        self.cross
            .show(if self.has_text() { SW_SHOWNA } else { SW_HIDE });
    }

    /// The tables follow, because the text changes.
    pub fn clear(self) {
        self.field.focus();
        self.field.set_text("");
    }
}

/// The three tables: inventories, items of the selected one and all items that can be added.
pub struct InventoryControls {
    pub inventories_title: Window,
    pub inventory_search: Search,
    pub inventories: Table,
    pub items_title: Window,
    /// Name of the selected inventory
    pub items_of: Window,
    pub item_search: Search,
    pub items: Table,
    pub amount_label: Window,
    pub amount: Window,
    pub set_amount: Window,
    pub delete: Window,
    pub repair: Window,
    pub repair_all: Window,
    pub catalog_title: Window,
    pub catalog_search: Search,
    pub catalog: Table,
    pub add_amount_label: Window,
    pub add_amount: Window,
    pub add: Window,
    pub find: Window,
}

impl InventoryControls {
    pub fn searches(&self) -> [Search; 3] {
        [self.inventory_search, self.item_search, self.catalog_search]
    }
}

/// The page "Player" without its options.
pub struct PlayerControls {
    pub teleport_row: Row,
    pub teleport: Window,
    pub blueprints_row: Row,
    pub blueprints: Window,
}

/// The pages "Machine", "Zombies" and "World" without their options.
pub struct WorldControls {
    pub machine_row: Row,
    pub machine: Window,
    pub kill_row: Row,
    pub kill_all: Window,
    pub zombie_types: [Window; TYPES.len()],
    pub spawn_row: Row,
    pub spawn_count: Window,
    /// Minus and plus
    pub spawn_steps: [Window; 2],
    pub spawn: Window,
    pub time: Row,
    /// Day, dusk and night
    pub times: [Window; 3],
    /// To the middle of the part of the day
    pub middle: Window,
}

pub struct OptionControls {
    /// `None` for switches, which show their name themselves
    pub row: Option<Row>,
    pub field: Window,
    pub unit: Option<Window>,
    /// Minus and plus
    pub steps: Option<[Window; 2]>,
}

impl OptionControls {
    pub fn all(&self) -> impl Iterator<Item = Window> {
        let label = self.row.as_ref().map(|row| row.label);
        [Some(self.field), label, self.unit]
            .into_iter()
            .flatten()
            .chain(self.steps.into_iter().flatten())
    }

    pub fn show(&self, option: &OptionInfo, value: f64) {
        match option.kind {
            Kind::Check => self.field.set_checked(value != 0.0),
            Kind::Number { .. } => self.field.set_text(&number_text(value)),
            Kind::Weather => Combo(self.field).select(value as usize),
        }
    }
}

pub struct StatusBar {
    pub status: Window,
    pub tip: Tooltip,
}

/// Controls that are treated alike.
#[derive(Default)]
pub struct Groups {
    /// On the background of the content
    pub on_background: BTreeSet<Window>,
    pub on_sidebar: BTreeSet<Window>,
    /// On the title row of a card
    pub on_head: BTreeSet<Window>,
    /// Input fields and what lies on them
    pub fields: BTreeSet<Window>,
    pub switches: BTreeSet<Window>,
    /// Texts in grey
    pub muted: BTreeSet<Window>,
    /// The English texts
    pub translated: Vec<(Window, &'static str)>,
    /// The icons with their explanations
    pub hints: Vec<(Window, Tooltip)>,
    /// The content of each section
    pub sections: [Vec<Window>; Section::COUNT],
}

pub struct Controls {
    pub title: TitleBar,
    pub inventories: InventoryControls,
    pub world: WorldControls,
    pub player: PlayerControls,
    options: [OptionControls; Id::COUNT],
    /// Time and text of the events
    pub activity: List,
    /// The titles of the pages
    pub heads: [Window; Page::COUNT],
    /// The titles above the cards
    pub titles: [Option<Window>; Section::COUNT],
    pub settings: SettingsControls,
    pub bar: StatusBar,
    pub groups: Groups,
}

/// Creates the controls.
struct Builder<'a> {
    parent: Window,
    instance: HINSTANCE,
    theme: &'a Theme,
    settings: &'a Settings,
    /// The section that new controls belong to
    section: Option<Section>,
    groups: Groups,
}

impl Builder<'_> {
    fn control(&mut self, class: PCWSTR, text: &str, style: u32, ex_style: u32, id: u16) -> Window {
        let text = wide(text);
        let style = style | WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS;
        // SAFETY: The texts are zero-terminated and the parent exists.
        let control = Window(unsafe {
            CreateWindowExW(
                ex_style,
                class,
                text.as_ptr(),
                style,
                0,
                0,
                10,
                10,
                self.parent.0,
                usize::from(id) as *mut _,
                self.instance,
                null(),
            )
        });
        control.set_font(self.theme.font.as_font());
        if let Some(section) = self.section {
            self.groups.sections[section as usize].push(control);
        }
        control
    }

    fn translated(&mut self, control: Window, text: &'static str) -> Window {
        self.groups.translated.push((control, text));
        control
    }

    fn on_background(&mut self, control: Window) -> Window {
        self.groups.on_background.insert(control);
        control
    }

    fn on_head(&mut self, control: Window) -> Window {
        self.groups.on_head.insert(control);
        control
    }

    /// A text that is not translated.
    fn text(&mut self, text: &str) -> Window {
        let style = SS_LEFT | SS_NOPREFIX | SS_ENDELLIPSIS;
        let label = self.control(w!("STATIC"), text, style, 0, id::NONE);
        subclass(label, on_text);
        label
    }

    fn label(&mut self, text: &'static str) -> Window {
        let label = self.text("");
        self.translated(label, text)
    }

    /// The title above the card of a section.
    fn section_title(&mut self, section: Section) -> Option<Window> {
        let text = section.title();
        if text.is_empty() {
            return None;
        }
        self.section = Some(section);
        let title = self.label(text);
        self.muted(title);
        Some(self.on_background(title))
    }

    /// Something that its parent draws.
    fn drawn(&mut self, text: &'static str, style: u32) -> Window {
        let control = self.control(w!("STATIC"), "", SS_OWNERDRAW | style, 0, id::NONE);
        self.translated(control, text)
    }

    /// The title of a table.
    fn card_title(&mut self, text: &'static str) -> Window {
        let title = self.label(text);
        title.set_font(self.theme.section.as_font());
        self.on_head(title)
    }

    fn muted(&mut self, label: Window) -> Window {
        self.groups.muted.insert(label);
        label
    }

    fn row(&mut self, text: &'static str) -> Row {
        Row {
            label: self.label(text),
            hint: None,
        }
    }

    /// A row with an icon that shows an explanation when the mouse rests on it.
    fn row_with_hint(&mut self, text: &'static str, hint: &'static str) -> Row {
        let row = self.row(text);
        // Without this style, the mouse would not reach it.
        let icon = self.drawn(hint, SS_NOTIFY);
        let tip = Tooltip::wrapped(icon, self.instance, self.theme.scale(360));
        self.groups.hints.push((icon, tip));
        Row {
            hint: Some(icon),
            ..row
        }
    }

    /// A button whose text is not translated.
    fn plain_button(&mut self, text: &str, id: u16) -> Window {
        let style = BS_OWNERDRAW as u32 | WS_TABSTOP;
        let button = self.control(w!("BUTTON"), text, style, 0, id);
        subclass(button, on_button);
        button
    }

    fn button(&mut self, text: &'static str, id: u16) -> Window {
        let button = self.plain_button("", id);
        self.translated(button, text)
    }

    /// Minus and plus for a number field. Tab skips them, because the number can be typed.
    fn steps(&mut self, id: u16) -> [Window; 2] {
        [("−", id), ("+", id + 1)].map(|(text, id)| {
            let button = self.control(w!("BUTTON"), text, BS_OWNERDRAW as u32, 0, id);
            subclass(button, on_button);
            button
        })
    }

    /// A check box, drawn as a switch.
    fn check(&mut self, text: &'static str, id: u16) -> Window {
        let style = BS_AUTOCHECKBOX as u32 | WS_TABSTOP;
        let check = self.control(w!("BUTTON"), "", style, 0, id);
        subclass(check, on_switch);
        self.groups.switches.insert(check);
        self.translated(check, text)
    }

    fn combo(&mut self, id: u16) -> Combo {
        let style = CBS_DROPDOWNLIST | CBS_OWNERDRAWFIXED | CBS_HASSTRINGS;
        let style = style as u32 | WS_VSCROLL | WS_TABSTOP;
        let combo = Combo(self.control(w!("COMBOBOX"), "", style, 0, id));
        combo.set_heights(self.theme.scale(18), self.theme.scale(20));
        subclass(combo.0, on_combo);
        combo
    }

    fn edit(&mut self, text: &str, style: i32, id: u16) -> Window {
        let style = (style | ES_AUTOHSCROLL) as u32 | WS_TABSTOP;
        let field = self.control(w!("EDIT"), text, style, 0, id);
        subclass(field, on_field);
        self.groups.fields.insert(field);
        field
    }

    fn search(&mut self, id: u16, cross_id: u16) -> Search {
        // The first one of two controls is on top.
        let cross = self.control(w!("BUTTON"), "", BS_OWNERDRAW as u32, 0, cross_id);
        subclass(cross, on_button);
        self.groups.fields.insert(cross);
        let field = self.edit("", 0, id);
        let margin = self.theme.scale(20) as isize;
        field.send_number(EM_SETMARGINS, EC_RIGHTMARGIN as usize, margin << 16);
        Search { field, cross }
    }

    fn list(&mut self, style: u32, ex_style: u32, id: u16) -> List {
        let style = style | LVS_REPORT | LVS_SINGLESEL | WS_TABSTOP;
        let list = List(self.control(WC_LISTVIEWW, "", style, 0, id));
        use_dark_theme(list.0);
        subclass(list.0, on_list);
        list.set_background(theme::CARD);
        list.set_font(self.theme.rows.as_font());
        list.set_extended_style(ex_style | LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER);
        list
    }

    fn activity(&mut self) -> List {
        self.section = Some(Section::Activity);
        let tips = LVS_EX_INFOTIP | LVS_EX_LABELTIP;
        let list = self.list(LVS_NOSORTHEADER, tips, id::ACTIVITY);
        for index in 0..2 {
            list.insert_column(index, self.theme.scale(70));
        }
        list
    }

    fn table(&mut self, content: Content) -> Table {
        let list = self.list(LVS_SHOWSELALWAYS, 0, id::TABLE);
        subclass(list.header(), on_titles);
        Table::new(content, list, self.settings)
    }

    fn title_bar(&mut self, side: Window) -> TitleBar {
        let content = std::mem::replace(&mut self.parent, side);
        let title = self.control(w!("STATIC"), super::NAME, SS_OWNERDRAW, 0, id::NONE);
        let version = self.text(&format!("Trainer {VERSION}"));
        self.muted(version);
        let nav = Page::ALL.map(|page| self.button(page.title(), id::PAGE + page as u16));
        // Without this style, the mouse would not reach it.
        let notice = self.drawn("You are not the host", SS_NOTIFY);
        notice.set_visible(false);
        let sidebar = [title, version, notice].into_iter().chain(nav);
        self.groups.on_sidebar.extend(sidebar);
        self.parent = content;
        TitleBar {
            title,
            version,
            nav,
            nav_tips: nav.map(|button| Tooltip::new(button, self.instance)),
            notice,
            notice_tip: Tooltip::wrapped(notice, self.instance, self.theme.scale(360)),
        }
    }

    fn settings_controls(&mut self) -> SettingsControls {
        self.section = Some(Section::Settings);
        SettingsControls {
            language_row: self.row("Language:"),
            language: self.combo(id::LANGUAGE),
            reset_row: self.row("Reset all options"),
            reset: self.button("Reset", id::RESET),
            reload_row: self.row("Restart the trainer"),
            reload: self.button("Reload", id::RELOAD),
            diagnostics_row: self.row("Write a file for problem reports"),
            diagnostics: self.button("Diagnostics", id::DIAGNOSTICS),
        }
    }

    fn inventory_controls(&mut self) -> InventoryControls {
        self.section = Some(Section::Inventories);
        InventoryControls {
            inventories_title: self.card_title("Inventories and storage"),
            inventory_search: self.search(id::INVENTORY_SEARCH, id::CLEAR_INVENTORY_SEARCH),
            inventories: self.table(Content::Inventories),
            items_title: self.card_title("Items"),
            items_of: {
                let label = self.text("");
                self.on_head(label);
                self.muted(label)
            },
            item_search: self.search(id::ITEM_SEARCH, id::CLEAR_ITEM_SEARCH),
            items: self.table(Content::Items),
            amount_label: self.label("New amount:"),
            amount: self.edit("", ES_NUMBER, id::AMOUNT),
            set_amount: self.button("Set amount", id::SET_AMOUNT),
            delete: self.button("Delete", id::DELETE),
            repair: self.button("Repair", id::REPAIR),
            repair_all: self.button("Repair all in this inventory", id::REPAIR_ALL),
            catalog_title: self.card_title("Add items"),
            catalog_search: self.search(id::CATALOG_SEARCH, id::CLEAR_CATALOG_SEARCH),
            catalog: self.table(Content::Catalog),
            add_amount_label: self.label("Amount:"),
            add_amount: self.edit("1", ES_NUMBER, id::AMOUNT),
            add: self.button("Add", id::ADD),
            find: self.button("Find", id::FIND),
        }
    }

    fn zombie_type(&mut self, index: usize) -> Window {
        let zombie = &TYPES[index];
        let check = self.check(zombie.label, id::ZOMBIE + index as u16);
        check.set_checked(self.settings.flag(&key::spawn(zombie), true));
        check
    }

    fn world_controls(&mut self) -> WorldControls {
        let count = self.settings.int(key::SPAWN_COUNT, DEFAULT_SPAWN);
        let count = count.clamp(1, MAX_SPAWN).to_string();
        self.section = Some(Section::Condition);
        let machine_row = self.row_with_hint(
            "Repair machine",
            "Repairs all damaged parts without using material.",
        );
        let machine = self.button("Repair", id::REPAIR_MACHINE);
        self.section = Some(Section::Nearby);
        let kill_row = self.row_with_hint(
            "Kill all zombies",
            "Kills all zombies nearby and credits them to you.",
        );
        let kill_all = self.button("Kill all", id::KILL_ALL);
        self.section = Some(Section::Spawn);
        let zombie_types = std::array::from_fn(|index| self.zombie_type(index));
        let spawn_row = self.row("Number:");
        let spawn_count = self.edit(&count, ES_NUMBER | ES_CENTER, id::SPAWN_COUNT);
        spawn_count.send_number(EM_SETLIMITTEXT, 3, 0);
        let spawn_steps = self.steps(id::SPAWN_STEP);
        let spawn = self.button("Spawn zombies", id::SPAWN);
        self.section = Some(Section::World);
        let time = self.row("Time of day:");
        let times = [("Day", id::DAY), ("Dusk", id::DUSK), ("Night", id::NIGHT)]
            .map(|(text, id)| self.button(text, id));
        let middle = self.check("Start in the middle", id::MIDDLE);
        middle.set_checked(self.settings.flag(key::TIME_MIDDLE, false));
        WorldControls {
            machine_row,
            machine,
            kill_row,
            kill_all,
            zombie_types,
            spawn_row,
            spawn_count,
            spawn_steps,
            spawn,
            time,
            times,
            middle,
        }
    }

    fn player_controls(&mut self) -> PlayerControls {
        self.section = Some(Section::Movement);
        let teleport_row = self.row_with_hint(
            "Teleport to the machine",
            "Works like “Unstuck” in the menu of the game, after 5 seconds.",
        );
        let teleport = self.button("Teleport", id::TELEPORT);
        self.section = Some(Section::Blueprints);
        PlayerControls {
            teleport_row,
            teleport,
            blueprints_row: self.row_with_hint(
                "Unlock all blueprints",
                "Permanently and for all players, only as host.",
            ),
            blueprints: self.button("Unlock", id::BLUEPRINTS),
        }
    }

    fn option(&mut self, option: &OptionInfo) -> OptionControls {
        self.section = Some(option.section);
        let id = id::OPTION + option.id as u16;
        let controls = match option.kind {
            Kind::Check => OptionControls {
                row: None,
                field: self.check(option.label, id),
                unit: None,
                steps: None,
            },
            Kind::Number { unit, .. } => OptionControls {
                row: Some(self.row(option.label)),
                field: {
                    let field = self.edit("", ES_CENTER, id);
                    field.send_number(EM_SETLIMITTEXT, 7, 0);
                    field
                },
                unit: {
                    let unit = self.text(if option.is_factor() { "×" } else { unit });
                    Some(self.muted(unit))
                },
                steps: Some(self.steps(id::STEP + 2 * option.id as u16)),
            },
            Kind::Weather => {
                let row = self.row(option.label);
                let combo = self.combo(id);
                // The texts follow with the language.
                combo.fill(["", "", "", ""], 0);
                OptionControls {
                    row: Some(row),
                    field: combo.0,
                    unit: None,
                    steps: None,
                }
            }
        };
        let saved = self.settings.text(option.key);
        controls.show(option, option.saved_value(&saved));
        controls
    }

    fn status_bar(&mut self, bar: Window) -> StatusBar {
        let content = std::mem::replace(&mut self.parent, bar);
        let style = SS_LEFT | SS_NOPREFIX | SS_ENDELLIPSIS | SS_NOTIFY;
        let status = self.control(w!("STATIC"), "", style, 0, id::STATUS);
        subclass(status, on_status);
        self.parent = content;
        StatusBar {
            status,
            tip: Tooltip::new(status, self.instance),
        }
    }
}

impl Controls {
    /// Creates everything in the order of the Tab key.
    pub fn create(
        [side, content, bar]: [Window; 3],
        instance: HINSTANCE,
        theme: &Theme,
        settings: &Settings,
    ) -> Self {
        let mut builder = Builder {
            parent: content,
            instance,
            theme,
            settings,
            section: None,
            groups: Groups::default(),
        };
        let b = &mut builder;
        let title = b.title_bar(side);
        let heads = Page::ALL.map(|page| {
            let head = b.drawn(page.title(), 0);
            b.on_background(head)
        });
        let bar = b.status_bar(bar);
        let titles = std::array::from_fn(|index| {
            let mut sections = Page::ALL.iter().flat_map(|page| page.sections());
            b.section_title(*sections.nth(index)?)
        });
        let inventories = b.inventory_controls();
        let options = std::array::from_fn(|index| b.option(&OPTIONS[index]));
        let player = b.player_controls();
        let world = b.world_controls();
        let activity = b.activity();
        let settings = b.settings_controls();
        Self {
            title,
            inventories,
            world,
            player,
            options,
            activity,
            heads,
            titles,
            settings,
            bar,
            groups: builder.groups,
        }
    }

    pub fn options(&self) -> impl Iterator<Item = (&'static OptionInfo, &OptionControls)> {
        OPTIONS.iter().zip(&self.options)
    }
}
