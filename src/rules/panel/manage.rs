use super::*;

#[derive(Default)]
pub(super) struct Picker {
    job: Option<std::thread::JoinHandle<Option<Vec<String>>>>,
    apps: Vec<String>,
    destinations: Vec<String>,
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

pub(super) fn command(p: &mut Panel, action: i32, i: usize, buf: &mut [u16]) -> i32 {
    if p.demo {
        return -1;
    }
    let profile = &p.config.profiles[p.selected];
    match action {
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
