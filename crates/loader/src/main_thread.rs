//! Runs functions on the main thread of the game, through its window.

use std::ffi::c_void;
use std::os::windows::io::{AsRawHandle, OwnedHandle};
use std::ptr::null;
use std::sync::atomic::{AtomicBool, AtomicIsize, AtomicPtr, AtomicU8, Ordering};
use std::sync::{Arc, Once};

use trainer_common::handle::owned;
use trainer_common::loader_api::MainFn;
use windows_sys::Win32::Foundation::{HWND, LPARAM, LRESULT, WAIT_OBJECT_0, WPARAM};
use windows_sys::Win32::System::LibraryLoader::{GetModuleHandleW, GetProcAddress};
use windows_sys::Win32::System::Threading::{
    CreateEventW, INFINITE, SetEvent, WaitForSingleObject,
};
use windows_sys::Win32::UI::WindowsAndMessaging::{
    CallWindowProcW, GWLP_WNDPROC, GetWindowLongPtrW, PostMessageW, SetWindowLongPtrW, WM_APP,
    WNDPROC,
};
use windows_sys::core::{s, w};

const WM_TRAINER_RUN: u32 = WM_APP + 0x3A2;
const RUN_MAGIC: WPARAM = 0x534D;

const WAITING: u8 = 0;
const STARTED: u8 = 1;
const CANCELLED: u8 = 2;

static WINDOW: AtomicPtr<c_void> = AtomicPtr::new(std::ptr::null_mut());
static ORIGINAL_PROC: AtomicIsize = AtomicIsize::new(0);
static SHUTDOWN_WATCH: Once = Once::new();
static HAS_SHUT_DOWN: AtomicBool = AtomicBool::new(false);

/// One call, owned by the caller and by the message on its way.
struct Request {
    function: MainFn,
    context: *mut c_void,
    state: AtomicU8,
    done: OwnedHandle,
}

// SAFETY: Only the side that wins `claim` uses the context, and the caller waits for it.
unsafe impl Send for Request {}
// SAFETY: See above.
unsafe impl Sync for Request {}

impl Request {
    /// Moves on from `WAITING`. Only one of both sides succeeds.
    fn claim(&self, state: u8) -> bool {
        self.state
            .compare_exchange(WAITING, state, Ordering::AcqRel, Ordering::Acquire)
            .is_ok()
    }

    fn wait(&self, timeout_ms: u32) -> bool {
        // SAFETY: The request owns the event.
        unsafe { WaitForSingleObject(self.done.as_raw_handle(), timeout_ms) == WAIT_OBJECT_0 }
    }
}

unsafe extern "C" fn on_shutdown(_: *mut c_void) {
    HAS_SHUT_DOWN.store(true, Ordering::Release);
}

/// Notices when the IL2CPP runtime shuts down. The game still handles messages afterwards, but any
/// call into the runtime would crash it.
fn watch_shutdown() {
    type Install = unsafe extern "C" fn(*mut c_void, unsafe extern "C" fn(*mut c_void));
    // SAFETY: The names are zero-terminated, the export has this signature, and this DLL is never
    // unloaded.
    unsafe {
        let module = GetModuleHandleW(w!("GameAssembly.dll"));
        if let Some(install) = GetProcAddress(module, s!("il2cpp_profiler_install")) {
            let install =
                std::mem::transmute::<unsafe extern "system" fn() -> isize, Install>(install);
            install(std::ptr::null_mut(), on_shutdown);
        }
    }
}

unsafe extern "system" fn window_hook(
    window: HWND,
    message: u32,
    wparam: WPARAM,
    lparam: LPARAM,
) -> LRESULT {
    if message == WM_TRAINER_RUN && wparam == RUN_MAGIC {
        // SAFETY: `run_on_main` has handed this reference to the message.
        let request = unsafe { Arc::from_raw(lparam as *const Request) };
        SHUTDOWN_WATCH.call_once(watch_shutdown);
        if !HAS_SHUT_DOWN.load(Ordering::Acquire) && request.claim(STARTED) {
            // SAFETY: The caller waits until `done` is set, so its context is still valid.
            unsafe {
                (request.function)(request.context);
                SetEvent(request.done.as_raw_handle());
            }
        }
        return 1;
    }
    // SAFETY: `hook` has stored what `GetWindowLongPtrW` returned, which is a window procedure or
    // null.
    unsafe {
        let original = std::mem::transmute::<isize, WNDPROC>(ORIGINAL_PROC.load(Ordering::Acquire));
        CallWindowProcW(original, window, message, wparam, lparam)
    }
}

/// Listens to the messages of the game window. The hook stays until the game ends.
pub fn hook(window: HWND) {
    WINDOW.store(window, Ordering::Release);
    // SAFETY: The window belongs to this process, and this DLL is never unloaded.
    unsafe {
        ORIGINAL_PROC.store(GetWindowLongPtrW(window, GWLP_WNDPROC), Ordering::Release);
        SetWindowLongPtrW(window, GWLP_WNDPROC, window_hook as *const () as isize);
    }
}

/// Runs a function on the main thread and waits for it, see `LoaderApi::run_on_main`.
///
/// # Safety
///
/// The function must be safe to call with the context on another thread.
pub unsafe extern "C" fn run_on_main(
    function: MainFn,
    context: *mut c_void,
    timeout_ms: u32,
) -> bool {
    if HAS_SHUT_DOWN.load(Ordering::Acquire) {
        return false;
    }
    // SAFETY: Creates an unnamed event.
    let Some(done) = (unsafe { owned(CreateEventW(null(), 1, 0, null())) }) else {
        return false;
    };
    let request = Arc::new(Request {
        function,
        context,
        state: AtomicU8::new(WAITING),
        done,
    });
    let message = Arc::into_raw(Arc::clone(&request));
    // SAFETY: The hook takes over the reference in the message; if there is none, it is taken back
    // here.
    unsafe {
        let window = WINDOW.load(Ordering::Acquire);
        if PostMessageW(window, WM_TRAINER_RUN, RUN_MAGIC, message as LPARAM) == 0 {
            drop(Arc::from_raw(message));
            return false;
        }
    }
    if request.wait(timeout_ms) {
        return true;
    }
    // Once the function is running, only its end counts.
    !request.claim(CANCELLED) && request.wait(INFINITE)
}
