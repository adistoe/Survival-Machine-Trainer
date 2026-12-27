//! Changes fields of game objects and remembers their original values.

use std::collections::HashMap;

use crate::unity::{Field, Obj, Plain, log_once};

/// Numbers in fields of the game.
pub trait Number: Plain + PartialEq {
    fn to_f64(self) -> f64;
    fn from_f64(value: f64) -> Self;
}

impl Number for f32 {
    fn to_f64(self) -> f64 {
        self.into()
    }

    fn from_f64(value: f64) -> Self {
        value as Self
    }
}

impl Number for i32 {
    fn to_f64(self) -> f64 {
        self.into()
    }

    fn from_f64(value: f64) -> Self {
        value as Self
    }
}

struct Tweak {
    original: f64,
    set: f64,
}

/// Changed fields with their original values. If the game changes a field in the meantime, its new
/// value becomes the original.
#[derive(Default)]
pub struct Tweaks(HashMap<(Obj, &'static str), Tweak>);

impl Tweaks {
    pub fn is_empty(&self) -> bool {
        self.0.is_empty()
    }

    pub fn clear(&mut self) {
        self.0.clear();
    }

    /// Takes the current value as the original.
    pub fn forget(&mut self, object: Obj, field: &'static str) {
        self.0.remove(&(object, field));
    }

    /// The value without our change, 0 if there is no such field.
    pub fn original<V: Number>(&self, object: Obj, name: &'static str) -> f64 {
        let Some(field) = object.field::<V>(name) else {
            log_once(&format!("field not found: {name}"));
            return 0.0;
        };
        let now = field.get();
        match self.0.get(&(object, name)) {
            Some(tweak) if V::from_f64(tweak.set) == now => tweak.original,
            _ => now.to_f64(),
        }
    }

    /// Whether the game has replaced our value.
    pub fn is_replaced<V: Number>(&self, object: Obj, name: &'static str) -> bool {
        let field = object.field::<V>(name);
        let tweak = self.0.get(&(object, name));
        field
            .zip(tweak)
            .is_some_and(|(field, tweak)| V::from_f64(tweak.set) != field.get())
    }

    pub fn set<V: Number>(&mut self, object: Obj, name: &'static str, value: f64) {
        let Some(field): Option<Field<V>> = object.field(name) else {
            return;
        };
        let original = self.original::<V>(object, name);
        let new = V::from_f64(value);
        if new == V::from_f64(original) {
            self.forget(object, name);
        } else {
            let tweak = Tweak {
                original,
                set: value,
            };
            self.0.insert((object, name), tweak);
        }
        if field.get() != new {
            field.set(new);
        }
    }

    /// Sets a multiple of the original value.
    pub fn scale<V: Number>(&mut self, object: Obj, name: &'static str, times: f64) {
        let original = self.original::<V>(object, name);
        self.set::<V>(object, name, original * times);
    }
}

#[cfg(test)]
mod tests {
    use std::mem::offset_of;

    use super::*;
    use crate::unity::fake::{self, FakeObject};

    fn machine() -> (Obj, *mut FakeObject) {
        let speed = [("speed", offset_of!(FakeObject, speed))];
        let count = [("count", offset_of!(FakeObject, count))];
        let base = fake::class("Vehicle", "", None, &speed, &[]);
        fake::object(fake::class("Machine", "", Some(base), &count, &[]), 10.0, 3)
    }

    fn speed(object: Obj) -> f32 {
        object.field("speed").unwrap().get()
    }

    #[test]
    fn change_and_restore() {
        let (object, _) = machine();
        let mut tweaks = Tweaks::default();
        tweaks.set::<f32>(object, "speed", 20.0);
        assert_eq!(speed(object), 20.0);
        assert_eq!(tweaks.original::<f32>(object, "speed"), 10.0);
        tweaks.set::<f32>(object, "speed", 30.0);
        // Not the value of the first change
        assert_eq!(tweaks.original::<f32>(object, "speed"), 10.0);
        tweaks.scale::<f32>(object, "speed", 1.0);
        assert_eq!(speed(object), 10.0);
        assert!(tweaks.is_empty());
    }

    #[test]
    fn value_changed_by_the_game() {
        let (object, _) = machine();
        let mut tweaks = Tweaks::default();
        tweaks.set::<i32>(object, "count", 5.0);
        assert!(!tweaks.is_replaced::<i32>(object, "count"));
        object.field("count").unwrap().set(7_i32);
        assert!(tweaks.is_replaced::<i32>(object, "count"));
        assert_eq!(tweaks.original::<i32>(object, "count"), 7.0);
    }

    #[test]
    fn unknown_field() {
        let (object, _) = machine();
        let mut tweaks = Tweaks::default();
        tweaks.set::<f32>(object, "missing", 5.0);
        assert_eq!(tweaks.original::<f32>(object, "missing"), 0.0);
        assert!(!tweaks.is_replaced::<f32>(object, "missing"));
        assert!(tweaks.is_empty());
    }
}
