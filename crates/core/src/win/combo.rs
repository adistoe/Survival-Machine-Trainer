//! Drop-down lists.

use trainer_common::wide::wide;
use windows_sys::Win32::Foundation::LPARAM;
use windows_sys::Win32::UI::WindowsAndMessaging::{
    CB_ADDSTRING, CB_GETCURSEL, CB_RESETCONTENT, CB_SETCURSEL, CB_SETITEMDATA,
};

use super::Window;

#[derive(Clone, Copy, Debug)]
pub struct Combo(pub Window);

impl Combo {
    /// The number of the chosen entry.
    pub fn selected(self) -> Option<usize> {
        usize::try_from(self.0.send_number(CB_GETCURSEL, 0, 0)).ok()
    }

    pub fn select(self, index: usize) {
        self.0.send_number(CB_SETCURSEL, index, 0);
    }

    pub fn clear(self) {
        self.0.send_number(CB_RESETCONTENT, 0, 0);
    }

    /// Adds an entry with a number that belongs to it.
    pub fn add(self, text: &str, data: usize) {
        let text = wide(text);
        // SAFETY: The text is zero-terminated and copied by the list.
        let index = unsafe { self.0.send(CB_ADDSTRING, 0, text.as_ptr() as LPARAM) };
        if let Ok(index) = usize::try_from(index) {
            self.0.send_number(CB_SETITEMDATA, index, data as LPARAM);
        }
    }

    /// Replaces all entries and chooses one.
    pub fn fill<T: AsRef<str>>(self, entries: impl IntoIterator<Item = T>, selected: usize) {
        self.clear();
        for (index, entry) in entries.into_iter().enumerate() {
            self.add(entry.as_ref(), index);
        }
        self.select(selected);
    }
}
