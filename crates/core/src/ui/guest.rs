//! Greys out what only the host can do.

use std::time::Duration;

use super::Ui;
use super::options::is_host_only;
use crate::app::run_on_main_within;
use crate::game::player::is_guest;
use crate::game::potions::{self, Available};
use crate::win::Window;

impl Ui {
    /// Sets whether the player is a guest in the game of someone else.
    fn set_guest(&self, guest: Option<Available>) {
        if self.options.guest.replace(guest) == guest {
            return;
        }
        let world = &self.controls.world;
        let mut host_only: Vec<Window> = vec![
            world.time.label,
            world.middle,
            world.spawn_row.label,
            world.spawn_count,
        ];
        host_only.extend(world.zombie_types);
        host_only.extend(world.spawn_steps);
        let mut buttons = vec![self.controls.player.blueprints, world.spawn];
        buttons.extend(world.times);
        let potions = guest.unwrap_or_default();
        for (option, controls) in self.controls.options() {
            for window in controls.all() {
                if is_host_only(option.id, potions) {
                    host_only.push(window);
                } else {
                    window.enable(true);
                }
            }
        }
        for window in host_only {
            self.enable(window, guest.is_none());
        }
        for button in buttons {
            // Without a save they stay disabled.
            self.enable(button, guest.is_none() && self.is_ready());
        }
        self.fill_weather();
        // Options that were off start again.
        self.read_options();
        // Shows or hides the notice.
        self.arrange();
        self.redraw_heads();
    }

    /// Without a save, everything can be set up.
    pub fn forget_guest(&self) {
        self.set_guest(None);
    }

    pub fn update_guest(&self) {
        let ask = || is_guest().then(potions::available);
        if let Some(guest) = run_on_main_within(Duration::from_secs(1), ask) {
            self.set_guest(guest);
        }
    }
}
