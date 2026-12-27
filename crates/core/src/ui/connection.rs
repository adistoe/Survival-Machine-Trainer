//! Is the game running, and is a save loaded? Until then, everything that needs the game is
//! disabled.

use std::cell::Cell;
use std::time::{Duration, Instant};

use super::Ui;
use super::state::State;
use crate::app::{is_in_game, run_on_main_within};
use crate::game::{inventories, options, player};
use crate::lang::t;
use crate::log;
use crate::win::Window;

/// The game sets up the player and the inventories first.
const SETTLE_TIME: Duration = Duration::from_secs(5);
/// Errors while the game starts are normal.
const ERROR_TIME: Duration = Duration::from_secs(30);
/// The player can be missing for a moment.
const MISSES: u32 = 2;

#[derive(Clone, Copy, Debug, Default, PartialEq, Eq)]
pub enum Link {
    /// The window runs in `SMTrainer.exe` and waits for the game.
    #[default]
    NoGame,
    NoSave,
    Ready,
}

#[derive(Default)]
pub struct Connection {
    link: Cell<Link>,
    /// Why no save was found, and since when; `None` in the main menu
    error: State<Option<(String, Instant)>>,
    loaded_since: Cell<Option<Instant>>,
    /// Checks in a row without a save
    misses: Cell<u32>,
    /// The last status text while waiting
    waiting: State<String>,
}

impl Ui {
    pub fn is_ready(&self) -> bool {
        self.connection.link.get() == Link::Ready
    }

    pub fn enable(&self, control: Window, on: bool) {
        if !on && control.has_focus() {
            // A disabled control would keep the keyboard.
            self.main.focus();
        }
        control.enable(on);
    }

    fn enable_controls(&self) {
        let controls = &self.controls;
        let (inventories, world) = (&controls.inventories, &controls.world);
        let buttons = [
            controls.title.refresh,
            inventories.set_amount,
            inventories.delete,
            inventories.repair,
            inventories.repair_all,
            inventories.add,
            inventories.find,
            controls.player.teleport,
            controls.player.blueprints,
            world.machine,
            world.kill_all,
            world.spawn,
        ];
        for button in buttons.into_iter().chain(world.times) {
            self.enable(button, self.is_ready());
        }
        for button in [controls.title.diagnostics, controls.title.reload] {
            self.enable(button, is_in_game());
        }
    }

    /// Nothing of the last save stays in the window.
    fn forget_save(&self) {
        run_on_main_within(Duration::from_secs(3), || {
            options::switch_off();
            inventories::forget();
        });
        self.stop_spawning();
        self.forget_guest();
        self.data.collections.set(Vec::new());
        self.data.stacks.set(Vec::new());
        self.data.definitions.set(Vec::new());
        self.data.found.set(None);
        self.fill_collections(None, false);
        self.fill_items(None, false);
        self.fill_catalog(None, false);
        self.show_amount();
    }

    /// The state of a new window.
    pub fn start_link(&self) {
        self.set_link(if is_in_game() {
            Link::NoSave
        } else {
            Link::NoGame
        });
    }

    pub fn set_link(&self, link: Link) {
        let connection = &self.connection;
        if self.is_ready() && link != Link::Ready {
            self.forget_save();
        }
        connection.link.set(link);
        connection.error.set(None);
        connection.loaded_since.set(None);
        connection.misses.set(0);
        connection.waiting.set(String::new());
        self.enable_controls();
    }

    fn waiting_text(&self) -> String {
        if !is_in_game() {
            let text =
                "Waiting for Survival Machine. Start the game and the trainer connects by itself.";
            return t(text).to_owned();
        }
        if self.connection.loaded_since.get().is_some() {
            return t("Save found, reading the inventories …").to_owned();
        }
        match &*self.connection.error.get() {
            Some((error, since)) if since.elapsed() > ERROR_TIME => t(error).to_owned(),
            _ => t("Connected to the game. Load a save and the trainer continues by itself.")
                .to_owned(),
        }
    }

    fn show_waiting(&self) {
        let text = self.waiting_text();
        if self.connection.waiting.with(|last| *last != text) {
            self.status(&text);
            self.connection.waiting.set(text);
        }
    }

    /// Asks the game, `None` if it does not answer because it is loading.
    fn is_save_loaded(&self) -> Option<bool> {
        let answer = run_on_main_within(Duration::from_millis(500), player::is_save_loaded)?;
        let last = &self.connection.error;
        match answer {
            Ok(is_loaded) => {
                last.set(None);
                Some(is_loaded)
            }
            Err(error) => {
                let error = error.to_string();
                if last.with(|last| last.as_ref().is_none_or(|(last, _)| *last != error)) {
                    log!("{error}");
                    last.set(Some((error, Instant::now())));
                }
                Some(false)
            }
        }
    }

    fn use_save(&self) {
        self.record(t("Save loaded."));
        self.set_link(Link::Ready);
        self.refresh();
    }

    /// At the start: a loaded save is used at once.
    pub fn look_for_save(&self) {
        if self.is_save_loaded() == Some(true) {
            self.use_save();
        } else {
            self.show_waiting();
        }
    }

    /// Checks for a loaded save and continues once it is there.
    pub fn wait_for_save(&self) {
        let loaded_since = &self.connection.loaded_since;
        if self.is_save_loaded() == Some(true) {
            let since = loaded_since.get().unwrap_or_else(Instant::now);
            loaded_since.set(Some(since));
            if since.elapsed() >= SETTLE_TIME {
                self.use_save();
                return;
            }
        } else {
            loaded_since.set(None);
        }
        self.show_waiting();
    }

    /// Goes back to waiting if the player has left the save.
    pub fn check_save(&self) {
        let misses = match self.is_save_loaded() {
            None => return,
            Some(true) => 0,
            Some(false) => self.connection.misses.get() + 1,
        };
        self.connection.misses.set(misses);
        if misses >= MISSES {
            self.record(t("Save left."));
            self.set_link(Link::NoSave);
            self.show_waiting();
        }
    }
}
