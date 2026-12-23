#![windows_subsystem = "windows"]

use std::io::Read;
use std::path::Path;
use std::process::ExitCode;
use std::time::Duration;
use tray_commander::{AREAS, probe, windows};

unsafe extern "system" {
    fn AttachConsole(pid: u32) -> i32;
    fn GetStdHandle(kind: u32) -> isize;
    fn startup_error(reason: *const u16);
}

fn main() -> ExitCode {
    let args: Vec<_> = std::env::args_os().skip(1).collect();
    let portable = args.first().is_some_and(|s| s == "--portable");
    let command = &args[usize::from(portable)..];
    if command.is_empty() {
        if let Err(reason) = tray_commander::rules::panel::show(portable, false, true, true) {
            let text: Vec<_> = reason.encode_utf16().chain([0]).collect();
            // SAFETY: строка с завершающим нулём действует до закрытия сообщения.
            unsafe { startup_error(text.as_ptr()) };
            return ExitCode::FAILURE;
        }
        return ExitCode::SUCCESS;
    }
    // В Проводнике не создаём консоль. Для команд сохраняем перенаправленные каналы.
    // SAFETY: запрашиваем стандартные дескрипторы только текущего процесса.
    unsafe {
        if command[0] != "--worker"
            && GetStdHandle(-11i32 as u32) == 0
            && GetStdHandle(-12i32 as u32) == 0
        {
            AttachConsole(u32::MAX);
        }
    }
    let tray = command.first().is_some_and(|s| s == "--tray");
    match command {
        [worker, task] if worker == "--worker" && task == "click" => {
            return ExitCode::from(tray_commander::owners::click_worker());
        }
        [arg, ..]
            if (command.len() == 1 && (tray || arg == "--panel" || arg == "--demo"))
                || (tray && command.len() == 2 && command[1] == "--demo") =>
        {
            let demo = command.last().is_some_and(|s| s == "--demo");
            if let Err(reason) = tray_commander::rules::panel::show(portable, demo, tray, false) {
                eprintln!("Panel error: {reason}");
                return ExitCode::FAILURE;
            }
        }
        [arg, path] if arg == "--import" || arg == "--export" => {
            if let Err(reason) =
                tray_commander::rules::transfer(portable, arg == "--import", Path::new(path))
            {
                eprintln!("Settings error: {reason}");
                return ExitCode::FAILURE;
            }
            println!("Settings saved");
        }
        [arg] if arg == "--preview" => {
            let Ok(exe) = std::env::current_exe() else {
                return ExitCode::FAILURE;
            };
            let row = tray_commander::preview_report(&exe, portable);
            println!("{row}");
            if !row.starts_with("status=preview ") {
                return ExitCode::FAILURE;
            }
        }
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
        [arg] if arg == "--owners" || arg == "--links" => {
            let Ok(exe) = std::env::current_exe() else {
                return ExitCode::FAILURE;
            };
            println!("{}", tray_commander::owners_report(&exe, arg == "--links"));
        }
        [arg, area]
            if arg == "--worker"
                && (area == "main"
                    || area == "overflow"
                    || area == "owners"
                    || area == "catalog"
                    || area == "tray-hit"
                    || area == "links"
                    || area == "preview-local"
                    || area == "preview-portable") =>
        {
            let mut start = [0];
            if std::io::stdin().read_exact(&mut start).is_err() || start != [1] {
                return ExitCode::FAILURE;
            }
            if area == "preview-local" || area == "preview-portable" {
                match tray_commander::rules::preview(area == "preview-portable") {
                    Ok(row) => println!("{row}"),
                    Err(reason) => println!("status=unavailable reason={reason}"),
                }
            } else if area == "tray-hit" {
                return tray_commander::owners::hit_worker();
            } else if area == "catalog" {
                return tray_commander::owners::catalog_worker();
            } else if area == "links" {
                println!("{}", tray_commander::owners::links());
            } else if area == "owners" {
                println!("{}", tray_commander::owners::scan());
            } else {
                println!("{}", windows::scan(area == "overflow"));
            }
        }
        _ => {
            eprintln!(
                "Usage: tray-commander --probe | --owners | --links | [--portable] (--tray [--demo] | --panel | --demo | --preview | --import FILE | --export FILE)"
            );
            return ExitCode::from(2);
        }
    }
    ExitCode::SUCCESS
}
