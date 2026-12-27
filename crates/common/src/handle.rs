//! Ownership of Windows handles.

use std::os::windows::io::{FromRawHandle, OwnedHandle};

use windows_sys::Win32::Foundation::{HANDLE, INVALID_HANDLE_VALUE};

/// Takes ownership of the handle that a Windows function has returned, `None` if that failed.
///
/// # Safety
///
/// The handle must be null, `INVALID_HANDLE_VALUE` or an open handle that nothing else closes.
pub unsafe fn owned(handle: HANDLE) -> Option<OwnedHandle> {
    if handle.is_null() || handle == INVALID_HANDLE_VALUE {
        return None;
    }
    // SAFETY: The caller hands over an open handle.
    Some(unsafe { OwnedHandle::from_raw_handle(handle) })
}
