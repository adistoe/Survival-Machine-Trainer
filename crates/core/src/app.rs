//! Basics of the mod: loader, log and access to the main thread of the game.

use std::ffi::c_void;
use std::fmt;
use std::fs::OpenOptions;
use std::io::Write;
use std::panic::{AssertUnwindSafe, catch_unwind};
use std::path::PathBuf;
use std::sync::OnceLock;
use std::sync::atomic::{AtomicPtr, Ordering};
use std::time::Duration;

use trainer_common::loader_api::LoaderApi;
use windows_sys::Win32::Foundation::HWND;
use windows_sys::Win32::Foundation::SYSTEMTIME;
use windows_sys::Win32::System::SystemInformation::GetLocalTime;

pub const VERSION: &str = concat!("v", env!("CARGO_PKG_VERSION"));

const MAIN_THREAD_TIMEOUT: Duration = Duration::from_secs(15);

static LOADER: AtomicPtr<LoaderApi> = AtomicPtr::new(std::ptr::null_mut());
static LOG_FILE: OnceLock<PathBuf> = OnceLock::new();

/// Connects the mod to its loader.
///
/// # Safety
///
/// The interface must stay valid until the mod is unloaded.
pub unsafe fn connect(loader: *mut LoaderApi) {
    LOADER.store(loader, Ordering::Release);
    if let Some(dir) = dir() {
        let _ = LOG_FILE.set(dir.join("SMTrainer.log"));
    }
}

fn loader() -> Option<&'static LoaderApi> {
    // SAFETY: `connect` requires a valid interface. Only the window position changes later, and it
    // is accessed through raw pointers.
    unsafe { LOADER.load(Ordering::Acquire).as_ref() }
}

/// The folder of the trainer.
pub fn dir() -> Option<PathBuf> {
    loader().map(LoaderApi::dir)
}

/// Whether the mod runs in the game. Otherwise `SMTrainer.exe` shows the window and waits.
pub fn is_in_game() -> bool {
    loader().is_some_and(|loader| loader.run_on_main.is_some())
}

/// The window of the game, `None` while waiting for it.
pub fn game_window() -> Option<HWND> {
    loader()
        .map(|loader| loader.game_window)
        .filter(|window| !window.is_null())
}

/// Where the window was before the last reload.
pub fn window_position() -> Option<(i32, i32)> {
    let loader = LOADER.load(Ordering::Acquire);
    // SAFETY: See `loader`; only the thread of the window uses the position.
    (!loader.is_null()).then(|| unsafe { ((*loader).window_x, (*loader).window_y) })
}

/// Remembers the window position for the next reload.
pub fn set_window_position(x: i32, y: i32) {
    let loader = LOADER.load(Ordering::Acquire);
    if !loader.is_null() {
        // SAFETY: See `window_position`.
        unsafe {
            (*loader).window_x = x;
            (*loader).window_y = y;
        }
    }
}

/// Asks the loader to load the mod again.
pub fn request_reload() {
    if let Some(reload) = loader().and_then(|loader| loader.request_reload) {
        // SAFETY: The function has no requirements.
        unsafe { reload() };
    }
}

pub fn local_time() -> SYSTEMTIME {
    let mut time = SYSTEMTIME::default();
    // SAFETY: Fills the given structure.
    unsafe { GetLocalTime(&mut time) };
    time
}

/// Appends a line to `SMTrainer.log`, see the macro `log!`.
pub fn write_log(text: fmt::Arguments<'_>) {
    let file = LOG_FILE
        .get()
        .and_then(|p| OpenOptions::new().create(true).append(true).open(p).ok());
    let Some(mut file) = file else {
        return;
    };
    let t = local_time();
    let line = format!(
        "{:04}-{:02}-{:02} {:02}:{:02}:{:02} {text}\r\n",
        t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond
    );
    // Without a log the mod still works.
    let _ = file.write_all(line.as_bytes());
}

/// Appends a line to `SMTrainer.log`.
#[macro_export]
macro_rules! log {
    ($($arg:tt)*) => {
        $crate::app::write_log(format_args!($($arg)*))
    };
}

struct MainCall<F, R> {
    function: Option<F>,
    result: Option<R>,
}

unsafe extern "C" fn trampoline<F: FnOnce() -> R, R>(context: *mut c_void) {
    // SAFETY: `run_on_main_within` passes a call with these types and waits for it.
    let call = unsafe { &mut *context.cast::<MainCall<F, R>>() };
    // The game must not see a panic; the panic hook has logged it.
    call.result = call
        .function
        .take()
        .and_then(|function| catch_unwind(AssertUnwindSafe(function)).ok());
}

/// Runs a function on the main thread of the game and waits for it. Returns `None` without a game
/// or if the game did not respond in time; the function has not run then.
pub fn run_on_main<R: Send>(function: impl FnOnce() -> R + Send) -> Option<R> {
    run_on_main_within(MAIN_THREAD_TIMEOUT, function)
}

/// Like `run_on_main` with another time limit.
pub fn run_on_main_within<F, R>(timeout: Duration, function: F) -> Option<R>
where
    F: FnOnce() -> R + Send,
    R: Send,
{
    let run = loader()?.run_on_main?;
    let mut call = MainCall {
        function: Some(function),
        result: None,
    };
    // SAFETY: The loader either runs the function before it returns or never, so it does not
    // outlive `call`. Everything in it may move to another thread.
    unsafe {
        run(
            trampoline::<F, R>,
            (&raw mut call).cast(),
            timeout.as_millis() as u32,
        );
    }
    call.result
}
