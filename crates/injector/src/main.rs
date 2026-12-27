//! `SMTrainer.exe` - attaches the mod to the running game or reloads it. Without the game, it
//! shows the window itself and waits, also after the game was closed.
#![windows_subsystem = "windows"]

mod process;

use std::os::windows::io::{AsRawHandle, OwnedHandle};
use std::path::PathBuf;
use std::process::ExitCode;
use std::ptr::{null, null_mut};
use std::thread::sleep;
use std::time::Duration;
use std::{env, iter};

use process::{LoadError, find_game, has_module, load_dll};
use trainer_common::handle::owned;
use trainer_common::loader_api::{
    CORE_DLL, Core, LOADER_DLL, LoaderApi, closed_event, reload_event,
};
use trainer_common::message::message_box;
use trainer_common::wide::wide;
use trainer_common::window::{game_window, window_process};
use windows_sys::Win32::Foundation::{
    ERROR_ALREADY_EXISTS, GetLastError, HWND, WAIT_OBJECT_0, WAIT_TIMEOUT,
};
use windows_sys::Win32::System::Threading::{
    CreateEventW, CreateMutexW, EVENT_MODIFY_STATE, OpenEventW, OpenProcess, PROCESS_SYNCHRONIZE,
    SetEvent, WaitForMultipleObjects,
};
use windows_sys::Win32::UI::HiDpi::{
    DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2, SetProcessDpiAwarenessContext,
};
use windows_sys::Win32::UI::WindowsAndMessaging::{
    FindWindowExW, FindWindowW, IsIconic, IsWindow, MB_ICONERROR, MB_ICONINFORMATION,
    MB_ICONWARNING, MESSAGEBOX_STYLE, SW_RESTORE, SW_SHOWMINNOACTIVE, SetForegroundWindow,
    ShowWindow,
};
use windows_sys::core::{PCWSTR, w};

const WINDOW_CLASS: PCWSTR = w!("SMTrainerWnd");

/// Ends the program with a message.
struct Failure {
    text: &'static str,
    icon: MESSAGEBOX_STYLE,
}

const fn error(text: &'static str) -> Failure {
    Failure {
        text,
        icon: MB_ICONERROR,
    }
}

/// The path of a file next to the EXE.
fn path_of(file: &str) -> PathBuf {
    env::current_exe().unwrap_or_default().with_file_name(file)
}

fn check_files() -> Result<(), Failure> {
    if !path_of(CORE_DLL).exists() {
        return Err(error(
            "SMTrainerCore.dll is missing. It must be in the same folder as SMTrainer.exe.",
        ));
    }
    if !path_of(LOADER_DLL).exists() {
        return Err(error(
            "SMTrainerLoader.dll is missing. It must be in the same folder as SMTrainer.exe.",
        ));
    }
    Ok(())
}

/// The trainer window that a process shows.
fn trainer_window(pid: u32) -> Option<HWND> {
    let next = |after: HWND| {
        // SAFETY: The class name is zero-terminated.
        let window = unsafe { FindWindowExW(null_mut(), after, WINDOW_CLASS, null()) };
        (!window.is_null()).then_some(window)
    };
    iter::successors(next(null_mut()), |&window| next(window))
        .find(|&window| window_process(window) == pid)
}

fn is_minimized(window: HWND) -> bool {
    // SAFETY: Works with any window handle.
    unsafe { IsIconic(window) != 0 }
}

/// Shows the trainer window until the game is there. Returns `None` if the player closed it before.
fn wait_for_game(minimized: bool) -> Result<Option<u32>, Failure> {
    const FAILED: Failure =
        error("The trainer could not be started.\nAn antivirus program may be blocking it.");
    // SAFETY: This is the core that belongs to this program.
    let core = unsafe { Core::load(&path_of(CORE_DLL)) }.ok_or(FAILED)?;
    let mut api = Box::new(LoaderApi::new());
    if let Some(dir) = path_of(CORE_DLL).parent() {
        api.set_dir(dir);
    }
    let api = Box::into_raw(api);
    // SAFETY: The interface is only freed after the core has stopped.
    if !unsafe { core.start(api) } {
        return Err(FAILED);
    }

    let window = trainer_window(std::process::id()).unwrap_or_default();
    if minimized {
        // SAFETY: Works with any window handle.
        unsafe { ShowWindow(window, SW_SHOWMINNOACTIVE) };
    }
    let mut game = None;
    // SAFETY: Works with any window handle.
    while unsafe { IsWindow(window) } != 0 {
        game = find_game().filter(|&pid| game_window(pid).is_some());
        if game.is_some() {
            break;
        }
        sleep(Duration::from_millis(500));
    }
    // Saves the settings; the window in the game reads them.
    if core.stop() {
        // SAFETY: Comes from `Box::into_raw`, and the core that used it is gone.
        drop(unsafe { Box::from_raw(api) });
    }
    Ok(game)
}

/// Loads the mod into the game or reloads it.
fn attach(pid: u32) -> Result<(), Failure> {
    // The versions 0.1.0 and 0.2.0 were loaded directly and cannot be replaced.
    if has_module(pid, CORE_DLL) {
        return Err(Failure {
            text: "An old version of the editor is still running in the game.\n\n\
                   Quit Survival Machine completely once and start it again. \
                   From this version on, updates can be loaded without restarting.",
            icon: MB_ICONINFORMATION,
        });
    }
    if has_module(pid, LOADER_DLL) {
        return reload(pid);
    }
    check_files()?;
    match load_dll(pid, &path_of(LOADER_DLL)) {
        Err(LoadError::NoAccess) => Err(error(
            "No access to the game. Is it running as administrator? Then start the trainer as administrator too.",
        )),
        Err(LoadError::Failed) => Err(error(
            "The trainer could not be loaded.\nAn antivirus program may be blocking it.",
        )),
        Ok(()) => Ok(()),
    }
}

/// Replaces the mod that is already in the game.
fn reload(pid: u32) -> Result<(), Failure> {
    let name = wide(reload_event(pid));
    // SAFETY: The name is zero-terminated and the event is open while it is set.
    unsafe {
        let event = owned(OpenEventW(EVENT_MODIFY_STATE, 0, name.as_ptr())).ok_or(Failure {
            text: "The editor is loaded but not responding. Restart the game if this persists.",
            icon: MB_ICONWARNING,
        })?;
        SetEvent(event.as_raw_handle());
    }
    Ok(())
}

/// How the time with the game has ended.
enum End {
    GameClosed { minimized: bool },
    TrainerClosed,
}

/// Waits until the game ends or the player closes the trainer.
fn wait_for_end(pid: u32, closed: &OwnedHandle, mut minimized: bool) -> End {
    // SAFETY: Works with any process ID.
    let Some(game) = (unsafe { owned(OpenProcess(PROCESS_SYNCHRONIZE, 0, pid)) }) else {
        return End::TrainerClosed;
    };
    let handles = [closed.as_raw_handle(), game.as_raw_handle()];
    loop {
        // SAFETY: Both handles are open.
        let wait =
            unsafe { WaitForMultipleObjects(handles.len() as u32, handles.as_ptr(), 0, 1000) };
        if wait == WAIT_OBJECT_0 + 1 {
            return End::GameClosed { minimized };
        }
        if wait != WAIT_TIMEOUT {
            return End::TrainerClosed;
        }
        if let Some(window) = trainer_window(pid) {
            minimized = is_minimized(window);
        }
    }
}

/// Leaves the work to the trainer that is already running.
fn activate_other(game: Option<u32>) -> Result<(), Failure> {
    if let Some(pid) = game.filter(|&pid| has_module(pid, LOADER_DLL)) {
        return attach(pid);
    }
    // SAFETY: The class name is zero-terminated; the other functions work with any window handle.
    unsafe {
        let window = FindWindowW(WINDOW_CLASS, null());
        if !window.is_null() {
            if is_minimized(window) {
                ShowWindow(window, SW_RESTORE);
            }
            SetForegroundWindow(window);
        }
    }
    Ok(())
}

fn run() -> Result<(), Failure> {
    // SAFETY: The name is zero-terminated. The mutex marks this program as running until it ends.
    let (_running, first) = unsafe {
        let mutex = owned(CreateMutexW(null(), 0, w!("Local\\SMTrainerRunning")));
        (mutex, GetLastError() != ERROR_ALREADY_EXISTS)
    };
    // SAFETY: No requirements. The game uses the same setting.
    unsafe { SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2) };
    if !first {
        return activate_other(find_game());
    }
    let mut minimized = false;
    loop {
        let ready = |&pid: &u32| game_window(pid).is_some() || has_module(pid, LOADER_DLL);
        let pid = match find_game().filter(ready) {
            Some(pid) => pid,
            None => {
                check_files()?;
                let Some(pid) = wait_for_game(minimized)? else {
                    return Ok(());
                };
                pid
            }
        };
        let name = wide(closed_event(pid));
        // SAFETY: The name is zero-terminated.
        let closed = unsafe { owned(CreateEventW(null(), 1, 0, name.as_ptr())) };
        attach(pid)?;
        let Some(closed) = closed else {
            return Ok(());
        };
        match wait_for_end(pid, &closed, minimized) {
            End::GameClosed { minimized: last } => minimized = last,
            End::TrainerClosed => return Ok(()),
        }
    }
}

fn main() -> ExitCode {
    match run() {
        Ok(()) => ExitCode::SUCCESS,
        Err(failure) => {
            message_box(failure.text, failure.icon);
            ExitCode::FAILURE
        }
    }
}
