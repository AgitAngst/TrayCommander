use super::*;

fn save_value(path: &Path, value: &str) -> Result<()> {
    fs::create_dir_all(path.parent().ok_or("directory")?).map_err(|_| "directory")?;
    let tmp = path.with_added_extension(format!("{}.tmp", std::process::id()));
    let mut file = File::create_new(&tmp).map_err(|_| "create")?;
    let result = file
        .write_all(value.as_bytes())
        .and_then(|_| file.sync_all());
    drop(file);
    if result.and_then(|_| fs::rename(&tmp, path)).is_err() {
        let _ = fs::remove_file(tmp);
        return Err("save");
    }
    Ok(())
}

fn preference(path: &Path, values: &[&str], value: i32) -> Result<i32> {
    if value < 0 {
        let text = read(path, false).unwrap_or_default();
        return Ok(values.iter().position(|v| *v == text.trim()).unwrap_or(0) as i32);
    }
    save_value(path, values.get(value as usize).ok_or("value")?)?;
    Ok(value)
}

fn may_hide(profile: &Profile, app: &str) -> bool {
    profile
        .rules
        .iter()
        .any(|r| r.app == app && r.place == Place::Hide)
}

fn allowed(profile: &Profile, pid: i32) -> bool {
    process_path(pid as u32).is_some_and(|path| may_hide(profile, &path.to_lowercase()))
}

pub(super) fn process_path(pid: u32) -> Option<String> {
    use std::os::windows::io::{AsRawHandle, FromRawHandle, OwnedHandle};
    unsafe extern "system" {
        fn OpenProcess(access: u32, inherit: i32, pid: u32) -> *mut c_void;
        fn QueryFullProcessImageNameW(
            process: *mut c_void,
            flags: u32,
            path: *mut u16,
            len: *mut u32,
        ) -> i32;
    }
    // SAFETY: дескриптор только для запроса пути, после проверки закрывается OwnedHandle.
    let handle = unsafe { OpenProcess(0x1000, 0, pid) };
    if handle.is_null() {
        return None;
    }
    let process = unsafe { OwnedHandle::from_raw_handle(handle) };
    let mut path = [0u16; 1024];
    let mut len = path.len() as u32;
    // SAFETY: передаём размер доступного буфера в кодовых единицах UTF-16.
    if unsafe {
        QueryFullProcessImageNameW(process.as_raw_handle(), 0, path.as_mut_ptr(), &mut len)
    } == 0
    {
        return None;
    }
    String::from_utf16(&path[..len as usize]).ok()
}

pub(super) extern "C" fn setting(ctx: *mut c_void, key: i32, value: i32) -> i32 {
    // SAFETY: синхронный вызов из окна панели.
    let panel = unsafe { &*ctx.cast::<Panel>() };
    if key == 2 {
        return i32::from(
            !panel.demo && value > 0 && allowed(&panel.config.profiles[panel.selected], value),
        );
    }
    if panel.demo {
        return value.max(0);
    }
    let Some(path) = &panel.file else { return -1 };
    match key {
        3 => preference(&path.with_extension("hotkeys"), &["off", "on"], value),
        4 => preference(&path.with_extension("accent"), &["off", "on"], value),
        5 => preference(&path.with_extension("material"), &["off", "on"], value),
        6 => Ok(i32::from(location(true).as_ref() == Ok(path))),
        8 => preference(&path.with_extension("collect-hide"), &["on", "off"], value),
        7 => preference(
            &path.with_extension("placement"),
            &["full", "overflow"],
            value,
        ),
        1 => preference(&path.with_extension("events"), &["off", "on"], value),
        0 => preference(
            &path.with_extension("hover"),
            &["off", "250", "500", "900"],
            value,
        ),
        _ => Err("key"),
    }
    .unwrap_or(-1)
}

#[test]
fn hide_requires_exact_path_and_explicit_policy() {
    let config=parse("tray-commander:1\nselect\tbase\nprofile\tbase\t-\napp\tC:\\Demo\\A.exe\thide\tremember\napp\tC:\\Demo\\B.exe\tgroup:Test\tremember\n").unwrap();
    let p = &config.profiles[0];
    assert!(may_hide(p, r"c:\demo\a.exe"));
    assert!(!may_hide(p, r"c:\other\a.exe"));
    assert!(!may_hide(p, r"c:\demo\b.exe"));
}

#[test]
fn delay_round_trip() {
    let p = std::env::temp_dir().join(format!("tray-hover-{}.tmp", std::process::id()));
    assert!(!p.exists());
    let values = &["off", "250", "500", "900"];
    assert_eq!(preference(&p, values, -1), Ok(0));
    for i in [2, 3, 1, 0] {
        assert_eq!(preference(&p, values, i), Ok(i));
        assert_eq!(preference(&p, values, -1), Ok(i));
    }
    assert!(preference(&p, values, 4).is_err());
    fs::remove_file(p).unwrap();
}
