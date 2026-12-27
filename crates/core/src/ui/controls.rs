//! The controls of the window. They get their places from the layout.

use std::collections::BTreeSet;
use std::ops::Deref;
use std::ptr::null;

use trainer_common::wide::wide;
use windows_sys::Win32::Foundation::HINSTANCE;
use windows_sys::Win32::System::SystemServices::{
    SS_ENDELLIPSIS, SS_LEFT, SS_NOPREFIX, SS_OWNERDRAW, SS_RIGHT,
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
use super::drawing::on_button;
use super::layout::Section;
use super::options::{Kind, OPTIONS, OptionInfo, number_text};
use super::skin::{on_combo, on_field, on_list, on_switch, on_text, on_titles};
use super::table::{Content, Table};
use super::theme::{self, Theme};
use crate::app::VERSION;
use crate::game::options::Id;
use crate::game::zombies::{DEFAULT_SPAWN, MAX_SPAWN, TYPES};
use crate::settings::Settings;
use crate::win::common_controls::{subclass, use_dark_theme};
use crate::win::gdi::Object;
use crate::win::{Combo, List, Window};

pub mod id {
    pub const NONE: u16 = 0;
    pub const TABLE: u16 = 100;
    pub const ITEM_SEARCH: u16 = 101;
    pub const DIAGNOSTICS: u16 = 102;
    pub const RELOAD: u16 = 103;
    pub const LANGUAGE: u16 = 104;
    pub const RESET: u16 = 105;
    pub const SECTION_PLAYER: u16 = 106;
    pub const SECTION_WORLD: u16 = 107;
    pub const SECTION_ACTIVITY: u16 = 108;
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
}

pub struct TitleBar {
    pub title: Window,
    pub version: Window,
    pub language_label: Window,
    pub language: Combo,
    pub diagnostics: Window,
    pub reload: Window,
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

/// The section "Player and weapons" without its options.
pub struct PlayerControls {
    pub teleport: Window,
    pub teleport_hint: Window,
    pub blueprints: Window,
    pub blueprints_hint: Window,
}

/// The section "Machine, zombies and time" without its options.
pub struct WorldControls {
    pub machine_title: Window,
    pub machine_hint: Window,
    pub machine: Window,
    pub zombies_title: Window,
    pub zombies_hint: Window,
    pub kill_all: Window,
    pub zombie_types: [Window; TYPES.len()],
    pub spawn_label: Window,
    pub spawn_count: Window,
    pub spawn: Window,
    pub time_label: Window,
    /// Day, dusk and night
    pub times: [Window; 3],
    /// To the middle of the part of the day
    pub middle: Window,
}

pub struct OptionControls {
    pub label: Option<Window>,
    pub field: Window,
    pub unit: Option<Window>,
}

impl OptionControls {
    pub fn all(&self) -> impl Iterator<Item = Window> {
        [Some(self.field), self.label, self.unit]
            .into_iter()
            .flatten()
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
    pub reset: Window,
}

/// Controls that are treated alike.
#[derive(Default)]
pub struct Groups {
    /// On the background of the window
    pub on_background: BTreeSet<Window>,
    /// On the title row of a card
    pub on_head: BTreeSet<Window>,
    /// Input fields and what lies on them
    pub fields: BTreeSet<Window>,
    pub switches: BTreeSet<Window>,
    /// Texts in grey
    pub muted: BTreeSet<Window>,
    /// The English texts
    pub translated: Vec<(Window, &'static str)>,
    /// The content of each section
    pub sections: [Vec<Window>; Section::ALL.len()],
}

pub struct Controls {
    pub title: TitleBar,
    /// Shown to guests
    pub notice: Window,
    pub inventories: InventoryControls,
    pub world: WorldControls,
    pub player: PlayerControls,
    options: [OptionControls; Id::COUNT],
    /// Time and text of the events
    pub activity: List,
    /// The title rows of the sections
    pub heads: [Window; Section::ALL.len()],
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

    fn heading(&mut self, text: &'static str, font: &Object) -> Window {
        let label = self.label(text);
        label.set_font(font.as_font());
        label
    }

    /// The title of a table.
    fn card_title(&mut self, text: &'static str) -> Window {
        let theme = self.theme;
        let title = self.heading(text, &theme.section);
        self.on_head(title)
    }

    fn muted(&mut self, label: Window) -> Window {
        self.groups.muted.insert(label);
        label
    }

    fn hint(&mut self, text: &'static str) -> Window {
        let label = self.label(text);
        self.muted(label)
    }

    fn button(&mut self, text: &'static str, id: u16) -> Window {
        let style = BS_OWNERDRAW as u32 | WS_TABSTOP;
        let button = self.control(w!("BUTTON"), "", style, 0, id);
        subclass(button, on_button);
        self.translated(button, text)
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

    fn title_bar(&mut self) -> TitleBar {
        let title = self.control(w!("STATIC"), super::TITLE, SS_OWNERDRAW, 0, id::NONE);
        self.on_background(title);
        let version = self.text(&format!("Survival Machine · {VERSION}"));
        self.muted(version);
        self.on_background(version);
        let language_label = self.control(w!("STATIC"), "", SS_RIGHT, 0, id::NONE);
        subclass(language_label, on_text);
        self.translated(language_label, "Language:");
        self.on_background(language_label);
        let language = self.combo(id::LANGUAGE);
        let mut button = |text, id| {
            let button = self.button(text, id);
            self.on_background(button)
        };
        TitleBar {
            title,
            version,
            language_label,
            language,
            diagnostics: button("Diagnostics", id::DIAGNOSTICS),
            reload: button("Reload", id::RELOAD),
        }
    }

    fn inventory_controls(&mut self) -> InventoryControls {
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
        self.section = Some(Section::World);
        let theme = self.theme;
        let count = self.settings.int(key::SPAWN_COUNT, DEFAULT_SPAWN);
        let count = count.clamp(1, MAX_SPAWN).to_string();
        let controls = WorldControls {
            machine_title: self.heading("Machine", &theme.bold),
            machine_hint: self.hint("Repairs all damaged parts without using material."),
            machine: self.button("Repair machine", id::REPAIR_MACHINE),
            zombies_title: self.heading("Zombies", &theme.bold),
            zombies_hint: self.hint("Kills all zombies nearby and credits them to you."),
            kill_all: self.button("Kill all zombies", id::KILL_ALL),
            zombie_types: std::array::from_fn(|index| self.zombie_type(index)),
            spawn_label: self.label("Number:"),
            spawn_count: self.edit(&count, ES_NUMBER | ES_CENTER, id::SPAWN_COUNT),
            spawn: self.button("Spawn zombies", id::SPAWN),
            time_label: self.label("Time of day:"),
            times: [("Day", id::DAY), ("Dusk", id::DUSK), ("Night", id::NIGHT)]
                .map(|(text, id)| self.button(text, id)),
            middle: self.check("To the middle", id::MIDDLE),
        };
        controls.spawn_count.send_number(EM_SETLIMITTEXT, 3, 0);
        let is_middle = self.settings.flag(key::TIME_MIDDLE, false);
        controls.middle.set_checked(is_middle);
        controls
    }

    fn player_controls(&mut self) -> PlayerControls {
        self.section = Some(Section::Player);
        PlayerControls {
            teleport: self.button("Teleport to the machine", id::TELEPORT),
            teleport_hint: self
                .hint("Works like “Unstuck” in the menu of the game, after 5 seconds."),
            blueprints: self.button("Unlock all blueprints", id::BLUEPRINTS),
            blueprints_hint: self.hint("Permanently and for all players, only as host."),
        }
    }

    fn option(&mut self, option: &OptionInfo) -> OptionControls {
        self.section = Some(option.section);
        let id = id::OPTION + option.id as u16;
        let controls = match option.kind {
            Kind::Check => OptionControls {
                label: None,
                field: self.check(option.label, id),
                unit: None,
            },
            Kind::Number { unit, .. } => OptionControls {
                label: Some(self.label(option.label)),
                field: {
                    let field = self.edit("", ES_CENTER, id);
                    field.send_number(EM_SETLIMITTEXT, 7, 0);
                    field
                },
                unit: Some(self.text(unit)),
            },
            Kind::Weather => {
                let label = self.label(option.label);
                let combo = self.combo(id);
                // The texts follow with the language.
                combo.fill(["", "", "", ""], 0);
                OptionControls {
                    label: Some(label),
                    field: combo.0,
                    unit: None,
                }
            }
        };
        let saved = self.settings.text(option.key);
        controls.show(option, option.saved_value(&saved));
        controls
    }

    fn status_bar(&mut self, bar: Window) -> StatusBar {
        let content = std::mem::replace(&mut self.parent, bar);
        let controls = StatusBar {
            status: self.text(""),
            reset: self.button("Reset all options", id::RESET),
        };
        self.parent = content;
        controls
    }
}

impl Controls {
    /// Creates everything in the order of the Tab key.
    pub fn create(
        content: Window,
        bar: Window,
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
        let title = b.title_bar();
        let notice = b.label(
            "You are not the host of this game. The greyed out options only work for the host.",
        );
        let inventories = b.inventory_controls();
        let bar = b.status_bar(bar);
        let world = b.world_controls();
        let player = b.player_controls();
        let options = std::array::from_fn(|index| b.option(&OPTIONS[index]));
        let activity = b.activity();
        b.section = None;
        let heads = [
            b.button("Player and weapons", id::SECTION_PLAYER),
            b.button("Machine, zombies and time", id::SECTION_WORLD),
            b.button("Activity", id::SECTION_ACTIVITY),
        ];
        Self {
            title,
            notice,
            inventories,
            world,
            player,
            options,
            activity,
            heads,
            bar,
            groups: builder.groups,
        }
    }

    pub fn options(&self) -> impl Iterator<Item = (&'static OptionInfo, &OptionControls)> {
        OPTIONS.iter().zip(&self.options)
    }

    pub fn option(&self, id: Id) -> Option<&OptionControls> {
        self.options()
            .find(|(option, _)| option.id == id)
            .map(|(_, controls)| controls)
    }
}
