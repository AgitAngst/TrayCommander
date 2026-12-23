use std::path::Path;
use std::process::Command;
use std::time::{Duration, Instant};

const EXE: &str = env!("CARGO_BIN_EXE_tray-commander");

#[test]
fn invalid_argument() {
    let out = Command::new(EXE).arg("--private-name").output().unwrap();
    assert_eq!(out.status.code(), Some(2));
    assert!(out.stdout.is_empty());
    assert_eq!(out.stderr, b"Usage: tray-commander --probe | --owners | --links | [--portable] (--tray [--demo] | --panel | --demo | --preview | --import FILE | --export FILE)\n");
}

#[test]
fn links_report() {
    let out = Command::new(EXE).arg("--links").output().unwrap();
    let text = String::from_utf8(out.stdout).unwrap();
    assert!(out.status.success());
    if text == "source=none status=unavailable reason=interface\n"
        || text == "source=none status=unavailable reason=dpi\n"
    {
        return;
    }
    let (main, overflow) = text
        .trim()
        .strip_prefix("status=matched main=")
        .unwrap()
        .split_once(" overflow=")
        .unwrap();
    assert!(main.parse::<usize>().is_ok() && overflow.parse::<usize>().is_ok());
}

#[test]
fn settings_round_trip() {
    use std::fs;
    let folder = std::env::temp_dir().join(format!("tray-rules-{}", std::process::id()));
    fs::create_dir(&folder).unwrap();
    let exe = folder.join("trial.exe");
    fs::copy(EXE, &exe).unwrap();
    let run = |args: &[&str]| {
        Command::new(&exe)
            .env("LOCALAPPDATA", &folder)
            .current_dir(&folder)
            .args(args)
            .output()
            .unwrap()
    };
    let input = b"tray-commander:1\nselect\tauto\nprofile\tbase\t-\nprofile\ttest\tC:\\fake.exe\n";
    fs::write(folder.join("input"), input).unwrap();
    assert!(run(&["--portable", "--import", "input"]).status.success());
    assert!(run(&["--portable", "--export", "backup"]).status.success());
    assert!(!run(&["--portable", "--export", "backup"]).status.success());
    assert!(run(&["--import", "backup"]).status.success());
    let preview = run(&["--portable", "--preview"]);
    let text = String::from_utf8(preview.stdout).unwrap();
    if preview.status.success() {
        assert!(text.starts_with("status=preview profile=1 "));
        assert!(text.ends_with("applied=0\n"));
    } else {
        assert!(text.contains("reason=interface"));
    }
    fs::write(folder.join("bad"), b"bad").unwrap();
    assert!(!run(&["--import", "bad"]).status.success());
    assert!(run(&["--export", "copy"]).status.success());
    assert_eq!(fs::read(folder.join("copy")).unwrap(), input);
    assert_eq!(fs::read(folder.join("tray-commander.tsv")).unwrap(), input);
    fs::remove_dir_all(folder).unwrap();
}

#[test]
fn owners_are_anonymous() {
    let out = Command::new(EXE).arg("--owners").output().unwrap();
    let text = String::from_utf8(out.stdout).unwrap();
    assert!(out.status.success());
    if text == "source=none status=unavailable reason=interface\n" {
        return;
    }
    let (live, located) = text
        .trim()
        .strip_prefix("source=traynotify status=observed live=")
        .unwrap()
        .split_once(" located=")
        .unwrap();
    assert!(located.parse::<usize>().unwrap() <= live.parse::<usize>().unwrap());
}

#[test]
fn one_report() {
    let start = Instant::now();
    let out = Command::new(EXE).arg("--probe").output().unwrap();
    assert!(start.elapsed() < Duration::from_secs(10));
    assert!(out.status.success());
    let text = String::from_utf8(out.stdout).unwrap();
    let lines: Vec<_> = text.lines().collect();
    assert_eq!(lines.len(), 3);
    assert!(lines[0].starts_with("windows_build="));
    assert!(lines[1].starts_with("main source="));
    assert!(lines[2].starts_with("overflow source="));
    assert!(!text.contains("reason=worker"));
}

#[test]
fn blocked_worker_does_not_lose_other_result() {
    let start = Instant::now();
    let rows = tray_commander::probe(Path::new(EXE), Duration::from_secs(3), Some("main"));
    assert!(start.elapsed() < Duration::from_secs(10));
    assert_eq!(rows[0], "source=none status=unavailable reason=timeout");
    assert!(!rows[1].contains("timeout") && !rows[1].contains("reason=worker"));
}
