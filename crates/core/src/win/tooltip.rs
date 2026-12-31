//! A text that shows up when the mouse rests on a part of a control.

use std::cell::RefCell;
use std::ptr::null;

use trainer_common::wide::wide;
use windows_sys::Win32::Foundation::{HINSTANCE, LPARAM, RECT};
use windows_sys::Win32::UI::Controls::{
    TOOLTIPS_CLASSW, TTDT_AUTOPOP, TTF_SUBCLASS, TTM_ADDTOOLW, TTM_NEWTOOLRECTW, TTM_POP,
    TTM_SETDELAYTIME, TTM_SETMAXTIPWIDTH, TTM_UPDATETIPTEXTW, TTS_ALWAYSTIP, TTS_NOPREFIX,
    TTTOOLINFOW,
};
use windows_sys::Win32::UI::WindowsAndMessaging::{CW_USEDEFAULT, CreateWindowExW, WS_POPUP};

use super::Window;
use super::common_controls::use_dark_theme;

pub struct Tooltip {
    window: Window,
    control: Window,
    shown: RefCell<(String, [i32; 4])>,
}

impl Tooltip {
    pub fn new(control: Window, instance: HINSTANCE) -> Self {
        // SAFETY: The class name is zero-terminated. The window of the control owns the tooltip and
        // destroys it.
        let window = Window(unsafe {
            CreateWindowExW(
                0,
                TOOLTIPS_CLASSW,
                null(),
                WS_POPUP | TTS_ALWAYSTIP | TTS_NOPREFIX,
                CW_USEDEFAULT,
                CW_USEDEFAULT,
                CW_USEDEFAULT,
                CW_USEDEFAULT,
                control.0,
                std::ptr::null_mut(),
                instance,
                null(),
            )
        });
        use_dark_theme(window);
        let tooltip = Self {
            window,
            control,
            shown: RefCell::default(),
        };
        tooltip.send(TTM_ADDTOOLW, "", RECT::default());
        tooltip
    }

    /// One that breaks long texts into lines.
    pub fn wrapped(control: Window, instance: HINSTANCE, width: i32) -> Self {
        let tooltip = Self::new(control, instance);
        let window = tooltip.window;
        window.send_number(TTM_SETMAXTIPWIDTH, 0, width as LPARAM);
        // Long texts stay as long as Windows allows.
        window.send_number(TTM_SETDELAYTIME, TTDT_AUTOPOP as usize, 32_000);
        tooltip
    }

    fn send(&self, message: u32, text: &str, rect: RECT) {
        let mut text = wide(text);
        let mut tool = TTTOOLINFOW {
            cbSize: size_of::<TTTOOLINFOW>() as u32,
            uFlags: TTF_SUBCLASS,
            hwnd: self.control.0,
            uId: 1,
            rect,
            lpszText: text.as_mut_ptr(),
            ..Default::default()
        };
        // SAFETY: The structure is complete, and the tooltip copies the text.
        unsafe { self.window.send(message, 0, (&raw mut tool) as LPARAM) };
    }

    /// Sets the text for a part of the control. There is none if the text is empty.
    pub fn set(&self, text: &str, rect: RECT) {
        let new = (
            text.to_owned(),
            [rect.left, rect.top, rect.right, rect.bottom],
        );
        if *self.shown.borrow() == new {
            return;
        }
        self.shown.replace(new);
        self.window.send_number(TTM_POP, 0, 0);
        self.send(TTM_UPDATETIPTEXTW, text, rect);
        self.send(TTM_NEWTOOLRECTW, text, rect);
    }
}
