use super::*;

#[derive(Default)]
pub(super) struct Picker {
    diagnosis: Option<std::thread::JoinHandle<i32>>,
    job: Option<std::thread::JoinHandle<Option<Vec<String>>>>,
    apps: Vec<String>,
    destinations: Vec<String>,
}

fn diagnose(app: &str) -> i32 {
    let Some(ids) = crate::owners::catalog() else {
        return -1;
    };
    let mut matches = 0;
    let mut other = false;
    let mut unknown = false;
    for id in ids {
        if let Some(path) = settings::process_path(id) {
            let path = path.to_lowercase();
            if path == app {
                matches += 1;
            } else if path.rsplit('\\').next() == app.rsplit('\\').next() {
                other = true;
            }
        } else {
            unknown = true;
        }
    }
    if !launch::local(app) {
        return if other { 5 } else { 4 };
    }
    match matches {
        0 if unknown => 3,
        0 => 0,
        1 => 1,
        _ => 2,
    }
}

fn undo(p: &mut Panel) -> Result<bool> {
    let previous = p.undo.take().ok_or("empty")?;
    let selected = p.selected;
    p.selected = 0;
    match p.persist(previous.clone()) {
        Ok(ok) => {
            p.live.grants.clear();
            p.undo = None;
            p.selected = if selected < p.config.profiles.len() {
                selected
            } else {
                p.config.manual.unwrap_or(0)
            };
            p.roots = roots(&p.config.profiles[p.selected]);
            p.view.path.clear();
            p.view.folded.clear();
            p.approved.clear();
            Ok(ok)
        }
        Err(e) => {
            p.selected = selected;
            p.undo = Some(previous);
            Err(e)
        }
    }
}

fn scan() -> Option<Vec<String>> {
    let own = std::env::current_exe().ok()?.to_str()?.to_lowercase();
    let mut paths = BTreeMap::new();
    for pid in crate::owners::catalog()? {
        if let Some(path) = settings::process_path(pid)
            && !path.chars().any(char::is_control)
            && let Ok(key) = executable(&path)
            && key != own
        {
            paths.insert(key, path);
        }
    }
    let mut apps: Vec<_> = paths.into_values().collect();
    apps.sort_by_cached_key(|p| p.rsplit('\\').next().unwrap().to_lowercase());
    Some(apps)
}

fn destinations(profile: &Profile) -> Vec<String> {
    let mut groups = BTreeSet::new();
    for path in paths(profile) {
        for depth in 1..=path.len() {
            groups.insert(path[..depth].join("/"));
        }
    }
    std::iter::once(String::new()).chain(groups).collect()
}

fn output(buf: &mut [u16], value: Option<&String>) -> i32 {
    let Some(value) = value else { return -1 };
    let text = wide(value);
    if text.len() > buf.len() {
        return -1;
    }
    buf[..text.len()].copy_from_slice(&text);
    1
}

pub(super) fn add(panel: &mut Panel, app: &str, group: &str) -> Result<bool> {
    let place = if group.is_empty() {
        "panel".into()
    } else {
        format!("group:{group}")
    };
    let eol = if panel.source.contains("\r\n") {
        "\r\n"
    } else {
        "\n"
    };
    let mut next = String::new();
    let mut n = 0;
    for raw in panel.source.split_inclusive('\n') {
        next.push_str(raw);
        if raw.starts_with("profile\t") {
            if n == panel.selected {
                if !raw.ends_with('\n') {
                    next.push_str(eol)
                }
                next.push_str(&format!("app\t{app}\t{place}\tremember{eol}"));
            }
            n += 1;
        }
    }
    panel.persist(next)
}

fn rewrite(p: &mut Panel, action: i32, i: usize, value: &str) -> Result<bool> {
    let index = p.selected;
    let profile = &p.config.profiles[index];
    if index == 0 && matches!(action, 21..=24) {
        return Err("base");
    }
    if matches!(action, 20 | 21)
        && (!crate::rules::label(value)
            || value == "auto"
            || p.config
                .profiles
                .iter()
                .enumerate()
                .any(|(j, b)| (action == 20 || j != index) && b.name.eq_ignore_ascii_case(value)))
    {
        return Err("name");
    }
    let eol = if p.source.contains("\r\n") {
        "\r\n"
    } else {
        "\n"
    };
    let mut next = String::new();
    let mut number = 0;
    let mut rule = 0;
    for raw in p.source.split_inclusive('\n') {
        let line = raw.trim_end_matches(['\r', '\n']);
        let end = &raw[line.len()..];
        if line.starts_with("select\t") {
            let name = match action {
                25 => Some(profile.name.as_str()),
                26 => Some("auto"),
                21 if p.config.manual == Some(index) => Some(value),
                22 if p.config.manual == Some(index) => Some("base"),
                _ => None,
            };
            if let Some(name) = name {
                next.push_str(&format!("select\t{name}{end}"));
                continue;
            }
        }
        if line.starts_with("profile\t") {
            number += 1
        }
        if number != index + 1 {
            next.push_str(raw);
            continue;
        }
        if action == 22 {
            continue;
        }
        let mut fields: Vec<_> = line.split('\t').collect();
        if fields[0] == "profile" {
            match action {
                21 => fields[1] = value,
                23 => fields[2] = value,
                24 => fields[2] = "-",
                _ => {}
            }
        } else if fields[0] == "app" {
            rule += 1;
            if rule == i + 1 {
                match action {
                    15 => fields[2] = value,
                    16 => {
                        fields[3] = if fields[3] == "launch" {
                            "remember"
                        } else {
                            "launch"
                        }
                    }
                    17 => continue,
                    18 => fields[2] = "hide",
                    30 => {
                        fields.truncate(4);
                        if !value.is_empty() {
                            fields.push(value);
                        }
                    }
                    31 => {
                        fields[1] = value;
                        fields[3] = "remember";
                    }
                    _ => {}
                }
            }
        }
        next.push_str(&fields.join("\t"));
        next.push_str(end);
    }
    if action == 20 {
        if !next.ends_with('\n') {
            next.push_str(eol)
        }
        next.push_str(&format!("profile\t{value}\t-{eol}"));
    }
    // При удалении последнего профиля старый индекс уже недействителен.
    if action == 22 {
        p.selected = 0
    }
    let changed = match p.persist(next) {
        Ok(ok) => ok,
        Err(e) => {
            p.selected = index;
            return Err(e);
        }
    };
    if action == 20 {
        p.selected = p.config.profiles.len() - 1;
        p.roots.clear();
    }
    if changed {
        if matches!(action, 20 | 22) {
            p.live.grants.clear();
        }
        p.approved.clear();
        p.view.path.clear();
        p.view.folded.clear();
    }
    Ok(changed)
}

#[test]
fn profile_lifecycle() {
    let source = DEFAULT.to_owned();
    let mut p = Panel {
        undo: None,
        config: parse(&source).unwrap(),
        source,
        file: None,
        selected: 0,
        roots: vec![],
        rows: vec![],
        demo: false,
        events: Default::default(),
        view: Default::default(),
        click: None,
        approved: Default::default(),
        picker: Default::default(),
        live: Default::default(),
    };
    assert!(rewrite(&mut p, 22, 0, "").is_err());
    rewrite(&mut p, 20, 0, "Work").unwrap();
    rewrite(&mut p, 25, 0, "").unwrap();
    rewrite(&mut p, 21, 0, "Test").unwrap();
    rewrite(&mut p, 23, 0, r"C:\Demo\Test.exe").unwrap();
    assert_eq!(p.config.manual, Some(1));
    assert_eq!(
        p.config.profiles[1].trigger.as_deref(),
        Some(r"c:\demo\test.exe")
    );
    add(&mut p, r"C:\Demo\A.exe", "").unwrap();
    rewrite(&mut p, 30, 0, "Тест").unwrap();
    assert_eq!(p.view.rows(&p.config.profiles[1], "тест").len(), 1);
    assert!(rewrite(&mut p, 30, 0, "Bad/name").is_err());
    undo(&mut p).unwrap();
    assert!(p.config.profiles[1].rules[0].alias.is_none());
    assert!(undo(&mut p).is_err());
    rewrite(&mut p, 16, 0, "").unwrap();
    rewrite(&mut p, 18, 0, "").unwrap();
    assert!(p.source.contains("\thide\tlaunch"));
    rewrite(&mut p, 15, 0, "group:X").unwrap();
    assert_eq!(p.roots, ["X"]);
    rewrite(&mut p, 17, 0, "").unwrap();
    assert!(p.config.profiles[1].rules.is_empty());
    rewrite(&mut p, 22, 0, "").unwrap();
    assert_eq!(p.selected, 0);
    assert_eq!(p.config.manual, Some(0));
    rewrite(&mut p, 26, 0, "").unwrap();
    assert_eq!(p.source, DEFAULT);
}
pub(super) fn command(p: &mut Panel, action: i32, i: usize, buf: &mut [u16]) -> i32 {
    if p.demo {
        return -1;
    }
    let profile = &p.config.profiles[p.selected];
    match action {
        38 => p.live.start(),
        39 => p.live.finish(buf),
        40 if buf.len() == 4 => {
            let word = |n: usize| i32::from(buf[n]) | (i32::from(buf[n + 1]) << 16);
            p.live.begin_drag([word(0), word(2)])
        }
        41 => {
            p.live.cancel_drag();
            0
        }
        45 | 49 if buf.len() == 6 => {
            let token = buf[..4]
                .iter()
                .enumerate()
                .fold(0u64, |v, (j, n)| v | (u64::from(*n) << (16 * j)));
            if token == 0 {
                return 0;
            }
            if p.live.grants.values().any(|v| *v == (i, token)) {
                return 1;
            }
            if action == 45 {
                return 0;
            }
            let pid = u32::from(buf[4]) | (u32::from(buf[5]) << 16);
            let Some(path) = settings::process_path(pid).and_then(|s| executable(&s).ok()) else {
                return 0;
            };
            i32::from(p.live.permit(profile, path, (i, token)))
        }
        46 => {
            p.live.grants.clear();
            0
        }
        47 | 48 => {
            let app = if action == 47
                && let Some(Item::Live(path)) = p.rows.get(i)
            {
                Some(path.clone())
            } else {
                p.app(i, action == 48).map(|rule| rule.app.clone())
            };
            let Some(app) = app else {
                return 0;
            };
            if p.live.grants.remove(&app).is_some() {
                p.live.restored.insert(app);
                1
            } else {
                0
            }
        }
        42..=44 => {
            let source = match p.live.drop_path() {
                Ok(None) => return -7,
                Ok(Some(path)) => path,
                Err(_) => return -8,
            };
            let path = source.path;
            let group = if i == usize::MAX {
                String::new()
            } else if let Some(Item::Heading(path, ..)) = p.rows.get(i) {
                path.join("/")
            } else {
                return -8;
            };
            let result = if let Some(n) = profile.rules.iter().position(|r| r.app == path) {
                if matches!(profile.rules[n].place, Place::Hide | Place::Pin) {
                    return -3;
                }
                if action != 42 {
                    0
                } else {
                    let dest = if group.is_empty() {
                        "panel".into()
                    } else {
                        format!("group:{group}")
                    };
                    groups::status(rewrite(p, 15, n, &dest))
                }
            } else {
                groups::status(add(p, &path, &group))
            };
            if result >= 0 && action == 44 && source.token != 0 {
                p.live.restored.remove(&path);
                p.live.grants.insert(path, (source.window, source.token));
                return 2;
            }
            result
        }
        30..=32 => {
            let end = buf.iter().position(|v| *v == 0).unwrap_or(buf.len());
            let Ok(value) = String::from_utf16(&buf[..end]) else {
                return -1;
            };
            if value.chars().any(char::is_control) {
                return -4;
            }
            if action == 30 {
                return groups::status(rewrite(p, 30, i, value.trim()));
            }
            if !executable(&value).is_ok_and(|app| launch::local(&app)) {
                return -6;
            }
            if action == 31 {
                return groups::status(rewrite(p, 31, i, &value));
            }
            let Some(dest) = p.picker.destinations.get(i).cloned() else {
                return -1;
            };
            groups::status(add(p, &value, &dest))
        }
        33 => groups::status(undo(p)),
        34 => i32::from(p.undo.is_some()),
        35 => {
            let Some(rule) = profile.rules.get(i) else {
                return -1;
            };
            buf[0] = 0;
            rule.alias
                .as_ref()
                .map_or(0, |name| output(buf, Some(name)))
        }
        36 => {
            let Some(rule) = profile.rules.get(i) else {
                return -1;
            };
            let app = rule.app.clone();
            p.picker.diagnosis = std::thread::Builder::new()
                .spawn(move || diagnose(&app))
                .ok();
            if p.picker.diagnosis.is_some() { 1 } else { -1 }
        }
        37 => {
            if p.picker
                .diagnosis
                .as_ref()
                .is_some_and(|j| !j.is_finished())
            {
                return -2;
            }
            p.picker
                .diagnosis
                .take()
                .and_then(|j| j.join().ok())
                .unwrap_or(-1)
        }
        13 => profile.rules.len() as i32,
        14 => output(buf, profile.rules.get(i).map(|r| &r.app)),
        19 => output(buf, Some(&profile.name)),
        27 => i32::from(p.config.profiles.iter().any(|pr| pr.trigger.is_some())),
        28 => profile.rules.get(i).map_or(-1, |r| {
            i32::from(r.launch) + 2 * i32::from(r.place == Place::Hide)
        }),
        29 => i32::from(profile.trigger.is_some()),
        15..=18 | 20..=26 => {
            let value = if action == 15 {
                let Some(group) = p.picker.destinations.get(buf[0] as usize) else {
                    return -1;
                };
                if group.is_empty() {
                    "panel".into()
                } else {
                    format!("group:{group}")
                }
            } else {
                let len = buf.iter().position(|v| *v == 0).unwrap_or(buf.len());
                let Ok(s) = String::from_utf16(&buf[..len]) else {
                    return -1;
                };
                if s.chars().any(char::is_control) {
                    return -4;
                }
                s
            };
            groups::status(rewrite(p, action, i, &value))
        }
        6 => {
            p.picker = Picker::default();
            p.picker.job = std::thread::Builder::new().spawn(scan).ok();
            if p.picker.job.is_some() { 1 } else { -1 }
        }
        7 => {
            if p.picker.job.as_ref().is_some_and(|j| !j.is_finished()) {
                return -2;
            }
            let Some(mut apps) = p.picker.job.take().and_then(|j| j.join().ok().flatten()) else {
                return -1;
            };
            apps.retain(|a| !profile.rules.iter().any(|r| r.app == a.to_lowercase()));
            p.picker.apps = apps;
            p.picker.apps.len() as i32
        }
        8 => output(buf, p.picker.apps.get(i)),
        9 => {
            p.picker.destinations = destinations(profile);
            p.picker.destinations.len() as i32
        }
        10 => output(buf, p.picker.destinations.get(i)),
        11 => {
            let Some(app) = p.picker.apps.get(i).cloned() else {
                return -1;
            };
            let Some(group) = p.picker.destinations.get(buf[0] as usize).cloned() else {
                return -1;
            };
            groups::status(add(p, &app, &group))
        }
        12 => {
            p.picker = Picker::default();
            0
        }
        _ => -1,
    }
}
