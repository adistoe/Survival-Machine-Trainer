//! The window.

mod actions;
mod activity;
mod commands;
mod connection;
mod controls;
mod drawing;
mod guest;
mod inventories;
mod language;
mod layout;
mod options;
mod pages;
mod panel;
mod skin;
mod state;
mod table;
mod theme;
pub mod window;

pub use language::restore_language;

use std::cell::{Cell, RefCell};
use std::rc::Rc;

use crate::game::inventories::{Collection, Definition, Stack};
use crate::game::options::Id;
use crate::settings::Settings;
use crate::win::Window;
use actions::SpawnRun;
use activity::Activity;
use connection::Connection;
use controls::Controls;
use inventories::Data;
use layout::Layout;
use options::OptionState;
use theme::Theme;

const NAME: &str = "Survival Machine";
const TITLE: &str = "Survival Machine Trainer";
const NOT_RESPONDING: &str = "Game not responding.";

/// Invented content for a picture of the window. It stays off the screen and does not ask the game.
pub struct Example {
    pub collections: Vec<Collection>,
    pub stacks: Vec<Stack>,
    pub definitions: Vec<Definition>,
    pub options: Vec<(Id, f64)>,
    /// The oldest first
    pub events: Vec<String>,
    pub status: String,
}

/// The window with everything it knows. It belongs to one thread.
pub struct Ui {
    pub settings: Settings,
    pub theme: Theme,
    pub main: Window,
    /// The sidebar
    pub side: Window,
    /// Scrolls if the window is too small
    pub content: Window,
    /// The status bar at the bottom
    pub bar: Window,
    pub controls: Controls,
    /// The button under the mouse
    pub hot: Cell<Option<Window>>,
    /// The column whose title was last under the mouse
    pub hot_title: Cell<Option<usize>>,
    pub layout: Layout,
    pub connection: Connection,
    pub data: Data,
    pub options: OptionState,
    pub activity: Activity,
    pub spawn_run: SpawnRun,
    /// The language of the texts in the window
    pub shows_german: Cell<bool>,
    /// Counts the automatic updates
    pub ticks: Cell<u32>,
    /// A user action (or its message box) is in progress
    is_busy: Cell<bool>,
    /// The window is only used for a picture
    is_example: bool,
}

/// Marks a user action until it is dropped.
pub struct Busy<'a> {
    flag: &'a Cell<bool>,
    before: bool,
}

impl Drop for Busy<'_> {
    fn drop(&mut self) {
        self.flag.set(self.before);
    }
}

thread_local! {
    static UI: RefCell<Option<Rc<Ui>>> = const { RefCell::new(None) };
}

/// Uses the window of this thread, if it is open.
fn with_ui<R>(function: impl FnOnce(&Ui) -> R) -> Option<R> {
    let ui = UI.with_borrow(Clone::clone)?;
    Some(function(&ui))
}

impl Ui {
    /// Scales a size for the display.
    fn s(&self, size: i32) -> i32 {
        self.theme.scale(size)
    }

    #[must_use]
    fn busy(&self) -> Busy<'_> {
        Busy {
            flag: &self.is_busy,
            before: self.is_busy.replace(true),
        }
    }

    pub fn status(&self, text: &str) {
        self.controls.bar.status.set_text(text);
    }
}
