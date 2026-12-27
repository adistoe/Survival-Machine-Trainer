//! State of the window.

use std::cell::RefCell;
use std::rc::Rc;

/// A value that can be read while it is being replaced.
///
/// Windows often sends new messages before a function returns. Readers therefore get a handle to
/// the current value instead of a borrow, and changes never call Windows.
#[derive(Debug, Default)]
pub struct State<T>(RefCell<Rc<T>>);

impl<T> State<T> {
    pub fn new(value: T) -> Self {
        Self(RefCell::new(Rc::new(value)))
    }

    pub fn get(&self) -> Rc<T> {
        self.0.borrow().clone()
    }

    pub fn set(&self, value: T) {
        self.0.replace(Rc::new(value));
    }

    pub fn with<R>(&self, read: impl FnOnce(&T) -> R) -> R {
        read(&self.get())
    }
}

impl<T: Clone> State<T> {
    /// Changes the value. The function must not use the window.
    pub fn update<R>(&self, change: impl FnOnce(&mut T) -> R) -> R {
        change(Rc::make_mut(&mut self.0.borrow_mut()))
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn readers_keep_their_value() {
        let state = State::new(vec![1]);
        let old = state.get();
        state.update(|value| value.push(2));
        assert_eq!(*old, [1]);
        assert_eq!(*state.get(), [1, 2]);
    }
}
