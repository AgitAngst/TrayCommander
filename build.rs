use std::{env, process::Command};

fn main() {
    assert_eq!(env::var("TARGET").unwrap(), "x86_64-pc-windows-msvc");
    println!("cargo:rerun-if-changed=native");
    let out = env::var("OUT_DIR").unwrap();
    let status = Command::new("cmd.exe")
        .args(["/d", "/c", "native\\compile.cmd"])
        .status()
        .expect("MSVC build failed");
    assert!(status.success());
    println!("cargo:rustc-link-search=native={out}");
    println!("cargo:rustc-link-lib=static=probe");
    for lib in [
        "user32",
        "comctl32",
        "dwmapi",
        "winhttp",
        "bcrypt",
        "gdi32",
        "advapi32",
        "shell32",
        "ole32",
        "oleaut32",
        "oleacc",
        "uiautomationcore",
        "uuid",
        "ntdll",
    ] {
        println!("cargo:rustc-link-lib={lib}");
    }
}
