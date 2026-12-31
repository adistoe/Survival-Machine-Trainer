//! Thin wrappers around the parts of the Windows API that the window uses.

pub mod combo;
pub mod common_controls;
pub mod gdi;
pub mod list;
pub mod shapes;
pub mod text;
pub mod tooltip;
pub mod window;

pub use combo::Combo;
pub use list::List;
pub use text::compare_texts;
pub use tooltip::Tooltip;
pub use window::Window;

#[cfg(test)]
pub mod testing {
    use std::ptr::{null, null_mut};

    use windows_sys::Win32::UI::Controls::{LVS_REPORT, LVS_SINGLESEL, WC_LISTVIEWW};
    use windows_sys::Win32::UI::WindowsAndMessaging::{CreateWindowExW, WS_POPUP};

    use super::{List, Window, common_controls};

    /// An invisible list without a parent.
    pub struct TempList(pub List);

    impl TempList {
        pub fn new() -> Self {
            // Without version 6 it only registers the class, which is enough here.
            let _ = common_controls::load();
            let style = WS_POPUP | LVS_REPORT | LVS_SINGLESEL;
            // SAFETY: The class exists.
            let window = unsafe {
                CreateWindowExW(
                    0,
                    WC_LISTVIEWW,
                    null(),
                    style,
                    0,
                    0,
                    400,
                    300,
                    null_mut(),
                    null_mut(),
                    null_mut(),
                    null(),
                )
            };
            assert!(!window.is_null());
            Self(List(Window(window)))
        }
    }

    impl Drop for TempList {
        fn drop(&mut self) {
            self.0.destroy();
        }
    }
}
