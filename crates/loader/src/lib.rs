//! `SMTrainerLoader.dll` - stays in the game and loads the actual mod (`SMTrainerCore.dll`) from
//! a copy, so the mod can be replaced while the game is running ("Reload" or start `SMTrainer.exe`
//! again).
#![allow(non_snake_case, reason = "the name of the DLL")]

mod main_thread;

use std::cell::UnsafeCell;
use std::ffi::c_void;
use std::os::windows::io::{AsRawHandle, OwnedHandle};
use std::path::{Path, PathBuf};
use std::ptr::{null, null_mut};
use std::sync::OnceLock;
use std::thread::sleep;
use std::time::Duration;
use std::{env, fs, process};

use trainer_common::handle::owned;
use trainer_common::loader_api::{CORE_DLL, Core, LoaderApi, reload_event};
use trainer_common::message::message_box;
use trainer_common::module::module_path;
use trainer_common::wide::wide;
use trainer_common::window::game_window;
use windows_sys::Win32::Foundation::HINSTANCE;
use windows_sys::Win32::System::LibraryLoader::{DisableThreadLibraryCalls, GetModuleHandleW};
use windows_sys::Win32::System::SystemInformation::GetTickCount;
use windows_sys::Win32::System::SystemServices::DLL_PROCESS_ATTACH;
use windows_sys::Win32::System::Threading::{
    CreateEventW, CreateThread, INFINITE, SetEvent, WaitForSingleObject,
};
use windows_sys::Win32::UI::WindowsAndMessaging::MB_ICONERROR;
use windows_sys::core::{BOOL, w};

/// The interface for the core. It lives as long as the game, because this DLL is never unloaded.
struct SharedApi(UnsafeCell<LoaderApi>);

// SAFETY: The loader only writes while no core is running; afterwards it belongs to the core.
unsafe impl Sync for SharedApi {}

static API: SharedApi = SharedApi(UnsafeCell::new(LoaderApi::new()));
static RELOAD: OnceLock<OwnedHandle> = OnceLock::new();

unsafe extern "C" fn request_reload() {
    if let Some(event) = RELOAD.get() {
        // SAFETY: The event is never closed.
        unsafe { SetEvent(event.as_raw_handle()) };
    }
}

/// The running core and the copy it was loaded from.
struct RunningCore {
    core: Core,
    file: PathBuf,
}

impl RunningCore {
    fn start(dir: &Path) -> Option<Self> {
        let folder = env::temp_dir().join("SMTrainer");
        // It usually exists already; anything else shows when copying.
        let _ = fs::create_dir(&folder);
        // SAFETY: No requirements.
        let ticks = unsafe { GetTickCount() };
        let file = folder.join(format!("core_{}_{ticks}.dll", process::id()));
        if fs::copy(dir.join(CORE_DLL), &file).is_err() {
            message_box(
                "SMTrainerCore.dll was not found or is locked.\nIt must be in the same folder as SMTrainer.exe.",
                MB_ICONERROR,
            );
            return None;
        }
        // SAFETY: This is the core that belongs to this loader, and the interface lives as long as
        // the game.
        let core = unsafe { Core::load(&file).filter(|core| core.start(API.0.get())) };
        if core.is_none() {
            let _ = fs::remove_file(&file);
            message_box(
                "The editor could not be started (antivirus? Details may be in SMTrainer.log).",
                MB_ICONERROR,
            );
        }
        Some(Self { core: core?, file })
    }

    /// If the core hangs, it stays in memory instead of risking a crash.
    fn stop(self) {
        if self.core.stop() {
            let _ = fs::remove_file(self.file);
        }
    }
}

/// Asks ten times per second, for up to a minute.
fn wait_for<T>(find: impl Fn() -> Option<T>) -> Option<T> {
    (0..600).find_map(|_| {
        let found = find();
        if found.is_none() {
            sleep(Duration::from_millis(100));
        }
        found
    })
}

unsafe extern "system" fn loader_thread(_: *mut c_void) -> u32 {
    // SAFETY: The name is zero-terminated.
    let engine = wait_for(|| unsafe {
        let module = GetModuleHandleW(w!("GameAssembly.dll"));
        (!module.is_null()).then_some(())
    });
    let Some(window) = engine.and_then(|()| wait_for(|| game_window(process::id()))) else {
        message_box(
            "Survival Machine was not detected (GameAssembly.dll or game window missing).",
            MB_ICONERROR,
        );
        return 0;
    };
    // SAFETY: No core is running yet, so nothing else uses the interface.
    let dir = unsafe {
        let api = &mut *API.0.get();
        api.game_window = window;
        api.dir()
    };
    main_thread::hook(window);
    let mut core = RunningCore::start(&dir);
    loop {
        if let Some(event) = RELOAD.get() {
            // SAFETY: The event is never closed.
            unsafe { WaitForSingleObject(event.as_raw_handle(), INFINITE) };
        }
        if let Some(core) = core.take() {
            core.stop();
        }
        core = RunningCore::start(&dir);
    }
}

/// Entry point of the DLL.
///
/// # Safety
///
/// Only Windows may call it.
#[unsafe(no_mangle)]
pub unsafe extern "system" fn DllMain(instance: HINSTANCE, reason: u32, _: *mut c_void) -> BOOL {
    if reason != DLL_PROCESS_ATTACH {
        return 1;
    }
    let name = wide(reload_event(process::id()));
    // SAFETY: Nothing else runs in this DLL yet, and the name is zero-terminated.
    unsafe {
        DisableThreadLibraryCalls(instance);
        let api = &mut *API.0.get();
        api.run_on_main = Some(main_thread::run_on_main);
        api.request_reload = Some(request_reload);
        if let Some(dir) = module_path(instance).parent() {
            api.set_dir(dir);
        }
        // Resets itself after each reload.
        let Some(event) = owned(CreateEventW(null(), 0, 0, name.as_ptr())) else {
            return 0;
        };
        let _ = RELOAD.set(event);
        drop(owned(CreateThread(
            null(),
            0,
            Some(loader_thread),
            null(),
            0,
            null_mut(),
        )));
    }
    1
}
