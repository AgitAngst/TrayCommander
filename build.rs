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
    println!("cargo:rustc-link-arg-bin=tray-commander={out}\\icons.res");
    println!("cargo:rustc-link-search=native={out}");
    println!("cargo:rustc-link-lib=static=probe");
    // Редкие функции не должны загружать свои библиотеки в простой фоновой панели.
    if env::var("PROFILE").as_deref() == Ok("release") {
        println!("cargo:rustc-link-lib=delayimp");
        for dll in ["comdlg32", "oleacc", "winhttp", "comctl32"] {
            println!("cargo:rustc-link-arg-bin=tray-commander=/DELAYLOAD:{dll}.dll");
        }
    }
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
