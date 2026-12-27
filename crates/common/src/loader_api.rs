//! Interface between `SMTrainerLoader.dll` (stays in the game) and `SMTrainerCore.dll`
//! (replaceable).

use std::ffi::{OsString, c_void};
use std::mem::transmute;
use std::os::windows::ffi::{OsStrExt, OsStringExt};
use std::path::{Path, PathBuf};
use std::ptr::null_mut;

use windows_sys::Win32::Foundation::{HWND, MAX_PATH};

use crate::module::Module;
use crate::wide::until_zero;

pub const LOADER_API_VERSION: u32 = 1;

pub const CORE_DLL: &str = "SMTrainerCore.dll";
pub const LOADER_DLL: &str = "SMTrainerLoader.dll";

/// Where the window opens the first time.
const DEFAULT_POSITION: i32 = 80;

/// A function for the main thread of the game, with its context.
pub type MainFn = unsafe extern "C" fn(*mut c_void);

/// What the loader offers to the core. Both can be of different versions, so the layout is fixed.
#[repr(C)]
pub struct LoaderApi {
    pub version: u32,
    /// Runs a function on the main thread of the game and waits up to that many milliseconds for
    /// its start. Returns false on timeout; the function is then guaranteed not to run anymore.
    /// `None` while `SMTrainer.exe` shows the window and waits for the game.
    pub run_on_main: Option<unsafe extern "C" fn(MainFn, *mut c_void, u32) -> bool>,
    /// Asks the loader to unload the mod and load the current `SMTrainerCore.dll` again.
    pub request_reload: Option<unsafe extern "C" fn()>,
    pub game_window: HWND,
    /// The folder of the EXE, the core and the log, with a trailing backslash.
    pub dir: [u16; MAX_PATH as usize],
    /// The window position, survives a reload.
    pub window_x: i32,
    pub window_y: i32,
}

impl LoaderApi {
    pub const fn new() -> Self {
        Self {
            version: LOADER_API_VERSION,
            run_on_main: None,
            request_reload: None,
            game_window: null_mut(),
            dir: [0; MAX_PATH as usize],
            window_x: DEFAULT_POSITION,
            window_y: DEFAULT_POSITION,
        }
    }

    /// Sets the folder. A path that is too long is left out.
    pub fn set_dir(&mut self, dir: &Path) {
        let path: Vec<u16> = dir
            .as_os_str()
            .encode_wide()
            .chain([u16::from(b'\\'), 0])
            .collect();
        if let Some(target) = self.dir.get_mut(..path.len()) {
            target.copy_from_slice(&path);
        }
    }

    pub fn dir(&self) -> PathBuf {
        PathBuf::from(OsString::from_wide(until_zero(&self.dir)))
    }
}

impl Default for LoaderApi {
    fn default() -> Self {
        Self::new()
    }
}

/// The name of the event for "the player has closed the window".
pub fn closed_event(pid: u32) -> String {
    format!("Local\\SMTrainerClosed_{pid}")
}

/// The name of the event for "load the core again".
pub fn reload_event(pid: u32) -> String {
    format!("Local\\SMTrainerReload_{pid}")
}

/// Starts the window on its own thread.
pub type CoreStart = unsafe extern "C" fn(*mut LoaderApi) -> bool;
/// Closes the window. Returns false if it hangs; the core must stay loaded then.
pub type CoreStop = unsafe extern "C" fn() -> bool;

/// The core DLL with its exports.
pub struct Core {
    module: Module,
    start: CoreStart,
    stop: CoreStop,
}

impl Core {
    /// Loads the core DLL, `None` if it cannot be loaded or is not a core.
    ///
    /// # Safety
    ///
    /// The file must be a `SMTrainerCore.dll`.
    pub unsafe fn load(path: &Path) -> Option<Self> {
        // SAFETY: The caller guarantees that this is a core DLL.
        let module = unsafe { Module::load(path) }?;
        let start = module.symbol(c"CoreStart")?;
        let stop = module.symbol(c"CoreStop")?;
        // SAFETY: These are the signatures of the exports.
        let (start, stop) = unsafe {
            (
                transmute::<unsafe extern "system" fn() -> isize, CoreStart>(start),
                transmute::<unsafe extern "system" fn() -> isize, CoreStop>(stop),
            )
        };
        Some(Self {
            module,
            start,
            stop,
        })
    }

    /// Opens the window.
    ///
    /// # Safety
    ///
    /// `api` must stay valid until `stop` has succeeded.
    pub unsafe fn start(&self, api: *mut LoaderApi) -> bool {
        // SAFETY: Passed on to the caller.
        unsafe { (self.start)(api) }
    }

    /// Closes the window and unloads the DLL. If the window hangs, it returns false and the DLL
    /// stays loaded.
    pub fn stop(self) -> bool {
        // SAFETY: The export has no requirements.
        let stopped = unsafe { (self.stop)() };
        if !stopped {
            self.module.leak();
        }
        stopped
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn dir_ends_with_a_backslash() {
        let mut api = LoaderApi::new();
        api.set_dir(Path::new(r"C:\Trainer"));
        assert_eq!(api.dir().as_os_str(), r"C:\Trainer\");
    }

    #[test]
    fn too_long_dir_is_left_out() {
        let mut api = LoaderApi::new();
        api.set_dir(Path::new(&"x".repeat(MAX_PATH as usize - 1)));
        assert!(api.dir().as_os_str().is_empty());
    }
}
