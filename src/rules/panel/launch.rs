use super::*;
use std::process::{Command, Stdio};

pub(super) fn snapshot<'a>(apps: impl Iterator<Item = &'a Rule>) -> Option<Processes> {
    let mut list = Processes::default();
    list.candidates
        .extend(apps.map(|rule| app_name(rule).to_owned()));
    if list.candidates.is_empty() {
        return None;
    }
    // SAFETY: оба обработчика используют список только в течение обхода.
    unsafe { running_apps(std::ptr::from_mut(&mut list).cast(), visit, Some(candidate)) }
        .then_some(list)
}

fn closed(rule: &Rule, list: &Processes) -> bool {
    !list.running.contains(&rule.app) && !list.uncertain.contains(app_name(rule))
}

// Один снимок для всех видимых плиток. При ошибке не предлагаем запуск.
pub(super) extern "C" fn states(
    ctx: *mut c_void,
    flyout: bool,
    indices: *const usize,
    out: *mut u8,
    len: usize,
) {
    // SAFETY: цикл окна передаёт непересекающиеся массивы из len элементов.
    let (panel, indices, out) = unsafe {
        (
            &*ctx.cast::<Panel>(),
            std::slice::from_raw_parts(indices, len),
            std::slice::from_raw_parts_mut(out, len),
        )
    };
    out.fill(0);
    if panel.demo {
        return;
    }
    let get = |&i: &usize| panel.app(i, flyout);
    let Some(list) = snapshot(indices.iter().filter_map(get)) else {
        return;
    };
    for (index, state) in indices.iter().zip(out) {
        if let Some(rule) = get(index)
            && closed(rule, &list)
        {
            *state = 1;
        }
    }
}

pub(super) fn local(path: &str) -> bool {
    unsafe extern "system" {
        fn GetDriveTypeW(root: *const u16) -> u32;
    }
    if path
        .chars()
        .any(|c| matches!(c,'\u{202a}'..='\u{202e}'|'\u{2066}'..='\u{2069}'))
    {
        return false;
    }
    let Some(drive) = path.get(..3) else {
        return false;
    };
    // SAFETY: корень проверенного пути с буквой диска, строка завершается нулём.
    if unsafe { GetDriveTypeW(wide(drive).as_ptr()) } != 3 {
        return false;
    }
    let Ok(file) = fs::canonicalize(path) else {
        return false;
    };
    let normalized = file.to_string_lossy();
    normalized
        .strip_prefix(r"\\?\")
        .is_some_and(|p| p.to_lowercase() == path)
        && file.is_file()
        && std::env::current_exe()
            .and_then(fs::canonicalize)
            .is_ok_and(|own| own != file)
}

// 0 — подготовить путь и запрос согласия, 1 — подтверждено, 2 — согласие уже получено.
pub(super) extern "C" fn run(
    ctx: *mut c_void,
    index: usize,
    flyout: bool,
    action: i32,
    buf: *mut u16,
    len: usize,
) -> i32 {
    // SAFETY: окно удерживает модель и буфер на время одного синхронного вызова.
    let (panel, buffer) = unsafe {
        (
            &mut *ctx.cast::<Panel>(),
            std::slice::from_raw_parts_mut(buf, len),
        )
    };
    if panel.demo || panel.click.is_some() {
        return -1;
    }
    let Some(rule) = panel.app(index, flyout) else {
        return -1;
    };
    let path = wide(&rule.app);
    if path.len() > len || !local(&rule.app) {
        return -2;
    }
    let key = (panel.selected, rule.app.clone());
    let approved = rule.launch && panel.approved.contains(&key);
    if action == 0 {
        buffer[..path.len()].copy_from_slice(&path);
        return if approved { 2 } else { i32::from(rule.launch) };
    }
    if !(action == 1 || action == 2 && approved) || buffer[..path.len()] != path {
        return -1;
    }
    if !panel
        .file
        .as_ref()
        .is_some_and(|file| read(file, false).is_ok_and(|source| source == panel.source))
    {
        return -3;
    }
    if !snapshot(std::iter::once(rule)).is_some_and(|list| closed(rule, &list)) {
        return -1;
    }
    let exe = Path::new(&rule.app);
    let Some(folder) = exe.parent() else {
        return -2;
    };
    if Command::new(exe)
        .current_dir(folder)
        .stdin(Stdio::null())
        .stdout(Stdio::null())
        .stderr(Stdio::null())
        .env_remove("TRAY_COMMANDER_RESTART")
        .spawn()
        .is_err()
    {
        return -4;
    }
    if rule.launch {
        panel.approved.insert(key);
    }
    0
}

#[test]
fn closed_requires_an_absent_process_and_no_unknown_match() {
    let rule = Rule {
        alias: None,
        app: r"c:\demo\chat.exe".into(),
        place: Place::Panel,
        launch: true,
    };
    let mut list = Processes::default();
    list.running.insert(r"c:\other\chat.exe".into());
    assert!(closed(&rule, &list));
    list.uncertain.insert("chat.exe".into());
    assert!(!closed(&rule, &list));
    list.uncertain.clear();
    list.running.insert(rule.app.clone());
    assert!(!closed(&rule, &list));
}
