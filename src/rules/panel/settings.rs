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

pub(super) extern "C" fn setting(ctx: *mut c_void, key: i32, value: i32) -> i32 {
    // SAFETY: синхронный вызов из окна панели.
    let panel = unsafe { &*ctx.cast::<Panel>() };
    if panel.demo {
        return value.max(0);
    }
    let Some(path) = &panel.file else { return -1 };
    match key {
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
