//! `SMTrainerCore.dll`: the mod window. Runs inside the game; the loader attaches and detaches it.
//! Until the game is there, `SMTrainer.exe` shows the same window.
//!
//! All access to game objects runs on the main thread of the game, see `app::run_on_main`.
#![allow(non_snake_case, reason = "the name of the DLL")]

mod app;
pub mod game;
pub mod lang;
mod settings;
mod sync;
pub mod ui;
pub mod unity;
mod win;

use std::panic;
use std::ptr::null_mut;

use trainer_common::loader_api::{LOADER_API_VERSION, LoaderApi};
use windows_sys::Win32::Foundation::HINSTANCE;
use windows_sys::Win32::System::LibraryLoader::{
    GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
    GetModuleHandleExW,
};
use windows_sys::Win32::UI::WindowsAndMessaging::{MB_ICONERROR, MB_TOPMOST};

use settings::Settings;
use ui::{Example, window};
use win::Window;

/// The module that contains this code.
fn this_module() -> HINSTANCE {
    let flags =
        GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT;
    let mut module = null_mut();
    // SAFETY: With this flag the name is any address in the module.
    unsafe { GetModuleHandleExW(flags, this_module as *const u16, &mut module) };
    module
}

fn connect_to_game() -> bool {
    let Err(missing) = unity::connect() else {
        return true;
    };
    log!("Missing exports: {missing}");
    Window(null_mut()).message_box(
        "This game version is not supported (see SMTrainer.log).",
        "SM Trainer",
        MB_ICONERROR | MB_TOPMOST,
    );
    false
}

/// Opens the window, with invented content if there is an example. Returns false if the loader does
/// not fit, the game is not supported or the window cannot be opened.
///
/// # Safety
///
/// `api` must be null or point to an interface that stays valid until `CoreStop` has returned true.
pub unsafe fn start(api: *mut LoaderApi, example: Option<fn() -> Example>) -> bool {
    // SAFETY: The caller guarantees a valid pointer.
    let version = unsafe { api.as_ref() }.map(|api| api.version);
    if version != Some(LOADER_API_VERSION) {
        return false;
    }
    // SAFETY: The caller guarantees that the interface stays valid.
    unsafe { app::connect(api) };
    panic::set_hook(Box::new(|info| log!("{info}")));
    let is_in_game = app::is_in_game();
    let waiting = if is_in_game {
        ""
    } else {
        ", waiting for the game"
    };
    log!("Editor {} started{waiting}", app::VERSION);
    let settings = Settings::find(&app::dir().unwrap_or_default());
    ui::restore_language(&settings);
    if is_in_game && example.is_none() && !connect_to_game() {
        return false;
    }
    window::open(this_module(), settings, example)
}

/// Opens the window.
///
/// # Safety
///
/// See `start`.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn CoreStart(api: *mut LoaderApi) -> bool {
    // SAFETY: The caller guarantees a valid interface.
    unsafe { start(api, None) }
}

/// Closes the window. Returns false if it hangs; the DLL must stay loaded then.
#[unsafe(no_mangle)]
pub extern "C" fn CoreStop() -> bool {
    window::close()
}
