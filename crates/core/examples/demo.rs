//! Draws the real trainer window with invented inventories and saves it as a picture.
//!
//! `cargo run --example demo -- <folder> <width> <height> <en|de>` writes `shot.bmp` into the
//! folder. The window stays off the screen, and its settings are kept in the folder too.

use std::error::Error;
use std::ffi::c_void;
use std::path::{Path, PathBuf};
use std::ptr::null_mut;
use std::time::Duration;
use std::{env, fs, process, slice, thread};

use SMTrainerCore::game::inventories::{Collection, Definition, Stack};
use SMTrainerCore::game::options::Id;
use SMTrainerCore::lang::t;
use SMTrainerCore::ui::Example;
use SMTrainerCore::unity::Obj;
use trainer_common::loader_api::{LOADER_API_VERSION, LoaderApi};
use windows_sys::Win32::Foundation::{HWND, RECT};
use windows_sys::Win32::Graphics::Gdi::{
    BI_RGB, BITMAPINFO, BITMAPINFOHEADER, CreateCompatibleDC, CreateDIBSection, DIB_RGB_COLORS,
    DeleteDC, DeleteObject, GdiFlush, RDW_ALLCHILDREN, RDW_ERASE, RDW_FRAME, RDW_INVALIDATE,
    RDW_UPDATENOW, RedrawWindow, SelectObject,
};
use windows_sys::Win32::Storage::Xps::PrintWindow;
use windows_sys::Win32::UI::WindowsAndMessaging::{
    AdjustWindowRect, FindWindowExW, GetClientRect, GetWindowThreadProcessId, SWP_NOACTIVATE,
    SWP_NOMOVE, SWP_NOZORDER, SetWindowPos, WS_OVERLAPPEDWINDOW,
};
use windows_sys::core::w;

const SECTIONS: [(&str, usize); 7] = [
    ("Default", 12),
    ("Equippable", 0),
    ("Equippable Slots", 1),
    ("GearCollection", 2),
    ("Hotbar", 7),
    ("Loadout", 0),
    ("Upgrades", 26),
];

type Item = (&'static str, &'static str, i32, Option<(f32, f32)>);

/// Name, ID, amount and durability with its maximum
const STACKS: [Item; 7] = [
    (
        "Steel Pickaxe",
        "_Tools_Pickaxe_Tier_3",
        1,
        Some((300.0, 300.0)),
    ),
    ("Sword", "_Weapon_Sword_Tier_2", 1, Some((225.0, 225.0))),
    ("Steel Axe", "_Tools_Axe_Tier_3", 1, Some((276.0, 300.0))),
    (
        "Pistol 1911",
        "_Weapon_Revolver_1911",
        1,
        Some((180.0, 240.0)),
    ),
    (
        "Rocket Launcher",
        "_Weapon_RocketLauncher",
        1,
        Some((2.0, 4.0)),
    ),
    ("Berry Jam", "Berry_Jam", 24, None),
    ("Rocket", "_Ammo_Rocket", 8, None),
];

const ITEMS: [(&str, &str); 16] = [
    ("Apple", "_Material_Apple"),
    ("Apple Pie", "Apple_Pie"),
    ("Apple Shake", "Apple_Shake"),
    ("Banner", "_Basic_Banner"),
    ("Berry Jam", "Berry_Jam"),
    ("Carpet", "_Basic_Carpet"),
    ("Drapes", "_Basic_Drapes"),
    ("Drink Bar", "_Basic_DrinkBar"),
    ("Engine", "_Building_Engine"),
    ("Enriched Uranium", "_Material_EnrichedUranium"),
    ("Exhaust", "_Building_Exhaust"),
    ("Globe", "_Basic_Globe"),
    ("Lantern", "_Basic_Lantern"),
    ("Rocket", "_Ammo_Rocket"),
    ("Rug", "_Basic_Rug"),
    ("Sword", "_Weapon_Sword_Tier_2"),
];

fn inventories() -> Vec<(String, &'static str, usize)> {
    let named = |role: &str, name: &str| format!("★ {} · {name}", t(role));
    let own = named("Your inventory", "Player One");
    let chest = named("Your personal chest", "PersonalChest");
    let other = named("Other player's inventory", "Player Two");
    let storage = named("Storage", "Chest");
    let sections = |name: String| {
        SECTIONS
            .into_iter()
            .map(move |(section, count)| (name.clone(), section, count))
    };
    sections(own)
        .chain([(chest, "PersonalChestCollection", 3)])
        .chain(sections(other))
        .chain((0..12).map(|count| (storage.clone(), "Default", count)))
        .collect()
}

fn example() -> Example {
    let mut objects = (0x1000..).filter_map(Obj::invented);
    let mut object = || objects.next().expect("there are enough addresses");
    let collections = inventories()
        .into_iter()
        .map(|(inventory, section, count)| Collection {
            object: object(),
            inventory,
            section: section.to_owned(),
            count,
        })
        .collect();
    let stacks = STACKS
        .into_iter()
        .map(|(name, id, amount, durability)| Stack {
            object: object(),
            name: name.to_owned(),
            id: id.to_owned(),
            amount,
            durability: durability.map(|(now, _)| now),
            max_durability: durability.map(|(_, max)| max),
        })
        .collect();
    let definitions = ITEMS
        .into_iter()
        .map(|(name, id)| Definition {
            object: object(),
            name: name.to_owned(),
            id: id.to_owned(),
        })
        .collect();
    Example {
        collections,
        stacks,
        definitions,
        options: vec![
            (Id::God, 1.0),
            (Id::Headshots, 1.0),
            (Id::JumpHeight, 1.5),
            (Id::Jumps, 2.0),
            (Id::Glide, 2.0),
            (Id::Gear1, 2.0),
            (Id::Fuel, 50.0),
        ],
        events: vec![
            t("Save loaded.").to_owned(),
            format!("{}: {}", t("God mode"), t("on")),
            format!("{} 1.5", t("Jump height ×")),
            format!("Steel Pickaxe: 1{}", t(" item(s) repaired.")),
            format!("5{}", t(" zombies spawned. "))
                .trim_end()
                .to_owned(),
        ],
        status: format!(
            "318{}564{}",
            t(" inventories/storages and "),
            t(" item types found. ★ = players and storage.")
        ),
    }
}

/// There is no game to ask.
unsafe extern "C" fn refuse(_: unsafe extern "C" fn(*mut c_void), _: *mut c_void, _: u32) -> bool {
    false
}

/// Writes new settings and returns the interface that usually comes from the loader.
fn prepare(folder: &Path, language: &str) -> std::io::Result<LoaderApi> {
    let settings = folder.join("Survival Machine Trainer");
    fs::create_dir_all(&settings)?;
    // Pages by their numbers, such as `PAGE=0 PINNED=13`
    let page = env::var("PAGE").unwrap_or_default();
    let pinned: String = env::var("PINNED")
        .unwrap_or_default()
        .chars()
        .map(|number| format!("Pinned{number}=1\r\n"))
        .collect();
    let text = format!("[Settings]\r\nGameLanguage={language}\r\nPage={page}\r\n{pinned}");
    fs::write(settings.join("SMTrainer.ini"), text)?;
    let mut api = LoaderApi::new();
    api.version = LOADER_API_VERSION;
    api.run_on_main = Some(refuse);
    api.set_dir(folder);
    Ok(api)
}

/// The window of this process.
fn find_window() -> Option<HWND> {
    let mut window = null_mut();
    loop {
        let mut owner = 0;
        // SAFETY: The name is zero-terminated; an unknown window only leaves `owner` at 0.
        unsafe {
            window = FindWindowExW(null_mut(), window, w!("SMTrainerWnd"), null_mut());
            GetWindowThreadProcessId(window, &mut owner);
        }
        if window.is_null() {
            return None;
        }
        if owner == process::id() {
            return Some(window);
        }
    }
}

/// Saves the content of a window as a picture.
fn save(window: HWND, file: &Path) -> Result<(), Box<dyn Error>> {
    const HEADERS: u32 = 54;
    /// Only the content, also if it is drawn by the graphics card
    const CONTENT: u32 = 3;
    let mut rect = RECT::default();
    let mut bits: *mut c_void = null_mut();
    // SAFETY: All structures are complete, and the picture has four bytes per pixel.
    let (is_drawn, info, pixels) = unsafe {
        GetClientRect(window, &mut rect);
        let info = BITMAPINFO {
            bmiHeader: BITMAPINFOHEADER {
                biSize: size_of::<BITMAPINFOHEADER>() as u32,
                biWidth: rect.right,
                biHeight: -rect.bottom,
                biPlanes: 1,
                biBitCount: 32,
                biCompression: BI_RGB,
                ..Default::default()
            },
            ..Default::default()
        };
        let canvas = CreateCompatibleDC(null_mut());
        let bitmap = CreateDIBSection(canvas, &info, DIB_RGB_COLORS, &mut bits, null_mut(), 0);
        if bitmap.is_null() {
            return Err("there is no memory for the picture".into());
        }
        let old = SelectObject(canvas, bitmap);
        let is_drawn = PrintWindow(window, canvas, CONTENT) != 0;
        GdiFlush();
        let size = 4 * rect.right as usize * rect.bottom as usize;
        let pixels = slice::from_raw_parts(bits.cast::<u8>(), size).to_vec();
        SelectObject(canvas, old);
        DeleteObject(bitmap);
        DeleteDC(canvas);
        (is_drawn, info.bmiHeader, pixels)
    };
    if !is_drawn {
        return Err("the window cannot be drawn".into());
    }
    let mut data = b"BM".to_vec();
    for number in [HEADERS + pixels.len() as u32, 0, HEADERS, info.biSize] {
        data.extend(number.to_le_bytes());
    }
    data.extend(info.biWidth.to_le_bytes());
    data.extend(info.biHeight.to_le_bytes());
    data.extend(info.biPlanes.to_le_bytes());
    data.extend(info.biBitCount.to_le_bytes());
    data.resize(HEADERS as usize, 0);
    data.extend(pixels);
    fs::write(file, data)?;
    println!("{} x {}", rect.right, rect.bottom);
    Ok(())
}

fn main() -> Result<(), Box<dyn Error>> {
    let args: Vec<String> = env::args().skip(1).collect();
    let [folder, width, height, language] = &args[..] else {
        return Err("usage: demo <folder> <width> <height> <en|de>".into());
    };
    let folder = PathBuf::from(folder);
    // SAFETY: No other thread is running yet.
    unsafe { env::set_var("APPDATA", &folder) };
    let api = Box::leak(Box::new(prepare(&folder, language)?));
    // SAFETY: The interface is never freed.
    if !unsafe { SMTrainerCore::start(api, Some(example)) } {
        return Err("the window did not open".into());
    }
    let mut rect = RECT {
        left: 0,
        top: 0,
        right: width.parse()?,
        bottom: height.parse()?,
    };
    let window = find_window().ok_or("the window is missing")?;
    // SAFETY: The window belongs to this process.
    unsafe {
        AdjustWindowRect(&mut rect, WS_OVERLAPPEDWINDOW, 0);
        let (width, height) = (rect.right - rect.left, rect.bottom - rect.top);
        let flags = SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE;
        SetWindowPos(window, null_mut(), 0, 0, width, height, flags);
        let flags = RDW_INVALIDATE | RDW_ERASE | RDW_FRAME | RDW_ALLCHILDREN | RDW_UPDATENOW;
        RedrawWindow(window, null_mut(), null_mut(), flags);
    }
    // Until the content is on the screen
    thread::sleep(Duration::from_secs(1));
    save(window, &folder.join("shot.bmp"))?;
    SMTrainerCore::CoreStop();
    Ok(())
}
