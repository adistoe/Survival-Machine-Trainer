//! Activity: what the trainer has done, newest first.

use super::Ui;
use super::options::{Kind, OptionInfo, number_text};
use super::state::State;
use crate::app::local_time;
use crate::game::options::Values;
use crate::lang::t;
use crate::log;

const MOST_EVENTS: usize = 200;

pub struct Activity {
    /// The values of the options that are already in the list
    known: State<Values>,
}

impl Default for Activity {
    fn default() -> Self {
        Self {
            known: State::new(Values::OFF),
        }
    }
}

/// The new value of an option as an event.
fn option_event(option: &OptionInfo, value: f64, weather: &str) -> String {
    let label = t(option.label);
    match option.kind {
        Kind::Check => format!("{label}: {}", t(if value == 0.0 { "off" } else { "on" })),
        // The label ends with a multiplication sign.
        Kind::Number { unit: "", .. } if label.ends_with('×') => {
            format!("{label} {}", number_text(value))
        }
        Kind::Number { unit, .. } => {
            let text = format!("{label}: {} {unit}", number_text(value));
            text.trim_end().to_owned()
        }
        Kind::Weather => format!("{label} {weather}"),
    }
}

impl Ui {
    /// Adds an event to the list and to the log.
    pub fn record(&self, text: &str) {
        log!("{text}");
        let time = local_time();
        let list = self.controls.activity;
        list.insert_row(0);
        list.set_cell(0, 0, &format!("{:02}:{:02}", time.wHour, time.wMinute));
        list.set_cell(0, 1, text);
        list.resize(list.len().min(MOST_EVENTS));
        // The colors of the rows alternate.
        list.invalidate();
    }

    /// A status that is also an event.
    pub fn report(&self, text: &str) {
        self.status(text);
        self.record(text);
    }

    /// Takes the options as they are, without events.
    pub fn know_options(&self) {
        self.activity
            .known
            .set((*self.options.values.get()).clone());
    }

    /// Adds an event if the option has another value than last time.
    pub fn record_option(&self, option: &OptionInfo) {
        let value = self.options.values.with(|values| values.get(option.id));
        if self.activity.known.with(|known| known.get(option.id)) == value {
            return;
        }
        self.activity
            .known
            .update(|known| known.set(option.id, value));
        let weather = self.weather_names().get(value as usize).copied();
        self.record(&option_event(option, value, t(weather.unwrap_or_default())));
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::game::options::Id;
    use crate::lang::set_german;
    use crate::lang::testing::LanguageLock;
    use crate::ui::options::OPTIONS;

    #[test]
    fn option_events() {
        let _lock = LanguageLock::new();
        let event = |id, value| {
            let option = OPTIONS.iter().find(|option| option.id == id).unwrap();
            option_event(option, value, t("Always rain"))
        };
        assert_eq!(event(Id::God, 1.0), "God mode: on");
        assert_eq!(event(Id::God, 0.0), "God mode: off");
        assert_eq!(event(Id::JumpHeight, 1.5), "Jump height × 1.5");
        assert_eq!(event(Id::Jumps, 2.0), "Jumps in a row: 2");
        assert_eq!(event(Id::Fuel, 50.0), "Fuel consumption: 50 %");
        assert_eq!(event(Id::Weather, 2.0), "Weather: Always rain");
        set_german(true);
        assert!(event(Id::God, 1.0).ends_with(": ein"));
    }
}
