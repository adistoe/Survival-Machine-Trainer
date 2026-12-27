//! Objects that are kept between two updates.

use std::time::{Duration, Instant};

use super::api::api;
use super::class::Class;
use super::object::Obj;
use super::scene::{log_once, scene_objects};

/// Game objects kept between two updates. A handle stops the garbage collector from reusing their
/// memory, and `Obj::is_alive` tells whether Unity has destroyed them.
#[derive(Default)]
pub struct Held {
    objects: Vec<Obj>,
    handles: Vec<usize>,
    since: Option<Instant>,
}

impl Held {
    pub fn clear(&mut self) {
        for handle in self.handles.drain(..) {
            if let Some(free) = api().gchandle_free {
                // SAFETY: The handle comes from `set` and is freed once.
                unsafe { free(handle) };
            }
        }
        self.objects.clear();
        self.since = None;
    }

    pub fn set(&mut self, objects: Vec<Obj>) {
        let handles = api().gchandle_new.map_or_else(Vec::new, |new| {
            // SAFETY: The objects exist.
            let handle = |&object| unsafe { new(object, false) };
            objects.iter().map(handle).collect()
        });
        self.clear();
        self.handles = handles;
        self.objects = objects;
        self.since = Some(Instant::now());
    }

    /// All objects, also those that no longer exist.
    pub fn objects(&self) -> &[Obj] {
        &self.objects
    }

    /// Whether objects were looked for since the last `clear`.
    pub fn is_set(&self) -> bool {
        self.since.is_some()
    }

    /// Whether it is time to look for the objects again. Without handles that is always so.
    pub fn is_older_than(&self, age: Duration) -> bool {
        api().gchandle_new.is_none() || self.since.is_none_or(|since| since.elapsed() >= age)
    }

    /// The objects that still exist.
    pub fn alive(&self) -> Vec<Obj> {
        let objects = self.objects.iter().copied();
        objects.filter(|object| object.is_alive()).collect()
    }

    /// The objects of a class in the scene. They are looked up again after some time.
    pub fn find(&mut self, class: &str, age: Duration) -> Vec<Obj> {
        if self.is_older_than(age) {
            let Some(found) = Class::find("", class) else {
                log_once(&format!("class not found: {class}"));
                return Vec::new();
            };
            self.set(scene_objects(found));
        }
        self.alive()
    }
}

impl Drop for Held {
    fn drop(&mut self) {
        self.clear();
    }
}
