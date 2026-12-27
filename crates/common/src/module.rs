//! Loaded DLLs.

use std::ffi::{CStr, OsStr, OsString};
use std::mem::ManuallyDrop;
use std::os::windows::ffi::OsStringExt;
use std::path::PathBuf;

use windows_sys::Win32::Foundation::{FARPROC, FreeLibrary, HMODULE, MAX_PATH};
use windows_sys::Win32::System::LibraryLoader::{GetModuleFileNameW, GetProcAddress, LoadLibraryW};

use crate::wide::wide;

/// A DLL that is unloaded on drop.
pub struct Module(HMODULE);

impl Module {
    /// Loads a DLL.
    ///
    /// # Safety
    ///
    /// Runs the initialization code of the DLL, so it must be trusted. Nothing from the DLL may be
    /// used after the drop.
    pub unsafe fn load(path: impl AsRef<OsStr>) -> Option<Self> {
        let path = wide(path);
        // SAFETY: The path is zero-terminated; the caller trusts the DLL.
        let module = unsafe { LoadLibraryW(path.as_ptr()) };
        (!module.is_null()).then_some(Self(module))
    }

    /// Looks up an exported function.
    pub fn symbol(&self, name: &CStr) -> FARPROC {
        // SAFETY: The module is loaded and the name is zero-terminated.
        unsafe { GetProcAddress(self.0, name.as_ptr().cast()) }
    }

    /// Keeps the DLL loaded until the process ends.
    pub fn leak(self) {
        let _ = ManuallyDrop::new(self);
    }
}

impl Drop for Module {
    fn drop(&mut self) {
        // SAFETY: The module was loaded by `load`.
        unsafe { FreeLibrary(self.0) };
    }
}

/// The path of a loaded module.
#[expect(clippy::not_unsafe_ptr_arg_deref, reason = "a handle, not a pointer")]
pub fn module_path(module: HMODULE) -> PathBuf {
    let mut path = [0; MAX_PATH as usize];
    // SAFETY: The size matches the buffer; an unknown module only gives an empty path.
    let len = unsafe { GetModuleFileNameW(module, path.as_mut_ptr(), MAX_PATH) };
    PathBuf::from(OsString::from_wide(&path[..len as usize]))
}
