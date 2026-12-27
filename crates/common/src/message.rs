//! Message boxes in front of the game.

use std::ptr::null_mut;

use windows_sys::Win32::UI::WindowsAndMessaging::{MB_TOPMOST, MESSAGEBOX_STYLE, MessageBoxW};
use windows_sys::core::w;

use crate::wide::wide;

/// Shows a message with one of the `MB_ICON...` icons and waits until it is closed.
pub fn message_box(text: &str, icon: MESSAGEBOX_STYLE) {
    let text = wide(text);
    // SAFETY: Both texts are zero-terminated.
    unsafe {
        MessageBoxW(
            null_mut(),
            text.as_ptr(),
            w!("Survival Machine Trainer"),
            icon | MB_TOPMOST,
        );
    }
}
