use std::io::Read;
use std::process::ExitCode;
use std::time::Duration;
use tray_commander::{AREAS, probe, windows};

fn main() -> ExitCode {
    let args: Vec<_> = std::env::args_os().skip(1).collect();
    match args.as_slice() {
        [arg] if arg == "--probe" => {
            let Ok(exe) = std::env::current_exe() else {
                return ExitCode::FAILURE;
            };
            let rows = probe(&exe, Duration::from_secs(8), None);
            println!("windows_build={}", windows::build());
            for (area, row) in AREAS.into_iter().zip(rows) {
                println!("{area} {row}");
            }
        }
        [arg, area] if arg == "--worker" && (area == "main" || area == "overflow") => {
            let mut start = [0];
            if std::io::stdin().read_exact(&mut start).is_err() || start != [1] {
                return ExitCode::FAILURE;
            }
            println!("{}", windows::scan(area == "overflow"));
        }
        _ => {
            eprintln!("Usage: tray-commander --probe");
            return ExitCode::from(2);
        }
    }
    ExitCode::SUCCESS
}
