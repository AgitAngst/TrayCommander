use std::collections::BTreeMap;
use std::ffi::c_void;

#[derive(Ord, PartialOrd, Eq, PartialEq)]
enum Key {
    Guid([u8; 16]),
    Window(usize, u32),
}

type Rect = [i32; 4];

#[derive(PartialEq)]
struct Registration {
    window: usize,
    rect: Option<Rect>,
    pid: u32,
}

#[derive(Default)]
struct Snapshot(BTreeMap<Key, Option<Registration>>);

impl Snapshot {
    fn add(&mut self, window: usize, id: u32, guid: [u8; 16], rect: Option<Rect>, pid: u32) {
        let key = if guid == [0; 16] {
            Key::Window(window, id)
        } else {
            Key::Guid(guid)
        };
        let registration = Registration { window, rect, pid };
        self.0
            .entry(key)
            .and_modify(|old| {
                if old.as_ref() != Some(&registration) {
                    *old = None;
                }
            })
            .or_insert(Some(registration));
    }

    fn render(&self) -> String {
        let live = self.0.values().flatten();
        let located = live.clone().filter(|item| item.rect.is_some()).count();
        format!(
            "source=traynotify status=observed live={} located={located}",
            live.count()
        )
    }
}

type Emit = extern "C" fn(*mut c_void, usize, u32, *const [u8; 16], *const Rect, u32);
unsafe extern "C" {
    fn probe_owners(ctx: *mut c_void, emit: Emit) -> bool;
    fn tray_click(path: *const u16, action: i32) -> i32;
}

pub(crate) fn forward(path: String, action: u8) -> Option<bool> {
    use std::io::Write;
    use std::os::windows::{io::AsRawHandle, process::CommandExt};
    use std::process::{Command, Stdio};
    use std::time::{Duration, Instant};
    let job = crate::windows::Job::new()?;
    let mut child = Command::new(std::env::current_exe().ok()?)
        .args(["--worker", "click"])
        .creation_flags(0x08000000)
        .stdin(Stdio::piped())
        .stdout(Stdio::null())
        .stderr(Stdio::null())
        .spawn()
        .ok()?;
    if !job.assign(child.as_raw_handle()) {
        let _ = child.kill();
        let _ = child.wait();
        return None;
    }
    let mut input = child.stdin.take()?;
    input.write_all(&[action]).ok()?;
    input.write_all(path.as_bytes()).ok()?;
    drop(input);
    let deadline = Instant::now() + Duration::from_secs(3);
    while Instant::now() < deadline {
        if let Some(status) = child.try_wait().ok()? {
            return Some(status.success());
        }
        std::thread::sleep(Duration::from_millis(15));
    }
    // Закрытие группы завершит зависший процесс. Не повторяем действие.
    None
}

pub fn click_worker() -> u8 {
    use std::io::Read;
    let mut data = Vec::new();
    if std::io::stdin()
        .take(131073)
        .read_to_end(&mut data)
        .is_err()
        || data.len() > 131072
    {
        return 1;
    }
    let Some((&action, bytes)) = data.split_first() else {
        return 1;
    };
    let Ok(path) = std::str::from_utf8(bytes) else {
        return 1;
    };
    if !matches!(action, 1..=3)
        || path.contains('\0')
        || !std::path::Path::new(path).is_absolute()
        || !path.to_ascii_lowercase().ends_with(".exe")
    {
        return 1;
    }
    let wide: Vec<_> = path.encode_utf16().chain([0]).collect();
    // SAFETY: строка пути доступна до завершения двух снимков и отправки.
    unsafe { tray_click(wide.as_ptr(), action.into()) as u8 }
}

extern "C" fn emit(
    ctx: *mut c_void,
    window: usize,
    id: u32,
    guid: *const [u8; 16],
    rect: *const Rect,
    pid: u32,
) {
    // SAFETY: синхронный вызов на том же потоке; GUID копируется до возврата.
    unsafe { (*ctx.cast::<Snapshot>()).add(window, id, *guid, rect.as_ref().copied(), pid) }
}

fn snapshot() -> Option<Snapshot> {
    let mut data = Snapshot::default();
    // SAFETY: указатель действует до конца перечисления и не сохраняется в COM.
    if unsafe { probe_owners(std::ptr::from_mut(&mut data).cast(), emit) } {
        Some(data)
    } else {
        None
    }
}

pub fn scan() -> String {
    snapshot()
        .map(|s| s.render())
        .unwrap_or_else(|| crate::report::Report::unavailable("interface"))
}

pub fn catalog_worker() -> std::process::ExitCode {
    use std::{io::Write, process::ExitCode};
    let Some(ids) = registrations() else {
        return ExitCode::FAILURE;
    };
    let bytes: Vec<_> = ids.into_iter().flat_map(u32::to_le_bytes).collect();
    if std::io::stdout().write_all(&bytes).is_ok() {
        ExitCode::SUCCESS
    } else {
        ExitCode::FAILURE
    }
}

pub(crate) fn catalog() -> Option<Vec<u32>> {
    use std::{
        io::Read,
        time::{Duration, Instant},
    };
    let job = crate::windows::Job::new()?;
    let mut child = crate::launch(&std::env::current_exe().ok()?, &job, "catalog", false)?;
    let deadline = Instant::now() + Duration::from_secs(3);
    while Instant::now() < deadline {
        if let Some(status) = child.try_wait().ok()? {
            if !status.success() {
                return None;
            }
            // Снимок ограничен 1024 регистрациями; пути через канал не передаются.
            let mut bytes = Vec::new();
            child
                .stdout
                .take()?
                .take(4097)
                .read_to_end(&mut bytes)
                .ok()?;
            if !bytes.len().is_multiple_of(4) {
                return None;
            }
            return Some(
                bytes
                    .as_chunks::<4>()
                    .0
                    .iter()
                    .copied()
                    .map(u32::from_le_bytes)
                    .collect(),
            );
        }
        std::thread::sleep(Duration::from_millis(15));
    }
    drop(job);
    let _ = child.wait();
    None
}

pub(crate) fn registrations() -> Option<Vec<u32>> {
    Some(
        snapshot()?
            .0
            .into_values()
            .flatten()
            .map(|registration| registration.pid)
            .collect(),
    )
}

#[test]
fn duplicate_keys_and_conflicts() {
    let mut s = Snapshot::default();
    let rect = Some([0, 0, 16, 16]);
    s.add(7, 1, [0; 16], rect, 1);
    s.add(7, 1, [0; 16], rect, 1);
    s.add(7, 2, [0; 16], None, 1);
    s.add(7, 3, [1; 16], rect, 1);
    s.add(8, 3, [1; 16], rect, 2);
    assert_eq!(
        s.render(),
        "source=traynotify status=observed live=2 located=1"
    );
}

fn matches(before: &Snapshot, after: &Snapshot, areas: [Vec<Rect>; 2]) -> [usize; 2] {
    let mut buttons = BTreeMap::new();
    for (area, rows) in areas.into_iter().enumerate() {
        for rect in rows {
            if rect[0] < rect[2] && rect[1] < rect[3] {
                buttons
                    .entry(rect)
                    .and_modify(|slot| *slot = None)
                    .or_insert(Some(area));
            }
        }
    }
    let unique = |snapshot: &Snapshot| {
        let mut counts = BTreeMap::new();
        for rect in snapshot.0.values().flatten().filter_map(|r| r.rect) {
            *counts.entry(rect).or_insert(0usize) += 1;
        }
        counts
    };
    let first = unique(before);
    let last = unique(after);
    let mut result = [0, 0];
    for (key, entry) in &before.0 {
        if let Some(rect) = entry.as_ref().and_then(|r| r.rect)
            && after.0.get(key) == Some(entry)
            && first.get(&rect) == Some(&1)
            && last.get(&rect) == Some(&1)
            && let Some(Some(area)) = buttons.get(&rect)
        {
            result[*area] += 1;
        }
    }
    result
}

pub fn links() -> String {
    // MSAA и оболочка должны отдавать координаты в физических пикселях.
    #[link(name = "shcore")]
    unsafe extern "system" {
        fn SetProcessDpiAwareness(value: i32) -> i32;
        fn GetProcessDpiAwareness(process: *mut c_void, value: *mut i32) -> i32;
    }
    // SAFETY: вызывается до инициализации COM в отдельном процессе без окон.
    unsafe {
        let mut current = 0;
        if SetProcessDpiAwareness(2) < 0
            && (GetProcessDpiAwareness(std::ptr::null_mut(), &mut current) < 0 || current != 2)
        {
            return crate::report::Report::unavailable("dpi");
        }
    }
    let Some(before) = snapshot() else {
        return crate::report::Report::unavailable("interface");
    };
    let areas = [false, true].map(crate::windows::geometry);
    let Some(after) = snapshot() else {
        return crate::report::Report::unavailable("interface");
    };
    let [main, overflow] = matches(&before, &after, areas);
    format!("status=matched main={main} overflow={overflow}")
}

#[test]
fn unique_stable_rectangles_only() {
    let rect = [-24, 0, 0, 24];
    let mut a = Snapshot::default();
    a.add(12, 1, [0; 16], Some(rect), 5);
    let mut b = Snapshot::default();
    b.add(12, 1, [0; 16], Some(rect), 5);
    let area = || [vec![rect], vec![]];
    assert_eq!(matches(&a, &b, area()), [1, 0]);
    assert_eq!(matches(&a, &b, [vec![rect], vec![rect]]), [0, 0]);
    b.add(13, 2, [0; 16], Some(rect), 6);
    assert_eq!(matches(&a, &b, area()), [0, 0]);
    for (r, pid) in [(rect, 6), ([0, 0, 24, 24], 5), ([0; 4], 5)] {
        let mut c = Snapshot::default();
        c.add(12, 1, [0; 16], Some(r), pid);
        assert_eq!(matches(&a, &c, area()), [0, 0]);
        if r == [0; 4] {
            assert_eq!(matches(&c, &c, [vec![r], vec![]]), [0, 0]);
        }
    }
}
