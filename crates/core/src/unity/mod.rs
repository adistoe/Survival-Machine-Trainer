//! Minimal access to the IL2CPP runtime of Unity.
//!
//! Classes, fields and methods are looked up by name at runtime, there are no hard-coded addresses.
//!
//! # Safety
//!
//! The functions here follow pointers of the running game. They can be called without `unsafe`
//! under two conditions that the whole crate has to keep:
//!
//! - They run on the main thread of the game, so nothing changes in between.
//! - An [`Obj`] that is kept from one such run to the next is only used after a check that it still
//!   exists, or through [`Held`].

mod api;
mod class;
#[cfg(test)]
pub mod fake;
mod held;
mod object;
mod scene;

pub use api::connect;
pub use class::{Class, FieldInfo, Image, Kind, Method, TypeInfo, images};
pub use held::Held;
pub use object::{Arg, Field, Obj, Plain, new_text};
pub use scene::{all_loaded, classes, log_once, scene_objects};

use std::fmt;

/// Why something in the game did not work, as a text for the player or the log.
#[derive(Clone, Debug, PartialEq, Eq)]
pub struct Error(String);

pub type Result<T> = std::result::Result<T, Error>;

impl fmt::Display for Error {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        f.write_str(&self.0)
    }
}

impl std::error::Error for Error {}

impl<T: Into<String>> From<T> for Error {
    fn from(text: T) -> Self {
        Self(text.into())
    }
}
