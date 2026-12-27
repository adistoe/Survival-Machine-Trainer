//! State that is shared between the window and the main thread of the game.

use std::sync::{Mutex, MutexGuard, PoisonError};

/// A mutex that stays usable after a panic. Never call into the game or Windows while it is locked.
#[derive(Default)]
pub struct Shared<T>(Mutex<T>);

impl<T> Shared<T> {
    pub const fn new(value: T) -> Self {
        Self(Mutex::new(value))
    }

    pub fn lock(&self) -> MutexGuard<'_, T> {
        self.0.lock().unwrap_or_else(PoisonError::into_inner)
    }
}
