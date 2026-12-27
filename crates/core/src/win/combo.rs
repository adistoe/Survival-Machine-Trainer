//! Drop-down lists.

use trainer_common::wide::{from_wide, wide};
use windows_sys::Win32::Foundation::LPARAM;
use windows_sys::Win32::UI::WindowsAndMessaging::{
    CB_ADDSTRING, CB_GETCURSEL, CB_GETLBTEXT, CB_GETLBTEXTLEN, CB_RESETCONTENT, CB_SETCURSEL,
    CB_SETITEMDATA, CB_SETITEMHEIGHT,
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

    /// The text of an entry.
    pub fn entry(self, index: usize) -> String {
        let length = self.0.send_number(CB_GETLBTEXTLEN, index, 0);
        let Ok(length) = usize::try_from(length) else {
            return String::new();
        };
        let mut text = vec![0u16; length + 1];
        // SAFETY: The text and its zero fit.
        unsafe {
            self.0
                .send(CB_GETLBTEXT, index, text.as_mut_ptr() as LPARAM)
        };
        from_wide(&text)
    }

    /// The height of the closed list and of each entry.
    pub fn set_heights(self, closed: i32, entry: i32) {
        self.0
            .send_number(CB_SETITEMHEIGHT, usize::MAX, closed as LPARAM);
        self.0.send_number(CB_SETITEMHEIGHT, 0, entry as LPARAM);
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
