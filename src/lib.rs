pub mod owners;
mod report;
pub mod rules;
pub mod windows;
use report::Report;
use std::io::{Read, Write};
use std::os::windows::io::AsRawHandle;
use std::os::windows::process::CommandExt;
use std::path::Path;
use std::process::{Child, Command, Stdio};
use std::time::{Duration, Instant};

pub const AREAS: [&str; 2] = ["main", "overflow"];

fn launch(exe: &Path, job: &windows::Job, area: &str, block: bool) -> Option<Child> {
    let mut child = Command::new(exe)
        .args(["--worker", area])
        .creation_flags(0x08000000)
        .stdin(Stdio::piped())
        .stdout(Stdio::piped())
        .stderr(Stdio::null())
        .spawn()
        .ok()?;
    // До включения в группу дочерний процесс ждёт разрешения на чтение трея.
    if job.assign(child.as_raw_handle()) && (block || child.stdin.take()?.write_all(&[1]).is_ok()) {
        return Some(child);
    }
    let _ = child.kill();
    let _ = child.wait();
    None
}

pub fn probe(exe: &Path, budget: Duration, blocked: Option<&str>) -> [String; 2] {
    collect(exe, budget, blocked, AREAS)
}

pub fn owners_report(exe: &Path, links: bool) -> String {
    let [row] = collect(
        exe,
        Duration::from_secs(8),
        None,
        [if links { "links" } else { "owners" }],
    );
    row
}

pub fn preview_report(exe: &Path, portable: bool) -> String {
    let mode = if portable {
        "preview-portable"
    } else {
        "preview-local"
    };
    let [row] = collect(exe, Duration::from_secs(8), None, [mode]);
    row
}

fn collect<const N: usize>(
    exe: &Path,
    budget: Duration,
    blocked: Option<&str>,
    areas: [&str; N],
) -> [String; N] {
    let deadline = Instant::now() + budget;
    let mut rows = areas.map(|_| Report::unavailable("worker"));
    let Some(job) = windows::Job::new() else {
        return rows;
    };
    let mut children = areas.map(|area| launch(exe, &job, area, blocked == Some(area)));
    while children.iter().any(Option::is_some) && Instant::now() < deadline {
        for (slot, row) in children.iter_mut().zip(&mut rows) {
            if let Some(child) = slot
                && let Ok(Some(status)) = child.try_wait()
            {
                if status.success() {
                    let mut text = String::new();
                    if let Some(pipe) = child.stdout.take()
                        && pipe.take(256).read_to_string(&mut text).is_ok()
                        && !text.trim().is_empty()
                    {
                        *row = text.trim().to_owned();
                    }
                }
                *slot = None;
            }
        }
        if children.iter().any(Option::is_some) {
            std::thread::sleep(Duration::from_millis(10));
        }
    }
    drop(job);
    for (child, row) in children.into_iter().zip(&mut rows) {
        if let Some(mut child) = child {
            *row = Report::unavailable("timeout");
            let _ = child.wait();
        }
    }
    rows
}
