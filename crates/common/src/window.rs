//! Finds the window of the game.

use windows_sys::Win32::Foundation::{HWND, LPARAM, RECT};
use windows_sys::Win32::UI::WindowsAndMessaging::{
    EnumWindows, GW_OWNER, GetClassNameW, GetWindow, GetWindowRect, GetWindowThreadProcessId,
    IsWindowVisible,
};
use windows_sys::core::BOOL;

use crate::wide::from_wide;

struct Search {
    pid: u32,
    best: Option<HWND>,
    area: i32,
}

/// The process that owns a window.
#[expect(clippy::not_unsafe_ptr_arg_deref, reason = "a handle, not a pointer")]
pub fn window_process(window: HWND) -> u32 {
    let mut pid = 0;
    // SAFETY: Works with any window handle, even an invalid one.
    unsafe { GetWindowThreadProcessId(window, &mut pid) };
    pid
}

unsafe extern "system" fn check_window(window: HWND, param: LPARAM) -> BOOL {
    // SAFETY: `game_window` passes a search that outlives the enumeration.
    let search = unsafe { &mut *(param as *mut Search) };
    if window_process(window) != search.pid {
        return 1;
    }
    let mut class = [0; 64];
    let mut rect = RECT::default();
    // SAFETY: The window comes from the enumeration and the buffers match their sizes.
    unsafe {
        if IsWindowVisible(window) == 0 || !GetWindow(window, GW_OWNER).is_null() {
            return 1;
        }
        GetClassNameW(window, class.as_mut_ptr(), class.len() as i32);
        GetWindowRect(window, &mut rect);
    }
    if from_wide(&class) != "UnityWndClass" {
        return 1;
    }
    let area = (rect.right - rect.left) * (rect.bottom - rect.top);
    if search.best.is_none() || area > search.area {
        search.best = Some(window);
        search.area = area;
    }
    1
}

/// The largest visible window of Unity, `None` while the game is still starting.
pub fn game_window(pid: u32) -> Option<HWND> {
    let mut search = Search {
        pid,
        best: None,
        area: 0,
    };
    // SAFETY: The callback gets a valid search and runs only during the call.
    unsafe { EnumWindows(Some(check_window), &raw mut search as LPARAM) };
    search.best
}
