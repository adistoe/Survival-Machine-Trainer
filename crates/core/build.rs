//! Embeds the manifest that gives the window the modern look.

use std::path::Path;

fn main() {
    let manifest = Path::new(env!("CARGO_MANIFEST_DIR")).join("core.manifest");
    println!("cargo::rerun-if-changed={}", manifest.display());
    // The window asks for resource 2, see `ModernLook`.
    for target in ["cdylib-link-arg", "link-arg-examples"] {
        println!("cargo::rustc-{target}=/MANIFEST:EMBED,ID=2");
        println!(
            "cargo::rustc-{target}=/MANIFESTINPUT:{}",
            manifest.display()
        );
        println!("cargo::rustc-{target}=/MANIFESTUAC:NO");
    }
}
