//! The main window and its thread.

use std::cell::Cell;
use std::os::windows::io::AsRawHandle;
use std::panic::{AssertUnwindSafe, catch_unwind};
use std::process;
use std::ptr::{null, null_mut};
use std::rc::Rc;
use std::sync::atomic::{AtomicPtr, Ordering};
use std::sync::{Mutex, MutexGuard, PoisonError, mpsc};
use std::thread::{self, JoinHandle};
use std::time::Duration;

use trainer_common::handle::owned;
use trainer_common::loader_api::closed_event;
use trainer_common::wide::wide;
use windows_sys::Win32::Foundation::{
    HINSTANCE, HWND, LPARAM, LRESULT, POINT, RECT, WAIT_OBJECT_0, WPARAM,
};
use windows_sys::Win32::Graphics::Gdi::{
    GetMonitorInfoW, HBRUSH, HMONITOR, MONITOR_DEFAULTTONEAREST, MONITOR_DEFAULTTONULL,
    MONITORINFO, MonitorFromRect, MonitorFromWindow,
};
use windows_sys::Win32::System::SystemInformation::GetTickCount;
use windows_sys::Win32::System::Threading::{
    EVENT_MODIFY_STATE, OpenEventW, SetEvent, WaitForSingleObject,
};
use windows_sys::Win32::UI::Controls::{
    CDRF_SKIPDEFAULT, DRAWITEMSTRUCT, LVIF_STATE, LVIS_SELECTED, LVN_COLUMNCLICK, LVN_ITEMCHANGED,
    NM_CUSTOMDRAW, NMCUSTOMDRAW, NMHDR, NMLISTVIEW,
};
use windows_sys::Win32::UI::WindowsAndMessaging::{
    CreateWindowExW, DefWindowProcW, DispatchMessageW, GetForegroundWindow, GetMessageW, HWND_TOP,
    IDC_ARROW, IsDialogMessageW, LoadCursorW, MINMAXINFO, MSG, PostMessageW, PostQuitMessage,
    RegisterClassW, SW_SHOW, SW_SHOWMINNOACTIVE, SW_SHOWNOACTIVATE, SWP_NOACTIVATE, SWP_NOMOVE,
    SWP_NOSIZE, SWP_SHOWWINDOW, SetWindowPos, TranslateMessage, UnregisterClassW, WA_INACTIVE,
    WM_ACTIVATE, WM_APP, WM_CLOSE, WM_COMMAND, WM_DESTROY, WM_DRAWITEM, WM_EXITSIZEMOVE,
    WM_GETMINMAXINFO, WM_NOTIFY, WM_SIZE, WM_TIMER, WNDCLASSW, WNDPROC, WS_CHILD, WS_CLIPCHILDREN,
    WS_EX_CONTROLPARENT, WS_OVERLAPPEDWINDOW, WS_VISIBLE, WS_VSCROLL,
};
use windows_sys::core::{PCWSTR, w};

use super::connection::Link;
use super::controls::Controls;
use super::layout::Layout;
use super::options::number_text;
use super::table::{Content, Table};
use super::theme::{self, Theme};
use super::{Example, TITLE, UI, Ui, panel, with_ui};
use crate::app::{
    game_window, is_in_game, run_on_main_within, set_window_position, window_position,
};
use crate::game::options;
use crate::log;
use crate::settings::Settings;
use crate::win::common_controls::{self, ModernLook, use_dark_theme};
use crate::win::shapes::Shapes;
use crate::win::{List, Window};

/// Closes the window, because the mod is unloaded.
const WM_TRAINER_STOP: u32 = WM_APP + 0x3B0;
/// Checks whether an inventory is still selected.
const WM_CHECK_SELECTION: u32 = WM_APP + 0x3B1;

const MAIN_CLASS: PCWSTR = w!("SMTrainerWnd");
const PANEL_CLASS: PCWSTR = w!("SMTrainerPanel");

const MIN_WIDTH: i32 = 720;
const MIN_HEIGHT: i32 = 480;

pub mod timer {
    pub const AUTO: usize = 1;
    pub const START: usize = 2;
    pub const OPTIONS: usize = 3;
    /// The search for items waits until the player stops typing.
    pub const SEARCH: usize = 4;
    /// The events of minus and plus wait for more clicks.
    pub const RECORD: usize = 5;
    pub const ALL: [usize; 5] = [AUTO, START, OPTIONS, SEARCH, RECORD];
}

/// The main window, for other threads
static MAIN: AtomicPtr<std::ffi::c_void> = AtomicPtr::new(null_mut());
static THREAD: Mutex<Option<JoinHandle<()>>> = Mutex::new(None);

/// Opens the window on its own thread. Returns false if that is not possible.
pub fn open(instance: HINSTANCE, settings: Settings, example: Option<fn() -> Example>) -> bool {
    let (ready, is_ready) = mpsc::channel();
    let instance = instance as usize;
    let thread = thread::Builder::new()
        .name("SMTrainer window".to_owned())
        .spawn(move || {
            run(instance as HINSTANCE, settings, example, || {
                // The other end may have stopped waiting.
                let _ = ready.send(());
            });
        });
    let Ok(thread) = thread else {
        return false;
    };
    let answer = is_ready.recv_timeout(Duration::from_secs(10));
    if answer == Err(mpsc::RecvTimeoutError::Disconnected) {
        let _ = thread.join();
        return false;
    }
    *lock_thread() = Some(thread);
    true
}

fn lock_thread() -> MutexGuard<'static, Option<JoinHandle<()>>> {
    THREAD.lock().unwrap_or_else(PoisonError::into_inner)
}

/// Closes the window and waits for its thread. Returns false if it hangs.
pub fn close() -> bool {
    let mut thread = lock_thread();
    let Some(running) = thread.as_ref() else {
        return true;
    };
    // SAFETY: The message has no parameters, and the handle is valid as long as `running`.
    let result = unsafe {
        PostMessageW(MAIN.load(Ordering::Acquire), WM_TRAINER_STOP, 0, 0);
        WaitForSingleObject(running.as_raw_handle(), 30_000)
    };
    if result != WAIT_OBJECT_0 {
        log!("Editor not responding, old version stays in memory");
        return false;
    }
    if let Some(thread) = thread.take() {
        // A panic is already in the log.
        let _ = thread.join();
    }
    log!("Editor unloaded");
    true
}

/// Lets the window of this thread handle a message. A panic must not reach Windows.
pub fn guard(handle: impl FnOnce(&Ui) -> Option<LRESULT>) -> Option<LRESULT> {
    catch_unwind(AssertUnwindSafe(|| with_ui(handle)))
        .ok()
        .flatten()
        .flatten()
}

/// The window classes, removed again before the DLL is unloaded.
struct Classes(HINSTANCE);

impl Classes {
    fn register(instance: HINSTANCE, theme: &Theme) -> Self {
        let class = |name: PCWSTR, procedure: WNDPROC, background: HBRUSH| {
            let class = WNDCLASSW {
                lpfnWndProc: procedure,
                hInstance: instance,
                lpszClassName: name,
                // SAFETY: This is a cursor of Windows.
                hCursor: unsafe { LoadCursorW(null_mut(), IDC_ARROW) },
                hbrBackground: background,
                ..Default::default()
            };
            // SAFETY: The structure is complete.
            unsafe { RegisterClassW(&class) };
        };
        class(MAIN_CLASS, Some(main_proc), theme.background.as_brush());
        class(PANEL_CLASS, Some(panel::panel_proc), null_mut());
        Self(instance)
    }
}

impl Drop for Classes {
    fn drop(&mut self) {
        // SAFETY: The windows of these classes are gone.
        unsafe {
            UnregisterClassW(MAIN_CLASS, self.0);
            UnregisterClassW(PANEL_CLASS, self.0);
        }
    }
}

fn run(
    instance: HINSTANCE,
    settings: Settings,
    example: Option<fn() -> Example>,
    ready: impl FnOnce(),
) {
    let _look = ModernLook::activate(instance);
    let _shapes = Shapes::start();
    if common_controls::load().is_none() {
        log!("The common controls are not available");
        return;
    }
    let theme = Theme::new();
    let _classes = Classes::register(instance, &theme);
    let ui = Rc::new(Ui::create(instance, settings, theme, example.is_some()));
    let main = ui.main;
    MAIN.store(main.0, Ordering::Release);
    UI.set(Some(ui.clone()));
    ui.show_language();
    ui.read_options();
    ui.know_options();
    ui.start_link();
    ui.arrange();
    if let Some(example) = example {
        ui.show_example(example());
    } else {
        main.start_timer(timer::START, 100);
        main.start_timer(timer::AUTO, 2000);
        main.start_timer(timer::OPTIONS, 100);
        ui.show_first();
    }
    drop(ui);
    ready();
    run_messages(main);
    MAIN.store(null_mut(), Ordering::Release);
    UI.set(None);
}

fn run_messages(main: Window) {
    let mut message = MSG::default();
    // SAFETY: The structure is valid, and the windows belong to this thread.
    unsafe {
        while GetMessageW(&mut message, null_mut(), 0, 0) > 0 {
            if IsDialogMessageW(main.0, &message) == 0 {
                TranslateMessage(&message);
                DispatchMessageW(&message);
            }
        }
    }
}

/// The work area of a monitor.
fn work_area(monitor: HMONITOR) -> Option<RECT> {
    let mut info = MONITORINFO {
        cbSize: size_of::<MONITORINFO>() as u32,
        ..Default::default()
    };
    // SAFETY: The size matches the structure.
    (unsafe { GetMonitorInfoW(monitor, &mut info) } != 0).then_some(info.rcWork)
}

fn rect_at(x: i32, y: i32, width: i32, height: i32) -> RECT {
    RECT {
        left: x,
        top: y,
        right: x + width,
        bottom: y + height,
    }
}

/// Position and size of the window: those of the last time, but always on a screen.
fn window_place(settings: &Settings, theme: &Theme) -> (i32, i32, i32, i32) {
    let size = |key, default, least| {
        settings
            .int(key, theme.scale(default))
            .max(theme.scale(least))
    };
    let mut width = size("WindowW", 1360, MIN_WIDTH);
    let mut height = size("WindowH", 1050, MIN_HEIGHT);
    let (mut x, mut y) = window_position().unwrap_or((80, 80));
    if !settings.text("WindowX").is_empty() {
        let last = (settings.int("WindowX", 80), settings.int("WindowY", 80));
        let title = rect_at(last.0, last.1, width, 40);
        // SAFETY: The rectangle is valid.
        if unsafe { !MonitorFromRect(&title, MONITOR_DEFAULTTONULL).is_null() } {
            (x, y) = last;
        }
    }
    // SAFETY: The rectangle is valid.
    let monitor =
        unsafe { MonitorFromRect(&rect_at(x, y, width, height), MONITOR_DEFAULTTONEAREST) };
    if let Some(area) = work_area(monitor) {
        width = width.min(area.right - area.left);
        height = height.min(area.bottom - area.top);
        x = x.min(area.right - width).max(area.left);
        y = y.min(area.bottom - height).max(area.top);
    }
    set_window_position(x, y);
    (x, y, width, height)
}

fn create_panel(parent: Window, style: u32, instance: HINSTANCE) -> Window {
    let style = WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN | style;
    // SAFETY: The class exists and the parent is valid.
    Window(unsafe {
        CreateWindowExW(
            WS_EX_CONTROLPARENT,
            PANEL_CLASS,
            null(),
            style,
            0,
            0,
            10,
            10,
            parent.0,
            null_mut(),
            instance,
            null(),
        )
    })
}

impl Ui {
    fn create(instance: HINSTANCE, settings: Settings, theme: Theme, is_example: bool) -> Self {
        let (mut x, mut y, width, height) = window_place(&settings, &theme);
        if is_example {
            (x, y) = (-20_000, -20_000);
        }
        let title = wide(TITLE);
        // SAFETY: The class exists and the title is zero-terminated.
        let main = Window(unsafe {
            CreateWindowExW(
                0,
                MAIN_CLASS,
                title.as_ptr(),
                WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
                x,
                y,
                width,
                height,
                null_mut(),
                null_mut(),
                instance,
                null(),
            )
        });
        main.set_title_colors(theme::BACKGROUND, theme::TEXT);
        let side = create_panel(main, 0, instance);
        let content = create_panel(main, WS_VSCROLL, instance);
        use_dark_theme(content);
        let bar = create_panel(main, 0, instance);
        Self {
            main,
            side,
            content,
            bar,
            controls: Controls::create([side, content, bar], instance, &theme, &settings),
            hot: Cell::new(None),
            hot_title: Cell::new(None),
            layout: Layout::load(&settings),
            connection: Default::default(),
            data: Default::default(),
            options: Default::default(),
            activity: Default::default(),
            spawn_run: Default::default(),
            shows_german: Cell::new(false),
            ticks: Cell::new(0),
            is_busy: Cell::new(false),
            is_example,
            settings,
            theme,
        }
    }

    /// Fills the window with invented content.
    fn show_example(&self, example: Example) {
        self.main.show(SW_SHOWNOACTIVATE);
        self.set_link(Link::Ready);
        self.data.collections.set(example.collections);
        self.data.stacks.set(example.stacks);
        self.data.definitions.set(example.definitions);
        self.fill_collections(None, false);
        self.controls.inventories.inventories.select_row(4);
        self.fill_items(None, false);
        self.controls.inventories.items.select_row(2);
        self.fill_catalog(None, false);
        for (id, value) in example.options {
            for (option, controls) in self.controls.options() {
                if option.id == id {
                    self.show_option(option, controls, value);
                }
            }
        }
        self.read_options();
        self.redraw_heads();
        for event in &example.events {
            self.record(event);
        }
        self.status(&example.status);
    }

    /// Shows the window. After a handover it does not cover the game, which is just starting.
    fn show_first(&self) {
        let Some(is_minimized) = self.take_handover() else {
            self.main.show(SW_SHOW);
            self.main.bring_to_front();
            return;
        };
        if is_minimized {
            self.main.show(SW_SHOWMINNOACTIVE);
            return;
        }
        // SAFETY: Works with any handle.
        unsafe {
            let front = GetForegroundWindow();
            let after = if game_window() == Some(front) {
                front
            } else {
                HWND_TOP
            };
            let flags = SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW;
            SetWindowPos(self.main.0, after, 0, 0, 0, 0, flags);
        }
    }

    /// Whether the window that waited for the game was minimized, if it was closed just now.
    fn take_handover(&self) -> Option<bool> {
        if !is_in_game() {
            return None;
        }
        let entry = self.settings.text("Handover");
        let (at, is_minimized) = entry.split_once(',')?;
        self.settings.set("Handover", "");
        // SAFETY: Has no requirements.
        let passed = unsafe { GetTickCount() }.wrapping_sub(at.parse().ok()?);
        (passed < 60_000).then_some(is_minimized == "1")
    }

    /// The window in the game continues where the waiting one stopped.
    fn store_handover(&self) {
        // SAFETY: Has no requirements.
        let now = unsafe { GetTickCount() };
        let is_minimized = i32::from(self.main.is_minimized());
        self.settings
            .set("Handover", format!("{now},{is_minimized}"));
    }

    /// The smallest size of the window, but never larger than the screen.
    fn limit_size(&self, info: &mut MINMAXINFO) {
        let mut least = POINT {
            x: self.s(MIN_WIDTH),
            y: self.s(MIN_HEIGHT),
        };
        // SAFETY: Works with any handle.
        let monitor = unsafe { MonitorFromWindow(self.main.0, MONITOR_DEFAULTTONEAREST) };
        if let Some(area) = work_area(monitor) {
            least.x = least.x.min(area.right - area.left);
            least.y = least.y.min(area.bottom - area.top);
        }
        info.ptMinTrackSize = least;
        if self.is_example {
            info.ptMaxTrackSize = POINT { x: 5000, y: 5000 };
        }
    }

    fn on_timer(&self, number: usize) {
        match number {
            timer::START => {
                self.main.stop_timer(timer::START);
                let _busy = self.busy();
                self.look_for_save();
            }
            timer::SEARCH => {
                let _busy = self.busy();
                self.search_inventories();
            }
            timer::RECORD => self.record_steps(),
            timer::AUTO => {
                self.follow_save();
                if self.is_ready() {
                    self.auto_refresh();
                }
            }
            timer::OPTIONS if self.is_ready() => {
                self.update_options();
                self.spawn_step();
            }
            _ => {}
        }
    }

    fn follow_save(&self) {
        if self.is_busy.get() {
            return;
        }
        let _busy = self.busy();
        if self.is_ready() {
            self.check_save();
        } else {
            self.wait_for_save();
        }
        if self.is_ready() {
            self.update_guest();
        }
    }

    /// # Safety
    ///
    /// `lparam` must be the one of `WM_NOTIFY`.
    unsafe fn on_notify(&self, lparam: LPARAM) -> Option<LRESULT> {
        // SAFETY: Every notification starts with this structure.
        let header = unsafe { &*(lparam as *const NMHDR) };
        let control = Window(header.hwndFrom);
        let table = self
            .tables()
            .into_iter()
            .find(|table| table.list.0 == control);
        if header.code == NM_CUSTOMDRAW {
            // SAFETY: This notification starts with this structure.
            let draw = unsafe { &*(lparam as *const NMCUSTOMDRAW) };
            let is_list = table.is_some() || control == self.controls.activity.0;
            return if is_list {
                Some(self.draw_rows(List(control), table, draw))
            } else if self.controls.groups.switches.contains(&control) {
                // It has drawn itself.
                Some(CDRF_SKIPDEFAULT as LRESULT)
            } else {
                None
            };
        }
        let table = table?;
        match header.code {
            LVN_COLUMNCLICK => {
                // SAFETY: This notification has this structure.
                let click = unsafe { &*(lparam as *const NMLISTVIEW) };
                let column = usize::try_from(click.iSubItem).ok()?;
                table.sort_by(column, &self.data, &self.settings);
                Some(0)
            }
            LVN_ITEMCHANGED if !table.is_filling() => {
                // SAFETY: See above.
                self.on_selection(table, unsafe { &*(lparam as *const NMLISTVIEW) });
                Some(0)
            }
            _ => None,
        }
    }

    fn on_selection(&self, table: &Table, change: &NMLISTVIEW) {
        let is_selected = change.uNewState & LVIS_SELECTED != 0;
        let was_selected = change.uOldState & LVIS_SELECTED != 0;
        if change.uChanged & LVIF_STATE == 0 || is_selected == was_selected {
            return;
        }
        match table.content {
            Content::Inventories if is_selected => self.show_selected_inventory(),
            // Another row may be selected next.
            Content::Inventories => self.main.post(WM_CHECK_SELECTION, 0),
            Content::Items => self.show_amount(),
            Content::Catalog => {}
        }
    }

    fn show_selected_inventory(&self) {
        let _busy = self.busy();
        self.reload_stacks(false);
        self.status("");
    }

    fn save_window(&self) {
        for table in self.tables() {
            table.save_columns(&self.settings);
        }
        if let Some(rect) = self.main.normal_rect() {
            self.settings.set("WindowX", rect.left);
            self.settings.set("WindowY", rect.top);
            self.settings.set("WindowW", rect.right - rect.left);
            self.settings.set("WindowH", rect.bottom - rect.top);
        }
    }

    /// Saves everything, restores the values of the game and closes the window.
    fn shut_down(&self) {
        self.save_window();
        let values = self.options.values.get();
        for (option, _) in self.controls.options() {
            let value = number_text(values.get(option.id));
            self.settings.set(option.key, value);
        }
        if self.options.is_running.get() {
            run_on_main_within(Duration::from_secs(3), options::switch_off);
        }
        if let Some(rect) = self.main.normal_rect() {
            set_window_position(rect.left, rect.top);
        }
        self.main.destroy();
    }

    /// Returns `None` for messages that Windows should handle.
    ///
    /// # Safety
    ///
    /// The parameters must be those of the message.
    unsafe fn on_message(&self, id: u32, wparam: WPARAM, lparam: LPARAM) -> Option<LRESULT> {
        match id {
            WM_SIZE => self.arrange(),
            // SAFETY: Windows sends this structure with the message.
            WM_GETMINMAXINFO => self.limit_size(unsafe { &mut *(lparam as *mut MINMAXINFO) }),
            WM_DRAWITEM => {
                // SAFETY: Windows sends this structure with the message.
                self.draw_item(unsafe { &*(lparam as *const DRAWITEMSTRUCT) });
                return Some(1);
            }
            WM_TIMER => self.on_timer(wparam),
            // A click below the last row removes the selection.
            WM_CHECK_SELECTION => {
                if self.selected_collection().is_none() {
                    self.show_selected_inventory();
                }
            }
            // SAFETY: The parameter is that of the message.
            WM_NOTIFY => return unsafe { self.on_notify(lparam) },
            WM_COMMAND => self.on_command(wparam as u16, u32::from((wparam >> 16) as u16)),
            // The loader stays in the game, and starting `SMTrainer.exe` again loads the mod anew.
            WM_CLOSE => {
                log!("Window closed");
                tell_closed();
                self.shut_down();
            }
            WM_TRAINER_STOP => {
                if !is_in_game() {
                    self.store_handover();
                }
                self.shut_down();
            }
            WM_EXITSIZEMOVE => self.save_window(), // moved or resized
            WM_ACTIVATE => {
                if u32::from(wparam as u16) == WA_INACTIVE && self.main.is_visible() {
                    self.save_window();
                }
                return None;
            }
            WM_DESTROY => {
                for number in timer::ALL {
                    self.main.stop_timer(number);
                }
                // SAFETY: Has no requirements.
                unsafe { PostQuitMessage(0) };
            }
            _ => return None,
        }
        Some(0)
    }
}

/// `SMTrainer.exe` waits for the next game only if the player did not close the window.
fn tell_closed() {
    let name = wide(closed_event(process::id()));
    // SAFETY: The name is zero-terminated, and the event is closed by its owner.
    unsafe {
        if let Some(event) = owned(OpenEventW(EVENT_MODIFY_STATE, 0, name.as_ptr())) {
            SetEvent(event.as_raw_handle());
        }
    }
}

unsafe extern "system" fn main_proc(
    window: HWND,
    id: u32,
    wparam: WPARAM,
    lparam: LPARAM,
) -> LRESULT {
    // SAFETY: The parameters are those of the message.
    let result = guard(|ui| unsafe { ui.on_message(id, wparam, lparam) });
    // SAFETY: See above.
    result.unwrap_or_else(|| unsafe { DefWindowProcW(window, id, wparam, lparam) })
}
