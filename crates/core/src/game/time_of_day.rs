//! Changes and freezes the time of day.

use std::time::Duration;

use super::options::game;
use crate::lang::t;
use crate::unity::{Field, Held, Obj, classes, log_once};

/// Times are in steps of 100 ns. The upper two bits of a `DateTime` are flags.
const TICKS: u64 = u64::MAX >> 2;
const MINUTE: u64 = 600_000_000;
const HOUR: i64 = 36_000_000_000;
const DAY: i64 = 24 * HOUR;

/// The parts of the day in the order of the buttons.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Part {
    Day,
    Dusk,
    Night,
}

impl Part {
    /// The value in the game.
    fn stage(self) -> i32 {
        match self {
            Self::Day => 1,
            Self::Night => 2,
            Self::Dusk => 3,
        }
    }
}

struct Frozen {
    clock: Obj,
    time: u64,
    stage: i32,
}

#[derive(Default)]
pub(super) struct Clock {
    clocks: Held,
    frozen: Option<Frozen>,
}

impl Clock {
    pub fn find(&mut self, age: Duration) -> Vec<Obj> {
        self.clocks.find("DayAndNightTimeMenager", age)
    }

    pub fn unfreeze(&mut self) {
        self.frozen = None;
    }

    pub fn forget(&mut self) {
        self.unfreeze();
        self.clocks.clear();
    }

    /// Keeps the time of day. The time itself is set back, as the machine stops when the clock of
    /// the game has no speed.
    pub fn freeze(&mut self) {
        let clocks = self.find(Duration::from_secs(2));
        let Some(&clock) = clocks.first() else {
            self.unfreeze();
            return;
        };
        let Some((time, stage)) = clock
            .field::<u64>("currentTime")
            .zip(clock.field::<i32>("_currentDayStage"))
        else {
            log_once("clock of the game not found");
            return;
        };
        if !clock.is("get_HasStateAuthority") {
            return;
        }
        let (now, stage) = (time.get(), stage.get());
        // Jumps made by the game count, and day or night that has just begun is kept instead of
        // starting again and again.
        let kept = self.frozen.as_ref().filter(|frozen| {
            let distance = (now & TICKS).abs_diff(frozen.time & TICKS);
            frozen.clock == clock && frozen.stage == stage && distance <= 10 * MINUTE
        });
        if let Some(frozen) = kept {
            time.set(frozen.time);
        } else {
            self.frozen = Some(Frozen {
                clock,
                time: now,
                stage,
            });
        }
    }

    /// Moves the clock to a part of the day: shortly after its beginning or to its middle.
    fn set(&mut self, part: Part, middle: bool) -> &'static str {
        let clocks = self.find(Duration::ZERO);
        let Some(&clock) = clocks.first() else {
            return "Player not found. Load a save first.";
        };
        if !clock.is("get_HasStateAuthority") {
            return "Only the host can change the time of day.";
        }
        let field = |name| clock.field::<i64>(name).map(Field::get);
        let times = || {
            let begins = [
                field("dayTime")?,
                field("eveningTime")?,
                field("nightTime")?,
            ];
            let [day, dusk, night] = begins;
            let is_valid = 0 < day && day < dusk && dusk < night && night < DAY;
            let time = clock.field::<u64>("currentTime")?;
            let stage = clock.field::<i32>("_currentDayStage")?;
            is_valid.then(|| (time, stage.get(), begins))
        };
        let Some((time, stage, begins)) = times() else {
            log_once("times of the day not found");
            return "The time of day cannot be changed right now.";
        };
        let now = time.get();
        let target = target_time((now & TICKS) as i64, stage, begins, part, middle);
        time.set((now & !TICKS) | target as u64);
        // A frozen clock stays at the new time.
        self.unfreeze();
        "The time of day was changed."
    }
}

/// The new time. As in the game itself, time only goes forward, except within the same part.
fn target_time(now: i64, stage: i32, begins: [i64; 3], part: Part, middle: bool) -> i64 {
    let [day, dusk, night] = begins;
    let (begin, end) = match part {
        Part::Day => (day, dusk),
        Part::Dusk => (dusk, night),
        Part::Night => (night, day + DAY),
    };
    let length = end - begin;
    let clock = now % DAY;
    let offset = if middle {
        length / 2
    } else {
        HOUR.min(length / 4)
    };
    let target = now - clock + begin + offset;
    if stage == part.stage() {
        // Still the same day or night
        if part == Part::Night && clock < day {
            return target - DAY;
        }
        return target;
    }
    if target <= now { target + DAY } else { target }
}

pub fn set_time(part: Part, middle: bool) -> String {
    if let Err(error) = classes() {
        return error.to_string();
    }
    t(game().clock.set(part, middle)).to_owned()
}

#[cfg(test)]
mod tests {
    use super::*;

    const BEGINS: [i64; 3] = [6 * HOUR, 18 * HOUR, 21 * HOUR];

    fn target(now: i64, stage: i32, part: Part, middle: bool) -> i64 {
        target_time(now, stage, BEGINS, part, middle)
    }

    #[test]
    fn time_goes_forward() {
        let noon = 3 * DAY + 12 * HOUR;
        assert_eq!(target(noon, 1, Part::Night, false), 3 * DAY + 22 * HOUR);
        assert_eq!(target(noon, 1, Part::Dusk, true), 3 * DAY + 39 * HOUR / 2);
        let evening = 3 * DAY + 22 * HOUR;
        assert_eq!(target(evening, 2, Part::Day, false), 4 * DAY + 7 * HOUR);
    }

    #[test]
    fn same_part_goes_back() {
        let noon = 3 * DAY + 14 * HOUR;
        assert_eq!(target(noon, 1, Part::Day, true), 3 * DAY + 12 * HOUR);
        // After midnight, it is still the night of the day before.
        let late = 3 * DAY + 5 * HOUR;
        assert_eq!(target(late, 2, Part::Night, false), 2 * DAY + 22 * HOUR);
    }
}
