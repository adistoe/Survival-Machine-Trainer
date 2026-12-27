//! Settings, stored in `SMTrainer.ini`.

use std::fs::{self, File, OpenOptions};
use std::path::{Path, PathBuf};
use std::{env, io};

use trainer_common::wide::{from_wide, wide};
use windows_sys::Win32::System::WindowsProgramming::{
    GetPrivateProfileStringW, WritePrivateProfileStringW,
};
use windows_sys::core::{PCWSTR, w};

use crate::log;

const FILE: &str = "SMTrainer.ini";
const SECTION: PCWSTR = w!("Settings");

/// The settings file. Every change is written at once.
pub struct Settings {
    path: Vec<u16>,
}

impl Settings {
    pub fn at(path: &Path) -> Self {
        Self { path: wide(path) }
    }

    /// Finds the settings in the user's AppData folder, so that they survive replacing the folder
    /// of the trainer. Settings of older versions, which were in that folder, are taken over.
    pub fn find(trainer_dir: &Path) -> Self {
        let app_data = env::var_os("APPDATA").map(PathBuf::from);
        Self::at(&find_file(trainer_dir, app_data.as_deref()))
    }

    /// The value, empty if there is none.
    pub fn text(&self, key: &str) -> String {
        let key = wide(key);
        let mut buffer = [0; 128];
        // SAFETY: All texts are zero-terminated and the size matches the buffer.
        unsafe {
            GetPrivateProfileStringW(
                SECTION,
                key.as_ptr(),
                w!(""),
                buffer.as_mut_ptr(),
                buffer.len() as u32,
                self.path.as_ptr(),
            );
        }
        from_wide(&buffer)
    }

    /// The number, or the default if there is no valid one.
    pub fn int(&self, key: &str, default: i32) -> i32 {
        self.text(key).trim().parse().unwrap_or(default)
    }

    pub fn flag(&self, key: &str, default: bool) -> bool {
        self.int(key, default.into()) != 0
    }

    pub fn set(&self, key: &str, value: impl ToString) {
        let (key, value) = (wide(key), wide(value.to_string()));
        // SAFETY: All texts are zero-terminated.
        unsafe {
            WritePrivateProfileStringW(SECTION, key.as_ptr(), value.as_ptr(), self.path.as_ptr());
        }
    }

    pub fn set_flag(&self, key: &str, on: bool) {
        self.set(key, i32::from(on));
    }
}

/// Copies a file unless the target already exists.
fn copy_new(from: &Path, to: &Path) -> io::Result<()> {
    let mut source = File::open(from)?;
    let mut target = OpenOptions::new().write(true).create_new(true).open(to)?;
    io::copy(&mut source, &mut target).map(drop)
}

fn find_file(trainer_dir: &Path, app_data: Option<&Path>) -> PathBuf {
    let old = trainer_dir.join(FILE);
    let Some(app_data) = app_data else {
        return old;
    };
    let dir = app_data.join("Survival Machine Trainer");
    if let Err(error) = fs::create_dir_all(&dir) {
        log!("Settings folder not available ({error})");
        return old;
    }
    let file = dir.join(FILE);
    if copy_new(&old, &file).is_ok() {
        log!("Settings taken over from the folder of the trainer");
    }
    file
}

/// Settings in a temporary file.
#[cfg(test)]
pub mod testing {
    use std::ops::Deref;
    use std::sync::atomic::{AtomicU32, Ordering};

    use super::*;

    pub struct TempDir(pub PathBuf);

    impl TempDir {
        pub fn new() -> Self {
            static NUMBER: AtomicU32 = AtomicU32::new(0);
            let number = NUMBER.fetch_add(1, Ordering::Relaxed);
            let dir = env::temp_dir().join(format!("smtrainer-{}-{number}", std::process::id()));
            fs::create_dir_all(&dir).unwrap();
            Self(dir)
        }
    }

    impl Drop for TempDir {
        fn drop(&mut self) {
            let _ = fs::remove_dir_all(&self.0);
        }
    }

    pub struct TempSettings {
        settings: Settings,
        _dir: TempDir,
    }

    impl TempSettings {
        pub fn new() -> Self {
            let dir = TempDir::new();
            Self {
                settings: Settings::at(&dir.0.join(FILE)),
                _dir: dir,
            }
        }
    }

    impl Deref for TempSettings {
        type Target = Settings;

        fn deref(&self) -> &Settings {
            &self.settings
        }
    }
}

#[cfg(test)]
mod tests {
    use super::testing::{TempDir, TempSettings};
    use super::*;

    #[test]
    fn defaults() {
        let settings = TempSettings::new();
        assert_eq!(settings.int("Missing", 42), 42);
        assert_eq!(settings.text("Missing"), "");
        assert!(settings.flag("Missing", true));
    }

    #[test]
    fn values() {
        let settings = TempSettings::new();
        settings.set("Number", 17);
        settings.set("Text", "1.5");
        assert_eq!(settings.int("Number", 0), 17);
        assert_eq!(settings.text("Text"), "1.5");
        settings.set("Number", -18);
        assert_eq!(settings.int("Number", 0), -18);
    }

    #[test]
    fn taken_over_once() {
        let (trainer, app_data) = (TempDir::new(), TempDir::new());
        let load = || Settings::at(&find_file(&trainer.0, Some(&app_data.0)));
        Settings::at(&trainer.0.join(FILE)).set("Number", 5);
        let settings = load();
        assert_eq!(settings.int("Number", 0), 5);
        settings.set("Number", 6);
        // The old file does not replace newer settings.
        assert_eq!(load().int("Number", 0), 6);
    }

    #[test]
    fn stays_local_without_app_data() {
        let trainer = TempDir::new();
        assert_eq!(find_file(&trainer.0, None), trainer.0.join(FILE));
    }
}
