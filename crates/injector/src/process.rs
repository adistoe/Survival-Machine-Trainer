//! Finds the game and loads a DLL into it.

use std::ffi::c_void;
use std::mem::transmute;
use std::os::windows::io::AsRawHandle;
use std::path::Path;
use std::ptr::{null, null_mut};
use std::thread::sleep;
use std::time::Duration;

use trainer_common::handle::owned;
use trainer_common::wide::{from_wide, wide};
use windows_sys::Win32::Foundation::WAIT_OBJECT_0;
use windows_sys::Win32::System::Diagnostics::Debug::WriteProcessMemory;
use windows_sys::Win32::System::Diagnostics::ToolHelp::{
    CreateToolhelp32Snapshot, MODULEENTRY32W, Module32FirstW, Module32NextW, PROCESSENTRY32W,
    Process32FirstW, Process32NextW, TH32CS_SNAPMODULE, TH32CS_SNAPPROCESS,
};
use windows_sys::Win32::System::LibraryLoader::{GetModuleHandleW, GetProcAddress};
use windows_sys::Win32::System::Memory::{
    MEM_COMMIT, MEM_RELEASE, MEM_RESERVE, PAGE_READWRITE, VirtualAllocEx, VirtualFreeEx,
};
use windows_sys::Win32::System::Threading::{
    CreateRemoteThread, GetExitCodeThread, OpenProcess, PROCESS_CREATE_THREAD,
    PROCESS_QUERY_INFORMATION, PROCESS_VM_OPERATION, PROCESS_VM_READ, PROCESS_VM_WRITE,
    WaitForSingleObject,
};
use windows_sys::core::w;

const GAME: &str = "SurvivalMachine.exe";
const LOAD_TIMEOUT_MS: u32 = 15_000;

/// The process ID of the running game.
pub fn find_game() -> Option<u32> {
    let mut entry = PROCESSENTRY32W {
        dwSize: size_of::<PROCESSENTRY32W>() as u32,
        ..Default::default()
    };
    // SAFETY: The entry carries its size, and the snapshot is open during the walk.
    unsafe {
        let snapshot = owned(CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0))?;
        let mut more = Process32FirstW(snapshot.as_raw_handle(), &mut entry);
        while more != 0 {
            if from_wide(&entry.szExeFile).eq_ignore_ascii_case(GAME) {
                return Some(entry.th32ProcessID);
            }
            more = Process32NextW(snapshot.as_raw_handle(), &mut entry);
        }
    }
    None
}

/// Checks whether a process has loaded a DLL.
pub fn has_module(pid: u32, dll: &str) -> bool {
    // The snapshot fails while the process is loading modules.
    let snapshot = (0..20).find_map(|_| {
        // SAFETY: Works with any process ID.
        let snapshot = unsafe { owned(CreateToolhelp32Snapshot(TH32CS_SNAPMODULE, pid)) };
        if snapshot.is_none() {
            sleep(Duration::from_millis(50));
        }
        snapshot
    });
    let Some(snapshot) = snapshot else {
        return false;
    };
    let mut entry = MODULEENTRY32W {
        dwSize: size_of::<MODULEENTRY32W>() as u32,
        ..Default::default()
    };
    // SAFETY: The entry carries its size, and the snapshot is open during the walk.
    unsafe {
        let mut more = Module32FirstW(snapshot.as_raw_handle(), &mut entry);
        while more != 0 {
            if from_wide(&entry.szModule).eq_ignore_ascii_case(dll) {
                return true;
            }
            more = Module32NextW(snapshot.as_raw_handle(), &mut entry);
        }
    }
    false
}

/// Why a DLL could not be loaded into the game.
pub enum LoadError {
    NoAccess,
    Failed,
}

/// Loads a DLL into another process and waits for it.
pub fn load_dll(pid: u32, dll: &Path) -> Result<(), LoadError> {
    let access = PROCESS_CREATE_THREAD
        | PROCESS_QUERY_INFORMATION
        | PROCESS_VM_OPERATION
        | PROCESS_VM_WRITE
        | PROCESS_VM_READ;
    let path = wide(dll);
    let size = size_of_val(path.as_slice());
    // SAFETY: The path is written into memory of the right size. `kernel32.dll` has the same
    // address in every process, and `LoadLibraryW` fits a thread function: one pointer in, one
    // number out.
    unsafe {
        let process = owned(OpenProcess(access, 0, pid)).ok_or(LoadError::NoAccess)?;
        let process = process.as_raw_handle();
        let load_library = GetProcAddress(
            GetModuleHandleW(w!("kernel32.dll")),
            c"LoadLibraryW".as_ptr().cast(),
        )
        .ok_or(LoadError::Failed)?;
        let load_library = transmute::<
            unsafe extern "system" fn() -> isize,
            unsafe extern "system" fn(*mut c_void) -> u32,
        >(load_library);
        let memory = VirtualAllocEx(
            process,
            null(),
            size,
            MEM_COMMIT | MEM_RESERVE,
            PAGE_READWRITE,
        );
        if memory.is_null() {
            return Err(LoadError::Failed);
        }
        if WriteProcessMemory(process, memory, path.as_ptr().cast(), size, null_mut()) == 0 {
            VirtualFreeEx(process, memory, 0, MEM_RELEASE);
            return Err(LoadError::Failed);
        }
        let thread = owned(CreateRemoteThread(
            process,
            null(),
            0,
            Some(load_library),
            memory,
            0,
            null_mut(),
        ))
        .ok_or(LoadError::Failed)?;
        if WaitForSingleObject(thread.as_raw_handle(), LOAD_TIMEOUT_MS) != WAIT_OBJECT_0 {
            return Err(LoadError::Failed); // the thread may still need the path
        }
        VirtualFreeEx(process, memory, 0, MEM_RELEASE);
        // The result of `LoadLibraryW`, cut to 32 bits
        let mut module = 0;
        GetExitCodeThread(thread.as_raw_handle(), &mut module);
        if module == 0 {
            return Err(LoadError::Failed);
        }
    }
    Ok(())
}
